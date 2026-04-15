#include "WiFiManager.h"

WiFiManager::WiFiManager(ConfigManager* cfg) 
    : config(cfg), /* server(80), */ apMode(false), apIP(192,168,4,1),
      connectionTimeout(30000), lastAttempt(0), connectRetries(0),
      apStartTime(0), captivePortalActive(false) {
    
    BridgeConfig& cfgData = config->get();
    apSSID = cfgData.device_name + "-Config";
    if (apSSID.length() > 31) apSSID = "ESP32-Config";
    apPassword = ""; // Открытая сеть для простоты настройки
}

void WiFiManager::begin() {
    LOG_INFO("WIFI", "WiFiManager инициализация...");

    delay(100); // Небольшая задержка для стабилизации

    BridgeConfig& cfg = config->get();
    
    // Если есть сохраненный SSID, пытаемся подключиться
    if (cfg.wifi_ssid.length() > 0) {
        LOG_INFO("WIFI", "Попытка подключения к %s", cfg.wifi_ssid.c_str());
        
        WiFi.mode(WIFI_STA);
        WiFi.begin(cfg.wifi_ssid.c_str(), cfg.wifi_password.c_str());

        // Установить мощность WiFi (в дБм)
        // Диапазон: 8 дБм (минимум) до 20 дБм (максимум)
        // WiFi.setTxPower(WIFI_POWER_8_5dBm);  // Минимальная мощность
        // WiFi.setTxPower(WIFI_POWER_11dBm);   // Средняя мощность
        // WiFi.setTxPower(WIFI_POWER_13dBm);   // Выше среднего
        // WiFi.setTxPower(WIFI_POWER_15dBm);   // Высокая
        WiFi.setTxPower(WIFI_POWER_17dBm);   // Очень высокая
        // WiFi.setTxPower(WIFI_POWER_19dBm);   // Максимум (20 дБм)
        
        unsigned long start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < connectionTimeout) {
            delay(500);
            LOG_DEBUG("WIFI", ".");
        }
        
        if (WiFi.status() == WL_CONNECTED) {
            LOG_INFO("WIFI", "Подключено! IP: %s", WiFi.localIP().toString().c_str());
            apMode = false;
            return;
        } else {
            LOG_WARN("WIFI", "Не удалось подключиться к %s", cfg.wifi_ssid.c_str());
        }
    } else {
        LOG_WARN("WIFI", "SSID не настроен");
        startAccessPoint();
    }
    
    // Не удалось подключиться - запускаем точку доступа
    //startAccessPoint(); // Если SSID или пароль введен неправильно и так записан в конфиг, то через кнопку Reset можно ввести в режим АР
}

void WiFiManager::startAccessPoint() {
    LOG_INFO("WIFI", "Запуск точки доступа: %s", apSSID.c_str());

    // Отключаемся от предыдущего режима
    WiFi.disconnect(true);
    delay(100);
    
    WiFi.mode(WIFI_AP_STA);
    delay(100);
    WiFi.softAPConfig(apIP, apIP, IPAddress(255,255,255,0));

    // Устанавливаем низкую мощность 
    // WiFi.setTxPower(WIFI_POWER_8_5dBm);
    // int txPower = WiFi.getTxPower();
    // LOG_INFO("WIFI", "Установлена мощность TX: %d dBm", txPower);
    
    if (apPassword.length() > 0) {
        WiFi.softAP(apSSID.c_str(), apPassword.c_str());
        LOG_INFO("WIFI", "AP запущена с паролем");
    } else {
        WiFi.softAP(apSSID.c_str());
        LOG_INFO("WIFI", "AP запущена без пароля");
    }
    
    apMode = true;
    apStartTime = millis();
    
    LOG_INFO("WIFI", "IP адрес AP: %s", WiFi.softAPIP().toString().c_str());
    
    startDNSServer();
    //setupWebServer(); // We make it into setup()
}

void WiFiManager::startDNSServer() {
    dnsServer.start(53, "*", apIP);
    captivePortalActive = true;
    LOG_INFO("WIFI", "DNS сервер запущен для Captive Portal");
}

// void WiFiManager::setupWebServer() {
//     // Главная страница - перенаправление на конфиг
//     server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
//         request->redirect("/config.html");
//     });
    
