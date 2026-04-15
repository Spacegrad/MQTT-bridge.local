#pragma once

#include <Arduino.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include "ConfigStructs.h"

class ConfigManager {
private:
    BridgeConfig config;
    String configPath = "/config.json";
    bool loaded;
    static ConfigManager* instance;
    
// public:
//     ConfigManager() : loaded(false) {}
    
//     bool begin() {
//         if (!SPIFFS.begin(true)) {
//             Serial.println("SPIFFS mount failed");
//             return false;
//         }
//         return load();
//     }
    
//     bool load() {
//         if (!SPIFFS.exists(configPath)) {
//             // Создаем конфиг по умолчанию
//             save();
//             loaded = true;
//             return true;
//         }
        
//         File file = SPIFFS.open(configPath, "r");
//         if (!file) {
//             Serial.println("Failed to open config file");
//             return false;
//         }
        
//         StaticJsonDocument<2048> doc;
//         DeserializationError error = deserializeJson(doc, file);
//         file.close();
        
//         if (error) {
//             Serial.println("Failed to parse config file");
//             return false;
//         }
        
//         config.fromJson(doc.as<JsonObject>());
//         loaded = true;
//         return true;
//     }
    
//     bool save() {
//         File file = SPIFFS.open(configPath, "w");
//         if (!file) {
//             Serial.println("Failed to open config file for writing");
//             return false;
//         }
        
//         StaticJsonDocument<2048> doc;
//         config.toJson(doc.as<JsonObject>());
        
//         if (serializeJson(doc, file) == 0) {
//             Serial.println("Failed to write config file");
//             file.close();
//             return false;
//         }
        
//         file.close();
//         return true;
//     }
    
//     BridgeConfig& getConfig() { return config; }
//     void setConfig(const BridgeConfig& newConfig) { config = newConfig; }
    
//     bool hasWiFiCredentials() {
//         return config.wifi_ssid.length() > 0;
//     }

//         // Новые методы для веб-интерфейса
//     String exportToJson();              // Экспорт без паролей
//     bool importFromJson(const String& json); // Импорт из веб-формы
    
//     // Утилиты
//     void resetToDefaults();
//     void listFiles();
    
//     // Статический доступ для колбэков
//     static ConfigManager* getInstance();
public:
    ConfigManager();
    
    bool begin();
    bool load();
    bool save();
    
    BridgeConfig& get();
    void set(const BridgeConfig& newConfig);
    
    bool hasWiFiCredentials();
    void resetToDefaults();
    void listFiles();
    
    String getLocalTopic(const String& name);
    String getRemoteTopic(const String& localTopic);
    String getRemotePrefix();
    
    // Для веб-интерфейса
    String exportToJson();
    bool importFromJson(const String& json);
    
    static ConfigManager* getInstance();
    
    // Вспомогательные методы для доступа к топикам
    // String getLocalTopic(const String& name) {
    //     if (name == "temperature") return config.topics.temperature;
    //     if (name == "humidity") return config.topics.humidity;
    //     if (name == "pressure") return config.topics.pressure;
    //     if (name == "time") return config.topics.time;
    //     if (name == "status") return config.topics.status;
    //     return "";
    // }
    
    // String getRemoteTopic(const String& localTopic) {
    //     return config.topics.remote_prefix + localTopic;
    // }
    
    // String getRemotePrefix() { return config.topics.remote_prefix; }
};