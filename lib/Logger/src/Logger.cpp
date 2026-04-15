#include "Logger.h"
#include <vector>
#include "TelnetCommand.h"

// Инициализация статических членов
LogOutput Logger::outputs[5];
int Logger::outputCount = 0;
std::vector<WiFiClient*> Logger::telnetClients;  // *** ИЗМЕНЕНО ***

void Logger::begin(LogLevel defaultLevel) {
    // Добавляем вывод в Serial по умолчанию
    LogOutput serialOut;
    serialOut.type = OutputType::UART;  // UART вместо SERIAL
    serialOut.minLevel = defaultLevel;
    serialOut.handler = &Serial;
    serialOut.enabled = true;
    serialOut.addPrefix = true;
    serialOut.addTimestamp = true;
    
    outputs[outputCount++] = serialOut;
    
    // Очищаем остальные слоты
    for (int i = outputCount; i < 5; i++) {
        outputs[i].enabled = false;
        outputs[i].handler = nullptr;
    }
}

bool Logger::addOutput(OutputType type, void* handler, LogLevel minLevel, 
                       bool addPrefix, bool addTimestamp) {
    if (outputCount >= 5) return false;
    
    // Для Telnet handler может быть nullptr
    if (type != OutputType::TELNET && !handler) return false;
    
    // Проверяем, нет ли уже такого вывода
    for (int i = 0; i < outputCount; i++) {
        if (outputs[i].type == type && 
            (type == OutputType::TELNET || outputs[i].handler == handler)) {
            outputs[i].minLevel = minLevel;
            outputs[i].enabled = true;
            return true;
        }
    }
    
    // Добавляем новый вывод
    outputs[outputCount].type = type;
    outputs[outputCount].handler = handler;  // Для Telnet будет nullptr
    outputs[outputCount].minLevel = minLevel;
    outputs[outputCount].enabled = true;
    outputs[outputCount].addPrefix = addPrefix;
    outputs[outputCount].addTimestamp = addTimestamp;
    outputCount++;
    
    return true;
}

void Logger::removeOutput(OutputType type, void* handler) {
    for (int i = 0; i < outputCount; i++) {
        if (outputs[i].type == type && 
            (handler == nullptr || outputs[i].handler == handler)) {
            // Сдвигаем остальные выводы
            for (int j = i; j < outputCount - 1; j++) {
                outputs[j] = outputs[j + 1];
            }
            outputCount--;
            break;
        }
    }
}

void Logger::enableOutput(OutputType type, bool enabled) {
    for (int i = 0; i < outputCount; i++) {
        if (outputs[i].type == type) {
            outputs[i].enabled = enabled;
        }
    }
}

const char* Logger::levelToString(LogLevel level) {
    switch (level) {
        case LogLevel::ERROR:   return "ERROR"; // Только критические ошибки
        case LogLevel::WARNING: return "WARN";  // Предупреждения и ошибки
        case LogLevel::INFO:    return "INFO";  // Информационные сообщения (по умолчанию)
        case LogLevel::DEBUG:   return "DEBUG"; // Отладочные сообщения
        case LogLevel::TRACE:   return "TRACE"; // Детальная трассировка
        default:                return "UNK";
    }
}

void Logger::formatMessage(char* buffer, size_t size, LogLevel level, 
                          const char* module, const char* message) {
    // Формат: [TIME][LEVEL][MODULE] message с выравниванием LEVEL по ширине 5
    const char* levelStr = levelToString(level);
    snprintf(buffer, size, "[%lu][%-5s][%s] %s", 
             millis() / 1000, 
             levelStr,
             module,
             message);
}

