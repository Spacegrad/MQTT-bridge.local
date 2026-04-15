//Веб-интерфейс для настройки
#pragma once
#include <ESPAsyncWebServer.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include "ConfigManager.h"
#include "Logger.h"

// Forward declaration
class WiFiManager; 

class WebConfigServer {
private:
    AsyncWebServer server;
    ConfigManager* config;
    WiFiManager* wifiManager;
    //RulesEngine* rules = nullptr; //Take it later
    
    void setupRoutes() {
        // Главная страница
        server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
            request->send(SPIFFS, "/index.html", "text/html");
        });
        
        server.on("/config.html", HTTP_GET, [](AsyncWebServerRequest *request) {
            request->send(SPIFFS, "/config.html", "text/html");
        });
        
        server.on("/topics.html", HTTP_GET, [](AsyncWebServerRequest *request) {
            request->send(SPIFFS, "/topics.html", "text/html");
        });
        
        server.on("/rules.html", HTTP_GET, [](AsyncWebServerRequest *request) {
            request->send(SPIFFS, "/rules.html", "text/html");
        });
        
        // API endpoints
        server.on("/api/config", HTTP_GET, [this](AsyncWebServerRequest *request) {
            String json = config->exportToJson();
            request->send(200, "application/json", json);
        });
        
        // Добавляем обработчик POST для сохранения конфигурации
        server.on("/api/config", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
            [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
                String body = String((char*)data).substring(0, len);
                
                LOG_DEBUG("WEB", "Получен POST /api/config, размер: %d", len);
                //LOG_DEBUG("WEB", "Получен POST /api/config, данные: %s", body.c_str());
                
                if (config->importFromJson(body)) {
                    config->save();
                    
                    // Отправляем успешный ответ
                    String response = "{\"success\":true,\"message\":\"Configuration saved\"}";
                    request->send(200, "application/json", response);
                    
                    LOG_INFO("WEB", "Конфигурация сохранена, перезагрузка...");
                    
                    // Перезагрузка через 1 секунду
                    delay(1000);
                    ESP.restart();
                } else {
                    String response = "{\"success\":false,\"message\":\"Invalid JSON\"}";
                    request->send(400, "application/json", response);
                    LOG_ERROR("WEB", "Ошибка сохранения конфигурации");
                }
            }
        );
        
        // Получение топиков
        server.on("/api/topics", HTTP_GET, [this](AsyncWebServerRequest *request) {
            BridgeConfig& cfg = config->get();
            JsonDocument doc;
            JsonObject topicsObj = doc.to<JsonObject>();  // Создаем JsonObject из документа
            cfg.topics.toJson(topicsObj);                 // Передаем JsonObject
            
            String response;
            serializeJson(doc, response);
            request->send(200, "application/json", response);
        });

        // Сохранение топиков
        server.on("/api/topics", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
            [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
                String body = String((char*)data).substring(0, len);
                
                JsonDocument doc;
                DeserializationError error = deserializeJson(doc, body);
                
                if (error) {
                    request->send(400, "application/json", "{\"success\":false,\"message\":\"Invalid JSON\"}");
                    return;
                }
                
                BridgeConfig& cfg = config->get();
                cfg.topics.fromJson(doc.as<JsonObject>());
                config->save();
                
                request->send(200, "application/json", "{\"success\":true}");
                LOG_INFO("WEB", "Топики сохранены");
            }
        );

        // API для правил (временно заглушка)
        server.on("/api/rules", HTTP_GET, [](AsyncWebServerRequest *request) {
            JsonDocument doc;
            JsonArray rules = doc["rules"].to<JsonArray>();
            // Пока пустой массив
            String response;
            serializeJson(doc, response);
            request->send(200, "application/json", response);
        });

        server.on("/api/rules/add", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
            [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
                request->send(200, "application/json", "{\"success\":true}");
            }
        );

        server.on("/api/rules/del", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
            [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
                request->send(200, "application/json", "{\"success\":true}");
            }
        );        

        // API для статуса
        server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
            JsonDocument doc;
            doc["status"] = "online";
            doc["uptime"] = millis() / 1000;
            doc["free_heap"] = ESP.getFreeHeap();
            doc["wifi_rssi"] = WiFi.RSSI();
            doc["wifi_ip"] = WiFi.localIP().toString();
            
            String response;
            serializeJson(doc, response);
            request->send(200, "application/json", response);
        });
        
        // API для перезагрузки
        server.on("/api/restart", HTTP_POST, [](AsyncWebServerRequest *request) {
            request->send(200, "application/json", "{\"success\":true}");
            delay(1000);
            ESP.restart();
        });
        
        // 404
        server.onNotFound([](AsyncWebServerRequest *request) {
            request->send(404, "text/plain", "Not found");
        });
    }
    
public:
    //WebConfigServer(ConfigManager* cfg) : server(80), config(cfg) {}
    WebConfigServer(ConfigManager* cfg, WiFiManager* wm) : server(80), config(cfg), wifiManager(wm) {}
    
    void begin() {
        setupRoutes();
        server.begin();
        LOG_INFO("WEB", "Сервер запущен на порту 80");
    }

    void handleWiFiScan(AsyncWebServerRequest *request);
    void handleWiFiConnect(AsyncWebServerRequest *request);
    void handleWiFiStatus(AsyncWebServerRequest *request);
};

// Если позже понадобится RulesEngine, добавьте второй конструктор:
// WebConfigServer(ConfigManager* cfg, RulesEngine* r) : server(80), config(cfg), rules(r) {}