#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include <vector>

// Уровни логирования
enum class LogLevel {
    ERROR = 0,
    WARNING = 1,
    INFO = 2,
    DEBUG = 3,
    TRACE = 4
};

// Типы вывода
enum class OutputType {
    UART,
    TELNET,
    MQTT,
    FILE_SD,
    CUSTOM
};

// Структура для настройки вывода
struct LogOutput {
    OutputType type;
    LogLevel minLevel;
    void* handler;           // Указатель на объект (Serial, WiFiClient, PubSubClient и т.д.)
    bool enabled;
    bool addPrefix;          // Добавлять ли префикс с уровнем и временем
    bool addTimestamp;       // Добавлять ли временную метку
    
    LogOutput() : type(OutputType::UART), minLevel(LogLevel::INFO), 
                  handler(nullptr), enabled(true), addPrefix(true), addTimestamp(true) {}
};

class Logger {
private:
    static LogOutput outputs[5];
    static int outputCount;
    
    // *** ИЗМЕНЕНО: Вектор для Telnet клиентов вместо массива указателей ***
    static std::vector<WiFiClient*> telnetClients;
    
    static const char* levelToString(LogLevel level);
    static void formatMessage(char* buffer, size_t size, LogLevel level, 
                             const char* module, const char* message);
    
public:
    // Инициализация с базовым выводом в Serial
    static void begin(LogLevel defaultLevel = LogLevel::INFO);
    
    // Добавление различных выводов
    static bool addOutput(OutputType type, void* handler, 
                         LogLevel minLevel = LogLevel::INFO,
                         bool addPrefix = true, bool addTimestamp = true);
    
    // Удаление вывода
    static void removeOutput(OutputType type, void* handler = nullptr);
    
    // Включение/отключение вывода
    static void enableOutput(OutputType type, bool enabled);
    
    // Основная функция логирования
    static void log(LogLevel level, const char* module, const char* format, ...);
    
    // Обработка Telnet клиентов (вызывать в loop)
    static void handleTelnetClients();
    
    // Проверка активности Telnet клиентов
    static void cleanupTelnetClients();

    // *** НОВЫЙ МЕТОД: Добавление Telnet клиента ***
    static void addTelnetClient(WiFiClient* client);
    
    // *** НОВЫЙ МЕТОД: Удаление Telnet клиента ***
    static void removeTelnetClient(WiFiClient* client);
};

// Макросы для удобства использования
#define LOG_ERROR(module, fmt, ...)   Logger::log(LogLevel::ERROR, module, fmt, ##__VA_ARGS__)
#define LOG_WARN(module, fmt, ...)    Logger::log(LogLevel::WARNING, module, fmt, ##__VA_ARGS__)
#define LOG_INFO(module, fmt, ...)    Logger::log(LogLevel::INFO, module, fmt, ##__VA_ARGS__)
#define LOG_DEBUG(module, fmt, ...)   Logger::log(LogLevel::DEBUG, module, fmt, ##__VA_ARGS__)
#define LOG_TRACE(module, fmt, ...)   Logger::log(LogLevel::TRACE, module, fmt, ##__VA_ARGS__)

// Макросы для быстрого логирования с именем модуля из текущего файла
#define LOG_MODULE_ERROR(fmt, ...)   Logger::log(LogLevel::ERROR, __FILE__, fmt, ##__VA_ARGS__)
#define LOG_MODULE_INFO(fmt, ...)    Logger::log(LogLevel::INFO, __FILE__, fmt, ##__VA_ARGS__)
// и т.д.