#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include <vector>
#include <map>

// Размер буфера для команд
#ifndef TELNET_BUFFER_SIZE
#define TELNET_BUFFER_SIZE 128
#endif

// Максимальное количество клиентов
#ifndef TELNET_MAX_CLIENTS
#define TELNET_MAX_CLIENTS 2
#endif

// Структура команды
struct TelnetCommand {
    String name;
    String description;
    std::function<void(WiFiClient*, const std::vector<String>&)> handler;
};

struct ClientInfo {
    bool connected;
    bool loggingEnabled;
    IPAddress remoteIP;
};

class TelnetCommandProcessor {
public:
    TelnetCommandProcessor(uint16_t port = 23);
    ~TelnetCommandProcessor();
    
    // Инициализация
    void begin();
    
    // Обработка клиентов (вызывать в loop)
    void process();
    
    // Регистрация команд
    void registerCommand(const String& name, const String& description,
                        std::function<void(WiFiClient*, const std::vector<String>&)> handler);
    
    // *** НОВОЕ: Отправка лога всем клиентам, у которых включен лог ***
    void broadcastLog(const String& message);
    
    // *** НОВОЕ: Включение/выключение лога для клиента ***
    void enableLogging(WiFiClient* client, bool enable);

    // *** НОВЫЙ МЕТОД ***
    ClientInfo getClientInfo(WiFiClient* client) const;
    std::vector<ClientInfo> getAllClientsInfo() const;
    
    // Статистика
    size_t getClientCount() const { return clients.size(); }
    size_t getCommandCount() const { return commands.size(); }
    
private:
    struct TelnetClient {
        WiFiClient* client;
        bool loggingEnabled;  // Флаг: выводить ли логи этому клиенту
        
        TelnetClient(WiFiClient* c) : client(c), loggingEnabled(false) {}
    };
    
    WiFiServer server;
    std::vector<TelnetClient> clients;
    std::map<String, TelnetCommand> commands;
    
    char buffer[TELNET_BUFFER_SIZE];
    size_t bufferIndex;
    
    // Обработка клиента
    void processClient(TelnetClient& telnetClient);
    
    // Парсинг и выполнение команды
    void executeCommand(WiFiClient* client, const String& cmdLine);
    
    // Разбор строки на аргументы
    std::vector<String> parseArgs(const String& cmdLine);
    
    // Отправка приветствия
    void sendWelcome(WiFiClient* client);
    
    // Очистка отключившихся клиентов
    void cleanupClients();
    
    // Поиск клиента по указателю
    TelnetClient* findClient(WiFiClient* client);
};