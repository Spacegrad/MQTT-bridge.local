// Веб-интерфейс для настройки
#include <ESPAsyncWebServer.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include "WebServer.h"
#include "ConfigManager.h"
#include "RulesEngine.h"
#include "Logger.h"

WebConfigServer::WebConfigServer(ConfigManager* cfg, RulesEngine* r, bool mode) 
    : server(80), config(cfg), rules(r), apMode(mode) {}

void WebConfigServer::begin() {
    setupRoutes();
    server.begin();
    LOG_INFO("WEB", "Сервер запущен на порту 80");
    LOG_INFO("WEB", "Доступные страницы:");
    LOG_INFO("WEB", "  http://[IP]/");
    LOG_INFO("WEB", "  http://[IP]/config.html");
    LOG_INFO("WEB", "  http://[IP]/topics.html");
}

void WebConfigServer::setupRoutes() {
    // Главная страница конфигурации
    server.on("/", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(SPIFFS, "/index.html", "text/html");
    });
    
    server.on("/config", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(SPIFFS, "/index.html", "text/html");
    });
    
    server.on("/rules", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(SPIFFS, "/rules.html", "text/html");
    });
    
    // API endpoints
    server.on("/api/config", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleConfigGet(request);
    });
    
    server.on("/api/config", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleConfigPost(request);
    });
    
    server.on("/api/rules", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleRulesGet(request);
    });
    
    server.on("/api/rules/add", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleRulesAdd(request);
    });
    
    server.on("/api/rules/del", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleRulesDel(request);
    });
    
    server.on("/api/restart", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleRestart(request);
    });

    // Новая страница для топиков
    server.on("/topics", HTTP_GET, [this](AsyncWebServerRequest *request) {
        request->send(SPIFFS, "/topics.html", "text/html");
    });
    
    // API для получения/сохранения топиков
    server.on("/api/topics", HTTP_GET, [this](AsyncWebServerRequest *request) {
        handleTopicsGet(request);
    });
    
    server.on("/api/topics", HTTP_POST, [this](AsyncWebServerRequest *request) {
        handleTopicsPost(request);
    });

    // WiFi API endpoints
    server.on("/api/wifi/scan", HTTP_GET, [this](AsyncWebServerRequest *request) {
        wifiManager.handleWiFiScan(request);
    });

    server.on("/api/wifi/connect", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
        [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
            wifiManager.handleWiFiConnect(request);
        }
    );

    server.on("/api/wifi/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        wifiManager.handleWiFiStatus(request);
    });
    
    server.on("/api/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
        StaticJsonDocument<512> doc;
        doc["mode"] = apMode ? "AP" : "STA";
        doc["ip"] = apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
        doc["wifi_connected"] = (WiFi.status() == WL_CONNECTED);
        doc["heap"] = ESP.getFreeHeap();
        doc["uptime"] = millis() / 1000;
        
        String response;
        serializeJson(doc, response);
        request->send(200, "application/json", response);
    });
    
    // Captive Portal (перенаправление на главную)
    server.onNotFound([this](AsyncWebServerRequest *request) {
        if (apMode) {
            request->redirect("http://192.168.4.1/config");
        } else {
            handleNotFound(request);
        }
    });
}

void WebConfigServer::handleConfigGet(AsyncWebServerRequest *request) {
    BridgeConfig cfg = config->getConfig();
    
    StaticJsonDocument<1024> doc;
    doc["wifi_ssid"] = cfg.wifi_ssid;
    doc["mqtt_local_port"] = cfg.mqtt_local_port;
    doc["mqtt_local_user"] = cfg.mqtt_local_user;
    doc["mqtt_remote_host"] = cfg.mqtt_remote_host;
    doc["mqtt_remote_port"] = cfg.mqtt_remote_port;
    doc["mqtt_remote_user"] = cfg.mqtt_remote_user;
    doc["gsm_apn"] = cfg.gsm_apn;
    doc["gsm_user"] = cfg.gsm_user;
    doc["device_name"] = cfg.device_name;
    doc["heartbeat_interval"] = cfg.heartbeat_interval;
    doc["sensor_interval"] = cfg.sensor_interval;
    // Не отправляем пароли!
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
}

