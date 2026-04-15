#include "ConfigManager.h"
#include "Logger.h"

// Определяем статический экземпляр для удобства доступа
ConfigManager* ConfigManager::instance = nullptr;

ConfigManager::ConfigManager() : loaded(false) {
    instance = this;
}

bool ConfigManager::begin() {
    LOG_INFO("CFG", "Монтирование SPIFFS...");
    
    if (!SPIFFS.begin(true)) {
        LOG_ERROR("CFG", "Ошибка монтирования SPIFFS!");
        return false;
    }
    
    LOG_INFO("CFG", "SPIFFS смонтирован успешно");
    
    // Выводим список файлов для отладки
    listFiles(); // TODO: убрать после отладки
    
    return load();
}

bool ConfigManager::load() {
    LOG_INFO("CFG", "Загрузка конфигурации из %s", configPath.c_str());
    
    if (!SPIFFS.exists(configPath)) {
        LOG_WARN("CFG", "Файл конфигурации не найден, создаем с настройками по умолчанию");
        save();
        loaded = true;
        return true;
    }
    
    File file = SPIFFS.open(configPath, "r");
    if (!file) {
        LOG_ERROR("CFG", "Не удалось открыть файл конфигурации");
        return false;
    }
    
    LOG_INFO("CFG", "Размер файла: %d байт", file.size());
    
    // Читаем весь файл в строку
    String fileContent;
    while (file.available()) {
        fileContent += (char)file.read();
    }
    file.close();
    
    LOG_INFO("CFG", "Содержимое файла (%d байт):", fileContent.length());
    LOG_INFO("CFG", "%s", fileContent.c_str());
    
    // Парсим JSON
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, fileContent);
    
    if (error) {
        LOG_ERROR("CFG", "Ошибка парсинга JSON: %s", error.c_str());
        return false;
    }
    
    LOG_INFO("CFG", "JSON распарсен успешно");
    
    // Проверяем каждое поле отдельно
    LOG_INFO("CFG", "Проверка полей JSON:");
    
    if (doc["wifi_ssid"].is<const char*>()) {
        String val = doc["wifi_ssid"].as<String>();
        LOG_INFO("CFG", "  wifi_ssid: '%s' (длина: %d)", val.c_str(), val.length());
        config.wifi_ssid = val;
    } else {
        LOG_ERROR("CFG", "  wifi_ssid отсутствует или не строка!");
    }
    
    if (doc["wifi_password"].is<const char*>()) {
        String val = doc["wifi_password"].as<String>();
        LOG_INFO("CFG", "  wifi_password: '%s' (длина: %d)", val.c_str(), val.length());
        config.wifi_password = val;
    } else {
        LOG_ERROR("CFG", "  wifi_password отсутствует или не строка!");
    }
    
    // Загружаем остальные поля через fromJson
    config.fromJson(doc.as<JsonObject>());
    
    // Финальная проверка
    LOG_INFO("CFG", "После загрузки:");
    LOG_INFO("CFG", "  config.wifi_ssid: '%s' (длина: %d)", 
             config.wifi_ssid.c_str(), config.wifi_ssid.length());
    LOG_INFO("CFG", "  config.wifi_password: '%s' (длина: %d)", 
             config.wifi_password.c_str(), config.wifi_password.length());
    
    loaded = true;
    LOG_INFO("CFG", "Конфигурация загружена успешно");
    return true;
}

bool ConfigManager::save() {
    LOG_INFO("CFG", "Сохранение конфигурации в %s", configPath.c_str());
    
    String tempPath = configPath + ".tmp";
    File file = SPIFFS.open(tempPath, "w");
    if (!file) {
        LOG_ERROR("CFG", "Не удалось создать временный файл");
        return false;
    }
    
    JsonDocument doc;
    config.toJson(doc.to<JsonObject>());
    
    if (serializeJsonPretty(doc, file) == 0) {
        LOG_ERROR("CFG", "Ошибка записи JSON");
        file.close();
        return false;
    }
    
    file.close();
    
    if (SPIFFS.exists(configPath)) {
        SPIFFS.remove(configPath);
    }
    
    if (!SPIFFS.rename(tempPath, configPath)) {
        LOG_ERROR("CFG", "Ошибка переименования временного файла");
        return false;
    }
    
    LOG_INFO("CFG", "Конфигурация сохранена успешно");
    return true;
}

BridgeConfig& ConfigManager::get() {
    return config;
}

void ConfigManager::set(const BridgeConfig& newConfig) {
    config = newConfig;
}

bool ConfigManager::hasWiFiCredentials() {
    return config.wifi_ssid.length() > 0;
}

void ConfigManager::resetToDefaults() {
    LOG_WARN("CFG", "Сброс конфигурации к настройкам по умолчанию");
    config = BridgeConfig(); // Создаем новый объект с значениями по умолчанию
    save();
}

String ConfigManager::getLocalTopic(const String& name) {
    if (name == "temperature") return config.topics.temperature;
    if (name == "humidity") return config.topics.humidity;
    if (name == "pressure") return config.topics.pressure;
    if (name == "time") return config.topics.time;
    if (name == "status") return config.topics.status;
    return "";
}

String ConfigManager::getRemoteTopic(const String& localTopic) {
    return config.topics.remote_prefix + localTopic;
}

String ConfigManager::getRemotePrefix() {
    return config.topics.remote_prefix;
}

