// Управление WiFi + Captive Portal
#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include "ConfigManager.h"
#include "Logger.h"

class WiFiManager {
private:
    ConfigManager* config;
    DNSServer dnsServer;
    //AsyncWebServer server; //Конфликтует с веб-сервером в setup()
    
    bool apMode;
    String apSSID;
    String apPassword;
    IPAddress apIP;
    
    unsigned long connectionTimeout;
    unsigned long lastAttempt;
    uint8_t connectRetries;
    unsigned long apStartTime;
    bool captivePortalActive;
    
    void startAccessPoint();
    void startDNSServer();
    //void setupWebServer();
    
public:
    WiFiManager(ConfigManager* cfg);
    
    void begin();
    void handle();
    
    bool isAPMode() const { return apMode; }
    bool isConnected() const { return WiFi.status() == WL_CONNECTED; }
    String getLocalIP() const;
    String getAPIP() const { return apIP.toString(); }
    
    bool connectToWiFi(const String& ssid, const String& pass, bool save = false);
    void startAPMode(const String& ssid = "", const String& pass = "");
    void stopAPMode();
    
    // Callbacks for web interface
    void handleWiFiScan(AsyncWebServerRequest *request);
    void handleWiFiConnect(AsyncWebServerRequest *request);
    void handleWiFiStatus(AsyncWebServerRequest *request);
    // Сброс WiFi конфигурации и переход в AP режим по кнопке Reset
    void resetToAPMode();
    // Полный сброс к заводским настройкам
    void factoryReset();
};