void WebConfigServer::handleConfigPost(AsyncWebServerRequest *request) {
    if (!request->hasParam("body", true)) {
        request->send(400, "application/json", "{\"error\":\"No data\"}");
        return;
    }
    
    String body = request->getParam("body", true)->value();
    StaticJsonDocument<1024> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error) {
        request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
        return;
    }
    
    BridgeConfig cfg = config->getConfig();
    
    // Обновляем только те поля, что пришли
    if (doc.containsKey("wifi_ssid")) cfg.wifi_ssid = doc["wifi_ssid"].as<String>();
    if (doc.containsKey("wifi_password")) cfg.wifi_password = doc["wifi_password"].as<String>();
    if (doc.containsKey("mqtt_local_port")) cfg.mqtt_local_port = doc["mqtt_local_port"];
    if (doc.containsKey("mqtt_local_user")) cfg.mqtt_local_user = doc["mqtt_local_user"].as<String>();
    if (doc.containsKey("mqtt_local_pass")) cfg.mqtt_local_pass = doc["mqtt_local_pass"].as<String>();
    if (doc.containsKey("mqtt_remote_host")) cfg.mqtt_remote_host = doc["mqtt_remote_host"].as<String>();
    if (doc.containsKey("mqtt_remote_port")) cfg.mqtt_remote_port = doc["mqtt_remote_port"];
    if (doc.containsKey("mqtt_remote_user")) cfg.mqtt_remote_user = doc["mqtt_remote_user"].as<String>();
    if (doc.containsKey("mqtt_remote_pass")) cfg.mqtt_remote_pass = doc["mqtt_remote_pass"].as<String>();
    if (doc.containsKey("gsm_apn")) cfg.gsm_apn = doc["gsm_apn"].as<String>();
    if (doc.containsKey("gsm_user")) cfg.gsm_user = doc["gsm_user"].as<String>();
    if (doc.containsKey("gsm_pass")) cfg.gsm_pass = doc["gsm_pass"].as<String>();
    if (doc.containsKey("sim_pin")) cfg.sim_pin = doc["sim_pin"].as<String>();
    if (doc.containsKey("device_name")) cfg.device_name = doc["device_name"].as<String>();
    if (doc.containsKey("heartbeat_interval")) cfg.heartbeat_interval = doc["heartbeat_interval"];
    if (doc.containsKey("sensor_interval")) cfg.sensor_interval = doc["sensor_interval"];
    
    config->setConfig(cfg);
    config->save();
    
    request->send(200, "application/json", "{\"success\":true}");
}

void WebConfigServer::handleRulesGet(AsyncWebServerRequest *request) {
    auto rulesList = rules->getRules();
    
    StaticJsonDocument<2048> doc;
    JsonArray arr = doc.createNestedArray("rules");
    
    for (const auto& rule : rulesList) {
        arr.add(rule);
    }
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
}

void WebConfigServer::handleRulesAdd(AsyncWebServerRequest *request) {
    if (!request->hasParam("body", true)) {
        request->send(400, "application/json", "{\"error\":\"No data\"}");
        return;
    }
    
    String body = request->getParam("body", true)->value();
    StaticJsonDocument<512> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error || !doc.containsKey("rule")) {
        request->send(400, "application/json", "{\"error\":\"Invalid data\"}");
        return;
    }
    
    String rule = doc["rule"].as<String>();
    
    if (rules->addRule(rule)) {
        request->send(200, "application/json", "{\"success\":true}");
    } else {
        request->send(400, "application/json", "{\"success\":false,\"error\":\"Invalid rule format\"}");
    }
}

void WebConfigServer::handleRulesDel(AsyncWebServerRequest *request) {
    if (!request->hasParam("body", true)) {
        request->send(400, "application/json", "{\"error\":\"No data\"}");
        return;
    }
    
    String body = request->getParam("body", true)->value();
    StaticJsonDocument<256> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error || !doc.containsKey("index")) {
        request->send(400, "application/json", "{\"error\":\"Invalid data\"}");
        return;
    }
    
    int index = doc["index"];
    
    if (rules->removeRule(index)) {
        request->send(200, "application/json", "{\"success\":true}");
    } else {
        request->send(400, "application/json", "{\"success\":false,\"error\":\"Invalid index\"}");
    }
}

void WebConfigServer::handleRestart(AsyncWebServerRequest *request) {
    request->send(200, "application/json", "{\"success\":true}");
    delay(1000);
    ESP.restart();
}

void WebConfigServer::handleNotFound(AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not found");
}

String WebConfigServer::getContentType(const String& filename) {
    if (filename.endsWith(".html")) return "text/html";
    if (filename.endsWith(".css")) return "text/css";
    if (filename.endsWith(".js")) return "application/javascript";
    if (filename.endsWith(".json")) return "application/json";
    return "text/plain";
}

void WebConfigServer::handleTopicsGet(AsyncWebServerRequest *request) {
    BridgeConfig cfg = config->getConfig();
    
    StaticJsonDocument<1024> doc;
    cfg.topics.toJson(doc);
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
}

void WebConfigServer::handleTopicsPost(AsyncWebServerRequest *request) {
    if (!request->hasParam("body", true)) {
        request->send(400, "application/json", "{\"error\":\"No data\"}");
        return;
    }
    
    String body = request->getParam("body", true)->value();
    StaticJsonDocument<1024> doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error) {
        request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
        return;
    }
    
    BridgeConfig cfg = config->getConfig();
    cfg.topics.fromJson(doc.as<JsonObject>());
    config->setConfig(cfg);
    config->save();
    
    request->send(200, "application/json", "{\"success\":true}");
}