// Экспорт конфигурации в JSON для веб-интерфейса (без паролей)
String ConfigManager::exportToJson() {
    JsonDocument doc;
    
    // Копируем только безопасные поля (без паролей)
    doc["wifi_ssid"] = config.wifi_ssid;
    doc["mqtt_local_port"] = config.mqtt_local_port;
    doc["mqtt_local_user"] = config.mqtt_local_user;
    doc["mqtt_remote_host"] = config.mqtt_remote_host;
    doc["mqtt_remote_port"] = config.mqtt_remote_port;
    doc["mqtt_remote_user"] = config.mqtt_remote_user;
    doc["gsm_apn"] = config.gsm_apn;
    doc["gsm_user"] = config.gsm_user;
    doc["device_name"] = config.device_name;
    doc["heartbeat_interval"] = config.heartbeat_interval;
    doc["sensor_interval"] = config.sensor_interval;
    doc["log_level"] = config.log_level;
    
    // Топики
    JsonObject topics = doc["topics"].to<JsonObject>();
    config.topics.toJson(topics);
    
    String output;
    serializeJson(doc, output);
    return output;
}

// Импорт конфигурации из JSON (из веб-интерфейса)
bool ConfigManager::importFromJson(const String& json) {
    LOG_DEBUG("CFG", "importFromJson получил: %s", json.c_str());////

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, json);
    
    if (error) {
        LOG_ERROR("CFG", "Ошибка парсинга JSON: %s", error.c_str());
        return false;
    }
    
    BridgeConfig newConfig = config;
    
    // WiFi SSID
    if (doc["wifi_ssid"].is<const char*>()) 
        newConfig.wifi_ssid = doc["wifi_ssid"].as<String>();

    ////
        // Проверяем, что пришло в JSON
    if (doc["wifi_password"].is<const char*>()) {
        String pass = doc["wifi_password"].as<String>();
        LOG_DEBUG("CFG", "wifi_password в JSON: '%s'", pass.c_str());
    }

    newConfig.fromJson(doc.as<JsonObject>());
    
    // Проверяем, что получилось
    LOG_DEBUG("CFG", "После fromJson: wifi_password='%s'", 
              newConfig.wifi_password.c_str());
    ////    
    
    // WiFi Password - обновляем ТОЛЬКО если поле НЕ ПУСТОЕ
    if (doc["wifi_password"].is<const char*>() && 
        doc["wifi_password"].as<String>().length() > 0) {
        newConfig.wifi_password = doc["wifi_password"].as<String>();
        LOG_DEBUG("CFG", "WiFi password обновлен");
    } else {
        LOG_DEBUG("CFG", "WiFi password оставлен без изменений");
    }
    
    // MQTT Local Password
    if (doc["mqtt_local_pass"].is<const char*>() && 
        doc["mqtt_local_pass"].as<String>().length() > 0) {
        newConfig.mqtt_local_pass = doc["mqtt_local_pass"].as<String>();
    }
    
    // MQTT Remote Password
    if (doc["mqtt_remote_pass"].is<const char*>() && 
        doc["mqtt_remote_pass"].as<String>().length() > 0) {
        newConfig.mqtt_remote_pass = doc["mqtt_remote_pass"].as<String>();
    }
    
    // GSM Password
    if (doc["gsm_pass"].is<const char*>() && 
        doc["gsm_pass"].as<String>().length() > 0) {
        newConfig.gsm_pass = doc["gsm_pass"].as<String>();
    }
    
    // SIM PIN
    if (doc["sim_pin"].is<const char*>() && 
        doc["sim_pin"].as<String>().length() > 0) {
        newConfig.sim_pin = doc["sim_pin"].as<String>();
    }
    
    // Остальные поля (без паролей) - обновляем всегда
    if (doc["mqtt_local_port"].is<int>())
        newConfig.mqtt_local_port = doc["mqtt_local_port"];
    
    if (doc["mqtt_local_user"].is<const char*>())
        newConfig.mqtt_local_user = doc["mqtt_local_user"].as<String>();
    
    if (doc["mqtt_remote_host"].is<const char*>())
        newConfig.mqtt_remote_host = doc["mqtt_remote_host"].as<String>();
    
    if (doc["mqtt_remote_port"].is<int>())
        newConfig.mqtt_remote_port = doc["mqtt_remote_port"];
    
    if (doc["mqtt_remote_user"].is<const char*>())
        newConfig.mqtt_remote_user = doc["mqtt_remote_user"].as<String>();
    
    if (doc["gsm_apn"].is<const char*>())
        newConfig.gsm_apn = doc["gsm_apn"].as<String>();
    
    if (doc["gsm_user"].is<const char*>())
        newConfig.gsm_user = doc["gsm_user"].as<String>();
    
    if (doc["device_name"].is<const char*>())
        newConfig.device_name = doc["device_name"].as<String>();
    
    if (doc["heartbeat_interval"].is<int>())
        newConfig.heartbeat_interval = doc["heartbeat_interval"];
    
    if (doc["sensor_interval"].is<int>())
        newConfig.sensor_interval = doc["sensor_interval"];
    
    if (doc["log_level"].is<const char*>())
        newConfig.log_level = doc["log_level"].as<String>();
    
    // Топики
    if (doc["topics"].is<JsonObject>()) {
        newConfig.topics.fromJson(doc["topics"]);
    }
    
    config = newConfig;
    return true;
}

void ConfigManager::listFiles() {
    LOG_DEBUG("CFG", "Файлы в SPIFFS:");
    File root = SPIFFS.open("/");
    File file = root.openNextFile();
    
    while (file) {
        LOG_DEBUG("CFG", "  %s (%d bytes)", file.name(), file.size());
        file = root.openNextFile();
    }

    // TODO: Временный код для проверки
    // File fileConf = SPIFFS.open("/config.json", "r");
    // if (fileConf) {
    //     Serial.println("Content of config.json:");
    //     while (fileConf.available()) {
    //         Serial.write(fileConf.read());
    //     }
    //     fileConf.close();
    // }

}

// Статический метод для доступа из других модулей
ConfigManager* ConfigManager::getInstance() {
    return instance;
}