#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

struct TopicConfig {
    String temperature = "iai/esp/temperature";
    String humidity = "iai/esp/humidity";
    String pressure = "iai/esp/pressure";
    String time = "iai_esp/current_time";
    String status = "bridge/status";
    
    String remote_prefix = "remote_IAI/";
    String remote_commands = "remote/#";
    
    void toJson(JsonObject obj) const {
        JsonObject local = obj["local"].to<JsonObject>();
        local["temperature"] = temperature;
        local["humidity"] = humidity;
        local["pressure"] = pressure;
        local["time"] = time;
        local["status"] = status;
        
        JsonObject remote = obj["remote"].to<JsonObject>();
        remote["prefix"] = remote_prefix;
        remote["commands"] = remote_commands; // TODO: задействовать в бизнес-логике
    }
    
    void fromJson(const JsonObject& obj) {
        if (obj["local"].is<JsonObject>()) {
            JsonObject local = obj["local"];
            temperature = local["temperature"] | temperature;
            humidity = local["humidity"] | humidity;
            pressure = local["pressure"] | pressure;
            time = local["time"] | time;
            status = local["status"] | status;
        }
        
        if (obj["remote"].is<JsonObject>()) {
            JsonObject remote = obj["remote"];
            remote_prefix = remote["prefix"] | remote_prefix;
            remote_commands = remote["commands"] | remote_commands; // TODO: задействовать в бизнес-логике
        }
    }
};

struct BridgeConfig {
    String wifi_ssid;
    String wifi_password;
    
    int mqtt_local_port = 1883;
    String mqtt_local_user;
    String mqtt_local_pass;
    
    String mqtt_remote_host;
    int mqtt_remote_port = 1883;
    String mqtt_remote_user;
    String mqtt_remote_pass;
    
    String gsm_apn;
    String gsm_user;
    String gsm_pass;
    String sim_pin;
    
    String device_name = "ESP32-Bridge";
    int heartbeat_interval = 60;
    int sensor_interval = 180;
    
    TopicConfig topics;
    String log_level = "INFO";
    
    void toJson(JsonObject doc) const {
        doc["wifi_ssid"] = wifi_ssid;
        //if (wifi_password.length() > 0) doc["wifi_password"] = "********";
        doc["wifi_password"] = wifi_password;
        
        doc["mqtt_local_port"] = mqtt_local_port;
        doc["mqtt_local_user"] = mqtt_local_user;
        doc["mqtt_local_pass"] = mqtt_local_pass;;
        
        doc["mqtt_remote_host"] = mqtt_remote_host;
        doc["mqtt_remote_port"] = mqtt_remote_port;
        doc["mqtt_remote_user"] = mqtt_remote_user;
        doc["mqtt_remote_pass"] = mqtt_remote_pass;
        
        doc["gsm_apn"] = gsm_apn;
        doc["gsm_user"] = gsm_user;
        doc["gsm_pass"] = gsm_pass;
        doc["sim_pin"] = sim_pin;
        
        doc["device_name"] = device_name;
        doc["heartbeat_interval"] = heartbeat_interval;
        doc["sensor_interval"] = sensor_interval;
        doc["log_level"] = log_level;
        
        JsonObject topicsObj = doc["topics"].to<JsonObject>();
        topics.toJson(topicsObj);
    }
    
    void fromJson(const JsonObject& doc) {
        Serial.printf("[JSON] Парсинг конфига\n");////
        // WiFi SSID - обновляем всегда
        wifi_ssid = doc["wifi_ssid"] | "";
        Serial.printf("[JSON] wifi_ssid='%s'\n", wifi_ssid.c_str());////
        // Обновляем пароль только если пришло НЕ специальное значение
        if (doc["wifi_password"].is<const char*>()) {////
            String newPass = doc["wifi_password"].as<String>();
            Serial.printf("[JSON] wifi_password в JSON: '%s' (длина %d)\n", 
                        newPass.c_str(), newPass.length());
            
            if (newPass != "**KEEP**" && newPass.length() > 0) {
                wifi_password = newPass;
                Serial.printf("[JSON] Пароль обновлен на '%s'\n", wifi_password.c_str());
            } else {
                Serial.printf("[JSON] Пароль сохранен: '%s'\n", wifi_password.c_str());
            }
        } else {
                Serial.printf("[JSON] wifi_password отсутствует в JSON\n");
        }////

        if (doc["wifi_password"].is<const char*>() && 
            doc["wifi_password"].as<String>() != "**KEEP**" &&
            doc["wifi_password"].as<String>().length() > 0) {
            wifi_password = doc["wifi_password"].as<String>();
        }
        // Если поля нет или оно пустое - оставляем текущее значение
        
        //TODO: убрать после отладки
        // Serial.printf("[CFG] fromJson: wifi_ssid='%s'\n", wifi_ssid.c_str());
        // Serial.printf("[CFG] fromJson: wifi_password='%s'\n", wifi_password.c_str());
        
        // Аналогично для других паролей
        if (doc["mqtt_local_pass"].is<const char*>() && 
            doc["mqtt_local_pass"].as<String>() != "**KEEP**" &&
            doc["mqtt_local_pass"].as<String>().length() > 0) {
            mqtt_local_pass = doc["mqtt_local_pass"].as<String>();
        }
        
        if (doc["mqtt_remote_pass"].is<const char*>() &&
            doc["mqtt_remote_pass"].as<String>() != "**KEEP**" && 
            doc["mqtt_remote_pass"].as<String>().length() > 0) {
            mqtt_remote_pass = doc["mqtt_remote_pass"].as<String>();
        }
        
        if (doc["gsm_pass"].is<const char*>() && 
            doc["gsm_pass"].as<String>() != "**KEEP**" &&
            doc["gsm_pass"].as<String>().length() > 0) {
            gsm_pass = doc["gsm_pass"].as<String>();
        }
        
        if (doc["sim_pin"].is<const char*>() &&
            doc["sim_pin"].as<String>() != "**KEEP**" &&
            doc["sim_pin"].as<String>().length() > 0) {
            sim_pin = doc["sim_pin"].as<String>();
        }
        
        // Остальные поля (не пароли) - обновляем всегда
        mqtt_local_port = doc["mqtt_local_port"] | 1883;
        mqtt_local_user = doc["mqtt_local_user"] | "";
        
        mqtt_remote_host = doc["mqtt_remote_host"] | "";
        mqtt_remote_port = doc["mqtt_remote_port"] | 1883;
        mqtt_remote_user = doc["mqtt_remote_user"] | "";
        
        gsm_apn = doc["gsm_apn"] | "";
        gsm_user = doc["gsm_user"] | "";
        
        device_name = doc["device_name"] | "ESP32-Bridge";
        heartbeat_interval = doc["heartbeat_interval"] | 60;
        sensor_interval = doc["sensor_interval"] | 180;
        log_level = doc["log_level"] | "INFO";
        
        if (doc["topics"].is<JsonObject>()) {
            topics.fromJson(doc["topics"]);
        }
    }
};