//     // API для сканирования WiFi сетей
//     server.on("/api/wifi/scan", HTTP_GET, [this](AsyncWebServerRequest *request) {
//         handleWiFiScan(request);
//     });
    
//     // API для подключения к WiFi
//     server.on("/api/wifi/connect", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
//         [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
//             handleWiFiConnect(request);
//         }
//     );
    
//     // API для статуса WiFi
//     server.on("/api/wifi/status", HTTP_GET, [this](AsyncWebServerRequest *request) {
//         handleWiFiStatus(request);
//     });
    
//     server.begin();
//     LOG_INFO("WIFI", "Web сервер для настройки запущен на порту 80");
// }

void WiFiManager::handle() {
    if (apMode) {
        dnsServer.processNextRequest();
        
        // Автоматическое отключение AP через 10 минут, если никто не подключился
        if (apStartTime > 0 && millis() - apStartTime > 600000) {
            if (WiFi.softAPgetStationNum() == 0) {
                LOG_INFO("WIFI", "AP режим отключен (нет активности)");
                WiFi.softAPdisconnect(true);
                apMode = false;
                captivePortalActive = false;
            }
        }
    }
    
    // Если не в AP режиме, проверяем соединение
    if (!apMode && WiFi.status() != WL_CONNECTED) {
        if (millis() - lastAttempt > connectionTimeout) {
            lastAttempt = millis();
            connectRetries++;
            
            LOG_WARN("WIFI", "Соединение потеряно, попытка %d переподключения...", connectRetries);

        // TODO: Временный код для проверки
        // File fileConf = SPIFFS.open("/config.json", "r");
        // if (fileConf) {
        //     Serial.println("Content of config.json:");
        //     while (fileConf.available()) {
        //         Serial.write(fileConf.read());
        //     }
        //     fileConf.close();
        // }
            
            BridgeConfig& cfg = config->get();
            if (cfg.wifi_ssid.length() > 0) {
                WiFi.reconnect();
            } else {
                // Нет SSID - переходим в AP режим
                startAccessPoint();
            }
            
            // if (connectRetries > 5) { Если SSID или пароль введен неправильно и так записан в конфиг, то через кнопку Reset можно ввести в режим АР
            //     LOG_ERROR("WIFI", "Превышено число попыток, переход в AP режим");
            //     startAccessPoint();
            // }
        }
    } else {
        connectRetries = 0;
    }
}

void WiFiManager::handleWiFiScan(AsyncWebServerRequest *request) {
    LOG_INFO("WIFI", "Сканирование сетей...");
    
    int n = WiFi.scanComplete();
    if (n == -2) {
        // Сканирование не запущено - запускаем
        WiFi.scanNetworks(true);
        request->send(200, "application/json", "{\"scanning\":true}");
        return;
    } else if (n == -1) {
        // Сканирование в процессе
        request->send(200, "application/json", "{\"scanning\":true}");
        return;
    }
    
    // Сканирование завершено
    JsonDocument doc;
    JsonArray networks = doc["networks"].to<JsonArray>();
    
    for (int i = 0; i < n; i++) {
        JsonObject net = networks.add<JsonObject>();
        net["ssid"] = WiFi.SSID(i);
        net["rssi"] = WiFi.RSSI(i);
        net["encryption"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    }
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
    
    WiFi.scanDelete();
}

void WiFiManager::handleWiFiConnect(AsyncWebServerRequest *request) {
    if (!request->hasParam("body", true)) {
        request->send(400, "application/json", "{\"error\":\"No data\"}");
        return;
    }
    
    String body = request->getParam("body", true)->value();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, body);
    
    if (error || !doc["ssid"].is<const char*>()) {
        request->send(400, "application/json", "{\"error\":\"Invalid data\"}");
        return;
    }
    
    String ssid = doc["ssid"].as<String>();
    String password = doc["password"].as<String>();
    bool save = doc["save"] | true;
    
    LOG_INFO("WIFI", "Подключение к %s", ssid.c_str());
    
    WiFi.begin(ssid.c_str(), password.c_str());
    
    unsigned long start = millis();
    bool connected = false;
    
    while (millis() - start < connectionTimeout) {
        delay(500);
        if (WiFi.status() == WL_CONNECTED) {
            connected = true;
            break;
        }
    }
    
    if (connected) {
        LOG_INFO("WIFI", "Успешно подключено! IP: %s", WiFi.localIP().toString().c_str());
        
        if (save) {
            BridgeConfig& cfg = config->get();
            cfg.wifi_ssid = ssid;
            cfg.wifi_password = password;
            config->save();
            LOG_INFO("WIFI", "SSID сохранен в конфигурации");
        }
        
        request->send(200, "application/json", "{\"success\":true,\"ip\":\"" + WiFi.localIP().toString() + "\"}");
        
        // Если были в AP режиме, отключаем его
        if (apMode) {
            stopAPMode();
        }
    } else {
        LOG_ERROR("WIFI", "Ошибка подключения к %s", ssid.c_str());
        request->send(400, "application/json", "{\"success\":false,\"error\":\"Connection failed\"}");
    }
}

