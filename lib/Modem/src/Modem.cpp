#include "Modem.h"

extern HardwareSerial SerialMon;

Modem::Modem() : tmodem(nullptr), tclient(nullptr), initialized(false) {}

bool Modem::begin(HardwareSerial &serial, int rxPin_, int txPin_, uint32_t baud) {
    serialPtr = &serial;
    rxPin = rxPin_;
    txPin = txPin_;
    
    serialPtr->begin(baud, SERIAL_8N1, rxPin, txPin);
    delay(3000); // Даем модему время на инициализацию
    
    #ifdef DUMP_AT_COMMANDS
    // Создаем дебаггер если нужно
    //extern HardwareSerial SerialMon; // Предполагаем что SerialMon объявлен глобально
    debugger = new StreamDebugger(*serialPtr, SerialMon);
    tmodem = new TinyGsm(*debugger);
    #else
    tmodem = new TinyGsm(*serialPtr);
    #endif
    
    tclient = new TinyGsmClient(*tmodem);
    initialized = true;
    
    return true;
}

bool Modem::sendATCommand(const String& cmd, const String& expected, unsigned long timeout) {
    if (!serialPtr) return false;
    
    serialPtr->println(cmd);
    
    String response;
    unsigned long start = millis();
    
    while (millis() - start < timeout) {
        while (serialPtr->available()) {
            char c = serialPtr->read();
            response += c;
            if (response.indexOf(expected) != -1) {
                return true;
            }
        }
        delay(10);
    }
    
    return false;
}

bool Modem::initModem() {
    if (!tmodem) return false;
    
    // Проверяем отвечает ли модем
    if (!ensureResponds()) {
        return false;
    }
    
    return tmodem->init();
}

String Modem::getModemInfo() {
    if (!tmodem) return String();
    return tmodem->getModemInfo();
}

int Modem::getSimStatus() {
    if (!tmodem) return 0;
    return tmodem->getSimStatus();
}

bool Modem::simUnlock(const char* pin) {
    if (!tmodem) return false;
    return tmodem->simUnlock(pin);
}

bool Modem::waitForNetwork(unsigned long timeout) {
    if (!tmodem) return false;
    
    unsigned long start = millis();
    while (millis() - start < timeout) {
        if (tmodem->waitForNetwork()) {
            return true;
        }
        delay(1000);
    }
    return false;
}

bool Modem::gprsConnect(const char* apn, const char* user, const char* pass) {
    if (!tmodem) return false;
    return tmodem->gprsConnect(apn, user ? user : "", pass ? pass : "");
}

void Modem::gprsDisconnect() {
    if (tmodem) tmodem->gprsDisconnect();
}

bool Modem::isGprsConnected() {
    return tmodem ? tmodem->isGprsConnected() : false;
}

String Modem::getLocalIP() {
    return tmodem ? tmodem->getLocalIP() : String();
}

int Modem::getSignalQuality() {
    return tmodem ? tmodem->getSignalQuality() : 99;
}

float Modem::getSignalDbm() {
    int csq = getSignalQuality();
    if (csq == 99) return -INFINITY;
    if (csq >= 0 && csq <= 31) return csq - 113;
    return NAN;
}

String Modem::getGSMDateTime(TinyGSMDateTimeFormat format) {
    return tmodem ? tmodem->getGSMDateTime(format) : String();
}

bool Modem::softReset() {
    if (!serialPtr) return false;
    
    sendATCommand("AT+CRESET");
    delay(8000); // Ждем перезагрузки
    
    return ensureResponds(5000);
}

bool Modem::hardReset() {
    if (!serialPtr) return false;
    
    sendATCommand("AT+CPOWD=1");
    delay(5000); // Ждем выключения
    
    // Пытаемся "разбудить" модем
    unsigned long start = millis();
    while (millis() - start < 30000) {
        if (sendATCommand("AT", "OK", 500)) {
            return true;
        }
        delay(1000);
    }
    
    return false;
}

bool Modem::ensureResponds(unsigned long timeoutMs) {
    if (!serialPtr) return false;
    
    unsigned long start = millis();
    while (millis() - start < timeoutMs) {
        if (sendATCommand("AT", "OK", 500)) {
            return true;
        }
        delay(500);
    }
    return false;
}

bool Modem::fullRecovery() {
    // Попытка полного восстановления модема
    if (ensureResponds()) {
        return true;
    }
    
    if (softReset()) {
        return true;
    }
    
    return hardReset();
}

TinyGsm& Modem::getTinyGsm() {
    return *tmodem;
}

TinyGsmClient& Modem::getClient() {
    if (!initialized || !tclient) {
        if (debug) {
            debug->println("Modem::getClient() вызван до begin()!");
        }
        while(1) { delay(100); }
    }
    return *tclient;
}