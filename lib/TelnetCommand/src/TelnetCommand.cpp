#include "TelnetCommand.h"
#include <cstring>

TelnetCommandProcessor::TelnetCommandProcessor(uint16_t port) 
    : server(port), bufferIndex(0) {
    memset(buffer, 0, TELNET_BUFFER_SIZE);
}

TelnetCommandProcessor::~TelnetCommandProcessor() {
    for (auto& telnetClient : clients) {
        telnetClient.client->stop();
        delete telnetClient.client;
    }
    clients.clear();
}

void TelnetCommandProcessor::begin() {
    server.begin();
}

void TelnetCommandProcessor::registerCommand(
    const String& name, 
    const String& description,
    std::function<void(WiFiClient*, const std::vector<String>&)> handler) {
    
    TelnetCommand cmd;
    cmd.name = name;
    cmd.description = description;
    cmd.handler = handler;
    commands[name] = cmd;
}

void TelnetCommandProcessor::process() {
    // Принимаем новых клиентов
    WiFiClient newClient = server.accept();
    if (newClient) {
        if (clients.size() < TELNET_MAX_CLIENTS) {
            WiFiClient* clientPtr = new WiFiClient(newClient);
            clients.emplace_back(clientPtr);  // loggingEnabled = false по умолчанию
            sendWelcome(clientPtr);
        } else {
            newClient.println("Max clients reached. Connection refused.");
            newClient.stop();
        }
    }
    
    // Обрабатываем существующих клиентов
    for (auto& telnetClient : clients) {
        if (telnetClient.client->connected()) {
            processClient(telnetClient);
        }
    }
    
    // Очищаем отключившихся
    cleanupClients();
}

void TelnetCommandProcessor::processClient(TelnetClient& telnetClient) {
    WiFiClient* client = telnetClient.client;
    
    while (client->available()) {
        char c = client->read();
        
        // Статическая переменная для отслеживания negotiation (для каждого вызова)
        static bool inNegotiation = true;
        
        // Пропускаем Telnet negotiation у нового клиента
        if (inNegotiation) {
            if ((unsigned char)c >= 240) {
                continue;  // Игнорируем Telnet команды
            } else {
                inNegotiation = false;  // Первый обычный символ
            }
        }
        
        // Backspace
        if (c == 127 || c == '\b') {
            if (bufferIndex > 0) {
                bufferIndex--;
                client->print("\b \b");
            }
        }
        // Enter
        else if (c == '\n' || c == '\r') {
            client->print("\r\n");
            if (bufferIndex > 0) {
                buffer[bufferIndex] = '\0';
                String cmdLine = String(buffer);
                executeCommand(client, cmdLine);
                bufferIndex = 0;
                memset(buffer, 0, TELNET_BUFFER_SIZE);
            }
            client->print("> ");
        }
        // Обычные символы
        else if (c >= 32 && c <= 126) {
            buffer[bufferIndex++] = c;
            client->print(c);
        }
    }
}

void TelnetCommandProcessor::executeCommand(WiFiClient* client, const String& cmdLine) {
    std::vector<String> args = parseArgs(cmdLine);
    if (args.empty()) return;
    
    // Проверяем двухуровневые команды (например "mqtt status")
    if (args.size() > 1) {
        String twoLevelCmd = args[0] + " " + args[1];
        auto it = commands.find(twoLevelCmd);
        if (it != commands.end()) {
            std::vector<String> cmdArgs = args;
            cmdArgs.erase(cmdArgs.begin(), cmdArgs.begin() + 2);
            it->second.handler(client, cmdArgs);
            return;
        }
    }
    
    // Проверяем одноуровневые команды
    auto it = commands.find(args[0]);
    if (it != commands.end()) {
        std::vector<String> cmdArgs = args;
        cmdArgs.erase(cmdArgs.begin());
        it->second.handler(client, cmdArgs);
        return;
    }
    
    client->println("Unknown command. Type 'help' for available commands.");
}

std::vector<String> TelnetCommandProcessor::parseArgs(const String& cmdLine) {
    std::vector<String> args;
    String current;
    bool inQuotes = false;
    
    for (size_t i = 0; i < cmdLine.length(); i++) {
        char c = cmdLine[i];
        
        if (c == '"') {
            inQuotes = !inQuotes;
        } else if (c == ' ' && !inQuotes) {
            if (current.length() > 0) {
                args.push_back(current);
                current.clear();
            }
        } else {
            current += c;
        }
    }
    
    if (current.length() > 0) {
        args.push_back(current);
    }
    
    return args;
}

void TelnetCommandProcessor::sendWelcome(WiFiClient* client) {
    // Небольшая задержка для получения negotiation-символов
    delay(100);
    
    // Очищаем буфер
    while (client->available()) {
        client->read();
    }
    
    client->print("\r\n========================================\r\n");
    client->print("ESP32 Telnet Console\r\n");
    client->print("========================================\r\n");
    client->print("Type 'help' for available commands\r\n");
    client->print("Type 'log on' to enable log output\r\n");
    client->print("Type 'log off' to disable log output\r\n");
    client->print("> ");
}

void TelnetCommandProcessor::cleanupClients() {
    for (auto it = clients.begin(); it != clients.end(); ) {
        if (!it->client->connected()) {
            it->client->stop();
            delete it->client;
            it = clients.erase(it);
        } else {
            ++it;
        }
    }
}

TelnetCommandProcessor::TelnetClient* TelnetCommandProcessor::findClient(WiFiClient* client) {
    for (auto& telnetClient : clients) {
        if (telnetClient.client == client) {
            return &telnetClient;
        }
    }
    return nullptr;
}

// *** НОВАЯ ФУНКЦИЯ: Отправка лога всем клиентам с включенным логированием ***
void TelnetCommandProcessor::broadcastLog(const String& message) {
    // Serial.printf("[DEBUG] broadcastLog: '%s', clients: %d\n", 
    //               message.c_str(), clients.size());
    
    for (auto& telnetClient : clients) {
        // Serial.printf("  Client connected: %d, logging: %d\n", 
        //              telnetClient.client->connected(), 
        //              telnetClient.loggingEnabled);
        
        if (telnetClient.client->connected() && telnetClient.loggingEnabled) {
            telnetClient.client->print(message);
            telnetClient.client->print("\r\n");
        }
    }
}

// *** НОВАЯ ФУНКЦИЯ: Включение/выключение лога для клиента ***
void TelnetCommandProcessor::enableLogging(WiFiClient* client, bool enable) {
    TelnetClient* telnetClient = findClient(client);
    if (telnetClient) {
        telnetClient->loggingEnabled = enable;
        client->printf("Log output %s\r\n", enable ? "enabled" : "disabled");
    }
}

ClientInfo TelnetCommandProcessor::getClientInfo(WiFiClient* client) const {
    ClientInfo info = {false, false, IPAddress()};
    
    for (const auto& telnetClient : clients) {
        if (telnetClient.client == client) {
            info.connected = telnetClient.client->connected();
            info.loggingEnabled = telnetClient.loggingEnabled;
            info.remoteIP = telnetClient.client->remoteIP();
            break;
        }
    }
    return info;
}

std::vector<ClientInfo> TelnetCommandProcessor::getAllClientsInfo() const {
    std::vector<ClientInfo> infos;
    for (const auto& telnetClient : clients) {
        ClientInfo info;
        info.connected = telnetClient.client->connected();
        info.loggingEnabled = telnetClient.loggingEnabled;
        info.remoteIP = telnetClient.client->remoteIP();
        infos.push_back(info);
    }
    return infos;
}