void WiFiManager::handleWiFiStatus(AsyncWebServerRequest *request) {
    JsonDocument doc;
    doc["connected"] = (WiFi.status() == WL_CONNECTED);
    doc["ap_mode"] = apMode;
    doc["ssid"] = WiFi.SSID();
    doc["ip"] = WiFi.localIP().toString();
    doc["rssi"] = WiFi.RSSI();
    
    if (apMode) {
        doc["ap_clients"] = WiFi.softAPgetStationNum();
        doc["ap_ip"] = WiFi.softAPIP().toString();
    }
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
}

String WiFiManager::getLocalIP() const {
    if (apMode) {
        return WiFi.softAPIP().toString();
    } else {
        return WiFi.localIP().toString();
    }
}

bool WiFiManager::connectToWiFi(const String& ssid, const String& pass, bool save) {
    LOG_INFO("WIFI", "Подключение к %s", ssid.c_str());
    
    WiFi.begin(ssid.c_str(), pass.c_str());
    
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < connectionTimeout) {
        delay(500);
    }
    
    if (WiFi.status() == WL_CONNECTED) {
        LOG_INFO("WIFI", "Подключено! IP: %s", WiFi.localIP().toString().c_str());
        
        if (save) {
            BridgeConfig& cfg = config->get();
            cfg.wifi_ssid = ssid;
            cfg.wifi_password = pass;
            config->save();
        }
        
        if (apMode) {
            stopAPMode();
        }
        
        return true;
    } else {
        LOG_ERROR("WIFI", "Ошибка подключения");
        return false;
    }
}

void WiFiManager::stopAPMode() {
    if (apMode) {
        LOG_INFO("WIFI", "Остановка AP режима");
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        apMode = false;
        captivePortalActive = false;
    }
}

void WiFiManager::startAPMode(const String& ssid, const String& pass) {
    if (ssid.length() > 0) {
        apSSID = ssid;
    }
    if (pass.length() > 0) {
        apPassword = pass;
    }
    startAccessPoint();
}

void WiFiManager::resetToAPMode() {
    LOG_WARN("WIFI", "Сброс WiFi конфигурации по кнопке");
    
    // Очищаем WiFi credentials в конфиге
    // BridgeConfig cfg = config->getConfig(); //// TODO: Make visibility of BridgeConfig cfg = config->getConfig();
    // cfg.wifi_ssid = "";
    // cfg.wifi_password = "";
    // config->setConfig(cfg);
    // config->save();
    
    // Отключаемся от текущей сети
    WiFi.disconnect(true);
    delay(1000);
    
    // Запускаем AP режим
    startAccessPoint();
    apMode = true;
}

void WiFiManager::factoryReset() {
    LOG_WARN("WIFI", "ПОЛНЫЙ СБРОС К ЗАВОДСКИМ НАСТРОЙКАМ");
    
    // Удаляем все файлы конфигурации
    SPIFFS.remove("/config.json");
    SPIFFS.remove("/rules.cfg");
    // TODO: Add also:
    // SPIFFS.remove("/filters.cfg");
    // SPIFFS.remove("/topics.json");
    
    // Сбрасываем WiFi
    WiFi.disconnect(true);
    
    // Перезагружаемся
    delay(1000);
    ESP.restart();
}