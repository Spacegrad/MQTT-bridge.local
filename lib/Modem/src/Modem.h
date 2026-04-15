#pragma once
#include <Arduino.h>
#include <TinyGsmClient.h>

// Добавляем поддержку StreamDebugger
#ifdef DUMP_AT_COMMANDS
#include <StreamDebugger.h>
#endif

class Modem {
public:
    Modem();
    
    // Инициализация с поддержкой дебаггера
    bool begin(HardwareSerial &serial, int rxPin, int txPin, uint32_t baud = 115200);
    void setDebugPort(HardwareSerial *debugPort) { debug = debugPort; } // Новый метод
    
    // Базовые функции модема
    bool initModem();
    bool waitForNetwork(unsigned long timeout = 60000);
    String getModemInfo();
    int getSimStatus();
    bool simUnlock(const char* pin);
    //bool isInitialized() const { return initialized; }

    /* TODO: Add in the future*/
    // методы для мониторинга
    // float getBatteryVoltage() { /* AT+CBC */ }
    // String getOperatorName() { /* AT+COPS? */ }
    // int getRegistrationStatus() { /* AT+CREG? */ }
    
    // GPRS функции
    bool gprsConnect(const char* apn, const char* user = nullptr, const char* pass = nullptr);
    void gprsDisconnect();
    bool isGprsConnected();
    String getLocalIP();
    
    // Функции состояния
    int getSignalQuality();
    float getSignalDbm();
    String getGSMDateTime(TinyGSMDateTimeFormat format);
    
    // Функции восстановления
    bool softReset();
    bool hardReset();
    bool ensureResponds(unsigned long timeoutMs = 15000);
    bool fullRecovery();
    
    // Доступ к клиенту для MQTT
    TinyGsm& getTinyGsm();
    TinyGsmClient& getClient(); // всегда возвращает валидный объект после begin()

private:
    // TinyGsm* tmodem = nullptr;
    // TinyGsmClient* tclient = nullptr;
    TinyGsm* tmodem;
    TinyGsmClient* tclient;
    HardwareSerial* serialPtr = nullptr;
    HardwareSerial* debug = nullptr; // Добавить поле
    
    #ifdef DUMP_AT_COMMANDS
    StreamDebugger* debugger = nullptr;
    #endif
    
    bool initialized = false;
    int rxPin = -1;
    int txPin = -1;
    
    // Внутренние вспомогательные функции
    bool sendATCommand(const String& cmd, const String& expected = "OK", unsigned long timeout = 1000);
};