void Logger::log(LogLevel level, const char* module, const char* format, ...) {
    // Форматируем сообщение один раз для всех выводов
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    
    // Форматируем полное сообщение с префиксом
    char fullMessage[300];
    formatMessage(fullMessage, sizeof(fullMessage), level, module, message);
    
    // Отправляем во все включенные выводы с соответствующим уровнем
    for (int i = 0; i < outputCount; i++) {
        if (!outputs[i].enabled) continue;
        if (static_cast<int>(level) > static_cast<int>(outputs[i].minLevel)) continue;
        
        const char* outputMsg = outputs[i].addPrefix ? fullMessage : message;
        
        switch (outputs[i].type) {
            case OutputType::UART: {
                auto* serial = static_cast<HardwareSerial*>(outputs[i].handler);
                if (outputs[i].addPrefix) {
                    serial->println(fullMessage);
                } else {
                    if (outputs[i].addTimestamp) {
                        serial->printf("[%lu] %s\n", millis() / 1000, message);
                    } else {
                        serial->println(message);
                    }
                }
                break;
            }
            
            // case OutputType::TELNET: {
            //     auto* client = static_cast<WiFiClient*>(outputs[i].handler);
            //     if (client->connected()) {
            //         if (outputs[i].addPrefix) {
            //             client->println(fullMessage);
            //         } else {
            //             if (outputs[i].addTimestamp) {
            //                 client->printf("[%lu] %s\r\n", millis() / 1000, message);
            //             } else {
            //                 client->printf("%s\r\n", message);
            //             }
            //         }
            //     }
            //     break;
            // }
            case OutputType::TELNET: {
                // *** ИЗМЕНЕНО: Используем глобальный объект telnet ***
                extern TelnetCommandProcessor telnet;
                telnet.broadcastLog(outputMsg);
                break;
            }

            case OutputType::MQTT:
                // TODO: Реализовать позже
                break;
                
            case OutputType::FILE_SD:
                // TODO: Реализовать позже
                break;
                
            default:
                break;
        }
    }
}

// *** НОВЫЙ МЕТОД ***
void Logger::addTelnetClient(WiFiClient* client) {
    if (!client || !client->connected()) return;
    
    // Добавляем в вектор клиентов
    telnetClients.push_back(client);
    
    // Также добавляем как вывод для логгера
    LogOutput telnetOut;
    telnetOut.type = OutputType::TELNET;
    telnetOut.minLevel = LogLevel::DEBUG;  // Можно настроить
    telnetOut.handler = client;
    telnetOut.enabled = true;
    telnetOut.addPrefix = true;
    telnetOut.addTimestamp = true;
    
    if (outputCount < 5) {
        outputs[outputCount++] = telnetOut;
    }
}

// *** НОВЫЙ МЕТОД ***
void Logger::removeTelnetClient(WiFiClient* client) {
    // Удаляем из вектора
    for (auto it = telnetClients.begin(); it != telnetClients.end(); ++it) {
        if (*it == client) {
            telnetClients.erase(it);
            break;
        }
    }
    
    // Удаляем из outputs
    for (int i = 0; i < outputCount; i++) {
        if (outputs[i].type == OutputType::TELNET && outputs[i].handler == client) {
            // Сдвигаем остальные выводы
            for (int j = i; j < outputCount - 1; j++) {
                outputs[j] = outputs[j + 1];
            }
            outputCount--;
            break;
        }
    }
    
    delete client;  // Освобождаем память
}

// *** ИСПРАВЛЕНА функция handleTelnetClients ***
void Logger::handleTelnetClients() {
    static WiFiServer telnetServer(23);
    static bool serverStarted = false;
    
    if (!serverStarted) {
        telnetServer.begin();
        serverStarted = true;
    }
    
    // Принимаем новых клиентов
#if ESP_IDF_VERSION_MAJOR >= 4  // Для новых версий
    WiFiClient client = telnetServer.accept();
#else  // Для старых версий
    WiFiClient client = telnetServer.available();
#endif
    if (client) {
        // Создаем новый клиент в куче
        WiFiClient* newClient = new WiFiClient(client);
        
        // Добавляем клиента
        addTelnetClient(newClient);
        
        // Отправляем приветствие
        newClient->println("Connected to ESP32 Logger\r\n");
        
        // Логируем подключение
        if (outputs[0].enabled) {  // Если есть UART вывод
            Serial.printf("[%lu][INFO ][LOGGER] Новый Telnet клиент подключен\n", millis() / 1000);
        }
    }
}

// *** ИСПРАВЛЕНА функция cleanupTelnetClients ***
void Logger::cleanupTelnetClients() {
    // Создаем копию вектора для безопасного удаления
    std::vector<WiFiClient*> clientsToRemove;
    
    for (auto client : telnetClients) {
        if (!client->connected()) {
            clientsToRemove.push_back(client);
        }
    }
    
    // Удаляем отключившихся клиентов
    for (auto client : clientsToRemove) {
        removeTelnetClient(client);
    }
}