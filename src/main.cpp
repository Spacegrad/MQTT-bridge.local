#define THREE_MINUTES 180000UL

//const char simPIN[] = ""; // TODO: Переместить PIN-код SIM-карты в ConfigManager!

// Установка последовательного порта для консоли отладки
#define SerialMon Serial
// Установка последовательного порта для AT-команд
#define SerialAT Serial1

// Local net name for mDNS: name.local
#define LOCALNAME "mqtt-bridge"

// Определение последовательного порта для вывода отладочных сообщений
#define TINY_GSM_DEBUG SerialMon

// Раскомментируйте для отладки AT-команд
//#define DUMP_AT_COMMANDS

// Константы для работы со временем
#define TIME_UPDATE_INTERVAL 60000UL  // Обновление времени каждую минуту

#include <Arduino.h>
#include "defs.h"
#include "ConfigManager.h"
#include "Logger.h"
#include "MessageQueue.h"
#include "TelnetCommand.h"
#include "Modem.h"
#include "WebServer/WebServer.h"
#include "WiFiManager.h" 
#include "ButtonManager/ButtonManager.h"
#include <SPIFFS.h>
#include <PicoMQTT.h>
#include <Wire.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <PubSubClient.h>
//#include <soc/rtc_cntl_reg.h> //For BOD Debug

enum class GprsState {
    Disabled,      // GPRS отключено
    Initializing,  // Инициализация
    Connecting,    // Подключение к сети
    Connected,     // Подключено
    Reconnecting,  // Переподключение после потери
    Failed         // Критическая ошибка
};

// Экспоненциальные задержки (в миллисекундах)
const uint32_t reconnectDelays[] = {
    10000,   // 10 секунд после 1-й попытки
    30000,   // 30 секунд после 2-й
    60000,   // 1 минута после 3-й
    120000,  // 2 минуты после 4-й
    300000   // 5 минут после 5-й и последующих
};

// Буфер для очереди сообщений
struct Message {
    char topic[100];
    char payload[300];
    unsigned long timestamp;
};

// I2C и структура для BME280
TwoWire I2CBME = TwoWire(1);
Adafruit_BME280 bme;

struct SensorData {
    float temperature;
    float humidity;
    float pressure;
    
    char tempStr[8];
    char humStr[8];
    char presStr[8];
};

// Структура для топиков
struct SensorTopics {
    String temperature;
    String humidity;
    String pressure;
};

long lastSensorPublish = 0;

// ConfigManager configManager;
// Глобальные объекты
ButtonManager button;
ConfigManager configManager;
WiFiManager wifiManager(&configManager);
Modem modem;
PubSubClient* mqttClient = nullptr;
MessageQueue msgQueue(50);
TelnetCommandProcessor telnet(23);
WebConfigServer webServer(&configManager, &wifiManager); // RulesEngine будет добавлен позже

// Другие глобальные переменные
GprsState gprsState = GprsState::Disabled;
bool bridgeConnected = false;
uint32_t lastReconnectAttempt = 0;
uint8_t reconnectAttempts = 0;
char currentTime[25];

// Конструктор локального MQTT сервера
class MQTT: public PicoMQTT::Server {
    protected:
        PicoMQTT::ConnectReturnCode auth(const char * client_id, const char * username, const char * password) override {
            // Получаем экземпляр ConfigManager
            ConfigManager* cfg = ConfigManager::getInstance();
            
            if (cfg == nullptr) {
                LOG_ERROR("MQTT", "ConfigManager не инициализирован");
                return PicoMQTT::CRC_BAD_USERNAME_OR_PASSWORD;
            }
            
            // Получаем конфигурацию
            BridgeConfig& config = cfg->get();
            
            // Проверяем учетные данные из конфига
            if (String(username) == config.mqtt_local_user && 
                String(password) == config.mqtt_local_pass) {
                LOG_DEBUG("MQTT", "Auth ACCEPTED для пользователя: %s", username);
                return PicoMQTT::CRC_ACCEPTED;
            }
            LOG_ERROR("MQTT", "Bad username or password для пользователя: %s", username);

            return PicoMQTT::CRC_BAD_USERNAME_OR_PASSWORD;
        }

        // Переопределяем метод для логирования подключения
        void on_connected(const char * client_id) override {
            unsigned long uptime = millis() / 1000; // TODO: It seems not need to add timestamp because the one is into Logger output
            unsigned long hours = uptime / 3600;    // -//-
            unsigned long minutes = (uptime % 3600) / 60; // -//-
            unsigned long seconds = uptime % 60;          // -//-
            
            LOG_DEBUG("MQTT", "Client connected: %s", client_id);
            LOG_DEBUG("MQTT", "Uptime: %lu:%02lu:%02lu\n", hours, minutes, seconds);
        }

        void on_disconnected(const char * client_id) override {
            LOG_DEBUG("MQTT", "Client disconnected: %s\n", client_id);
        }
        
    public:
        // Конструктор с портом по умолчанию
        MQTT(uint16_t port = 1883) : PicoMQTT::Server(port) {
            // Устанавливаем таймауты при инициализации
            socket_timeout_millis = 10 * 1000;          // 10 секунд вместо стандартных 5
            keep_alive_tolerance_millis = 15 * 1000;    // 15 секунд
        }

        void publishToLocal(const char* topic, const char* payload) {
            publish(topic, payload);
        }
} mqtt; /* Если вам нужен другой порт, передаём его так: } mqtt(1884); */

// Прототипы функций
uint32_t getReconnectDelay();
bool checkGSMSignal();
bool checkGPRSConnection();
void recoverGPRSConnection();
bool initGPRS();
bool connectToExternalBroker();
bool shouldForwardTopic(const char* topic);
void onLocalMessage(const char* topic, const char* payload);
void onExternalMessage(char* topic, byte* payload, unsigned int length);
void indicateBlink();
void publishSensorData(bool forcePublish = false);
String buildMqttTopic(const String& prefix, const String& topic);
SensorTopics loadSensorTopics();



// Функция для получения задержки переподключения
uint32_t getReconnectDelay() {
    if (reconnectAttempts >= sizeof(reconnectDelays) / sizeof(reconnectDelays[0])) {
        return reconnectDelays[sizeof(reconnectDelays) / sizeof(reconnectDelays[0]) - 1];
    }
    return reconnectDelays[reconnectAttempts];
}

// Проверка состояния сети GSM
bool checkGSMSignal() {
    int signalQuality = modem.getSignalQuality();
    LOG_INFO("GSM", "Качество сигнала: %d (%.1f dBm)\n", 
                     signalQuality, modem.getSignalDbm());
    
    if (signalQuality == 99) {
        LOG_WARN("GSM", "Сигнал отсутствует");
        return false;
    } else if (signalQuality < 10) {
        LOG_WARN("GSM", "Слабый сигнал");
    }
    return true;
}

// Проверка состояния GPRS соединения
bool checkGPRSConnection() {
    if (!modem.isGprsConnected()) {
        LOG_WARN("GPRS","Соединение потеряно");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "GPRS is lost");
        return false;
    }
    
    String ip = modem.getLocalIP();
    if (ip.length() == 0 || ip == "0.0.0.0") {
        LOG_WARN("GPRS", "Нет IP адреса");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "Modem error - no IP");
        return false;
    }
    
    return true;
}

// Восстановление GPRS соединения (теперь использует класс Modem)
bool reconnectGPRS() {
    LOG_INFO("GPRS", "Попытка восстановления соединения...");
    
    bridgeConnected = false;
    gprsState = GprsState::Reconnecting;
    
    if (mqttClient->connected()) {
        mqttClient->disconnect();
    }
    
    if (modem.isGprsConnected()) {
        LOG_INFO("GPRS", "Отключение от сети...");
        modem.gprsDisconnect();
        delay(2000);
    }
    
    if (!checkGSMSignal()) {
        LOG_WARN("GPRS", "Плохой сигнал GSM, ждем...");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "No GSM signal");
        return false;
    }
    
    LOG_INFO("GPRS", "Подключение к APN ");
    BridgeConfig& cfg = configManager.get();

    SerialMon.print(cfg.gsm_apn.c_str());
    SerialMon.print("...");

    if (!modem.gprsConnect(cfg.gsm_apn.c_str(), cfg.gsm_user.c_str(), cfg.gsm_pass.c_str())) {
        LOG_ERROR("GPRS", "ОШИБКА");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "APN auth. error");
        reconnectAttempts++;
        return false;
    }
    
    SerialMon.println(" OK");
    
    if (modem.isGprsConnected()) {
        LOG_INFO("GPRS", "GPRS восстановлено");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "GPRS is ON");
        gprsState = GprsState::Connected;
        reconnectAttempts = 0;
        
        //mqttClient->setServer(broker, remoteBrokerPort);
        mqttClient->setServer(cfg.mqtt_remote_host.c_str(), 
                      cfg.mqtt_remote_port);
        mqttClient->setCallback(onExternalMessage);
        
        return true;
    }
    
    reconnectAttempts++;
    return false;
}

// Многоуровневое восстановление соединения (теперь использует Modem)
void recoverGPRSConnection() {
    static uint32_t lastRecoveryAttempt = 0;
    uint32_t now = millis();
    
    if (now - lastRecoveryAttempt < getReconnectDelay()) {
        return;
    }
    lastRecoveryAttempt = now;
    
    LOG_INFO("GPRS", "[RECOVERY] Попытка восстановления #%d\n", reconnectAttempts + 1);
    
    // Уровень 1: Простая проверка и переподключение GPRS
    if (reconnectAttempts < 3) {
        if (reconnectGPRS()) {
            return;
        }
    }
    // Уровень 2: Программный сброс через AT-команды
    else if (reconnectAttempts < 6) {
        LOG_INFO("GPRS", "[RECOVERY] Переход на уровень 2: программный сброс модема");
        if (modem.softReset() && reconnectGPRS()) {
            return;
        }
    }
    // Уровень 3: Полный сброс через AT-команды
    else if (reconnectAttempts < 9) {
        LOG_INFO("GPRS", "[RECOVERY] Переход на уровень 3: полный сброс через AT");
        if (modem.hardReset() && reconnectGPRS()) {
            return;
        }
    }
    // Уровень 4: Перезагрузка ESP32
    else {
        LOG_INFO("GPRS", "[RECOVERY] Переход на уровень 4: перезагрузка ESP32");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "ESP32 restarting");
        delay(1000);
        ESP.restart();
    }
}

// Функция проверки, нужно ли отправлять топик
bool shouldForwardTopic(const char* topic) {
    String topicStr = String(topic);

    if (topicStr.startsWith("iai_esp/current_time") ||
        topicStr.startsWith("iai/esp/time") ||
        topicStr.startsWith("iai/esp/time_error")) {
        return false;
    }    

    // if (topicStr.endsWith("/SENSOR") || 
    //     topicStr.endsWith("/POWER") || 
    //     topicStr.endsWith("/RESULT")) {
    //     return true;
    // }
    
    // if (topicStr.startsWith("iai/esp/temperature") || 
    //     topicStr.startsWith("iai/esp/humidity") || 
    //     topicStr.startsWith("iai/esp/pressure")) {
    //     return true;
    // }
    
    //return false;
    return true; // Всё, что не запрещено, то разрешаем
}

// Callback для локальных сообщений
void onLocalMessage(const char* topic, const char* payload) {
    String timeTopic = configManager.getLocalTopic("time");
    String remotePrefix = configManager.getRemotePrefix();

    // TODO: Получаем топики времени из конфига
    // String timeGetTopic = configManager.getLocalTopic("time_get");    // нужно добавить в конфиг
    // String timeUpdateTopic = configManager.getLocalTopic("time_update"); // нужно добавить в конфиг

    LOG_DEBUG("MQTT", "Локальное сообщение: %s = %s", topic, payload);
    
    // Обработка команд времени
    if (strcmp(topic, timeTopic.c_str()) == 0 || 
        strcmp(topic, "iai/esp/time/get") == 0 || // TODO: заменить префикс переменной
        strcmp(topic, "iai/esp/time/update") == 0) { // -//-
        handleTimeCommand(topic, payload);
        return;
    }
    // TODO: Обработка команд времени (используем конфигурацию)
    // if (strcmp(topic, timeTopic.c_str()) == 0 || 
    //     strcmp(topic, timeGetTopic.c_str()) == 0 ||
    //     strcmp(topic, timeUpdateTopic.c_str()) == 0) {
    //     handleTimeCommand(topic, payload);
    //     return;
    // }

// Фильтрация топиков для внешнего брокера
    if (!shouldForwardTopic(topic)) {
        LOG_DEBUG("BRIDGE", "Топик не пересылается: %s", topic);
        return;
    }
    
    // Формируем внешний топик с использованием buildMqttTopic
    String externalTopic = buildMqttTopic(remotePrefix, topic);
    
    // Проверяем длину топика
    if (externalTopic.length() >= 128) { // Максимальная длина MQTT топика
        LOG_ERROR("BRIDGE", "Топик слишком длинный: %s (длина: %d)", 
                  externalTopic.c_str(), externalTopic.length());
        return;
    }
        
    // Пытаемся отправить сразу, если есть активное соединение
    bool sentImmediately = false;
        if (bridgeConnected && gprsState == GprsState::Connected && 
            mqttClient && mqttClient->connected()) {
            
        if (mqttClient->publish(externalTopic.c_str(), payload)) {
            digitalWrite(LED_PIN, LED_ON); // Мигаем светодиодом статуса
            LOG_DEBUG("BRIDGE", "Отправлено сразу: %s", externalTopic.c_str());
            sentImmediately = true;
            // TODO: добавить счетчик успешных отправок (или неуспешных?)
            // stats.successfulPublishes++;
            delay(7);
            digitalWrite(LED_PIN, LED_OFF); // Мигаем светодиодом статуса
        } else {
            LOG_DEBUG("BRIDGE", "Не удалось отправить сразу: %s", externalTopic.c_str());
            }
        }
        
        // Если не удалось отправить сразу, добавляем в очередь
    if (!sentImmediately) {
        if (msgQueue.add(externalTopic.c_str(), payload)) {
            LOG_DEBUG("QUEUE", "Добавлено в очередь: %s [размер: %d/%d]", 
                     externalTopic.c_str(), msgQueue.getSize(), msgQueue.getMaxSize());
        } else {
            LOG_ERROR("QUEUE", "Очередь переполнена! Потеряно: %s", externalTopic.c_str());
            // Можно добавить счетчик потерянных сообщений
            // stats.lostMessages++;
        }
    }
}

// Callback для внешнего брокера
void onExternalMessage(char* topic, byte* payload, unsigned int length) {
    char message[256];
    if (length < sizeof(message)) {
        strncpy(message, (char*)payload, length);
        message[length] = '\0';
        LOG_INFO("EXTERNAL", "%s: %s\n", topic, message);
        
        String topicStr = String(topic);
        String messageStr = String(message);
        
        if (topicStr.startsWith(configManager.getRemotePrefix())) {
            String localTopic = topicStr.substring(configManager.getRemotePrefix().length()); // отбрасываем префикс remote_prefix
            
            if (localTopic.startsWith("house/cmnd/") || localTopic.startsWith("home/cmnd/")) {
                if (localTopic.endsWith("/POWER1") || 
                    localTopic.endsWith("/POWER2") ||
                    localTopic.endsWith("/POWER")) {
                    
                    if (messageStr == "ON" || messageStr == "OFF" || 
                        messageStr == "TOGGLE" || messageStr == "1" || messageStr == "0") {
                        
                        mqtt.publishToLocal(localTopic.c_str(), message);
                        LOG_INFO("COMM", "Отправлено в локальную сеть: %s = %s\n", 
                                         localTopic.c_str(), message);
                    }
                }
            }
        }
    }
}

// Обновленная инициализация GPRS с использованием класса Modem
bool initGPRS() {
    // if (!modem.isInitialized()) {//// TODO: is it neccessary?
    //     LOG_ERROR("GPRS", "Модем не инициализирован!");
    //     return false;
    // }////
    BridgeConfig& cfg = configManager.get();
    const String simPIN = configManager.get().sim_pin;

    LOG_INFO("GPRS", "Инициализация GPRS...");
    
    // Инициализируем модем
    if (!modem.begin(SerialAT, MODEM_RX, MODEM_TX, 115200)) {
        LOG_ERROR("GPRS", "Ошибка инициализации модема!");
        return false;
    }
    
    // Проверяем, отвечает ли модем
    LOG_INFO("GPRS", "Проверка связи с модемом...");
    
    if (!modem.ensureResponds(15000)) {
        LOG_ERROR("GPRS", "Модем не отвечает!");
        String statusTopic = configManager.getLocalTopic("status");
        mqtt.publishToLocal(statusTopic.c_str(), "Modem not responding");
        return false;
    }
    
    // Инициализация модема (AT команды для настройки)
    LOG_INFO("GPRS", "Инициализация модема...");
    if (!modem.initModem()) {
        LOG_ERROR("GPRS", "Ошибка инициализации модема!");
        return false;
    }
    
    // Получаем информацию о модеме
    String modemInfo = modem.getModemInfo();
    LOG_INFO("GPRS", "Модем: %s", modemInfo.c_str());
    
    // Разблокировка SIM
    if (simPIN.length() > 0) {
        int simStatus = modem.getSimStatus();
        LOG_INFO("GPRS", "Статус SIM: %d", simStatus);
        
        if (simStatus != 3) {  // 3 = SIM готова
        LOG_INFO("GPRS", "Разблокировка SIM карты...");
            if (!modem.simUnlock(simPIN.c_str())) {
                LOG_ERROR("GPRS", "Не удалось разблокировать SIM");
                // Продолжаем, может SIM не заблокирована
            }
        }
    }
    
    // Ждем регистрации в сети
    LOG_INFO("GPRS", "Ожидание регистрации в сети (до 60 сек)...");
    if (!modem.waitForNetwork(60000)) {
        LOG_ERROR("GPRS", "Ошибка регистрации в сети!");
        return false;
    }
    
    // Получаем качество сигнала для информации
    int csq = modem.getSignalQuality();
    float dbm = modem.getSignalDbm();
    LOG_INFO("GPRS", "Качество сигнала: CSQ=%d, %.0f dBm", csq, dbm);
    
    // Подключение к GPRS
    LOG_INFO("GPRS", "Подключение к APN: %s", cfg.gsm_apn.c_str());
    SerialMon.print("...");
    
    if (!modem.gprsConnect(cfg.gsm_apn.c_str(), 
                           cfg.gsm_user.c_str(), 
                           cfg.gsm_pass.c_str())) {
        LOG_ERROR("GPRS", "ОШИБКА подключения к GPRS");
        // TODO: Добавить обработку ошибки
        return false;
    }
    
    LOG_INFO("GPRS", "OK");
    
    // Проверка подключения
    if (modem.isGprsConnected()) {
        LOG_INFO("GPRS", "GPRS подключено успешно");
        gprsState = GprsState::Connected;
        
        // Получаем и выводим IP адрес
        String ip = modem.getLocalIP();
        LOG_INFO("GPRS", "IP адрес: %s", ip.c_str());
        
        // Настройка MQTT клиента
        mqttClient->setServer(cfg.mqtt_remote_host.c_str(), 
                              cfg.mqtt_remote_port);
        mqttClient->setCallback(onExternalMessage);
        mqttClient->setBufferSize(512);
        mqttClient->setKeepAlive(30);
        
        LOG_INFO("GPRS", "MQTT клиент настроен для удаленного брокера %s:%d",
                 cfg.mqtt_remote_host.c_str(), cfg.mqtt_remote_port);
        
        return true;
    } else {
        LOG_ERROR("GPRS", "GPRS подключено, но проверка не прошла");
        return false;
    }
}

// Подключение к внешнему брокеру
bool connectToExternalBroker() {
    if (gprsState != GprsState::Connected) return false;
    if (mqttClient == nullptr) { //// TODO: is it neccessary?
        LOG_ERROR("EXT_BROK", "MQTT клиент не инициализирован");
        return false;
    } ////

    BridgeConfig& cfg = configManager.get();
    String remotePrefix = configManager.getRemotePrefix();

    if (gprsState != GprsState::Connected) return false;
    
    LOG_INFO("EXT_BROK", "Подключение к MQTT брокеру...");
    
    String clientId = "ESP32Bridge-" + String(random(0xffff), HEX);
    
    if (mqttClient->connect(clientId.c_str(), 
                            cfg.mqtt_remote_user.c_str(), 
                            cfg.mqtt_remote_pass.c_str())) {
        LOG_INFO("EXT_BROK", "OK");

        if (updateGSMTime()) {
            publishCurrentTime();
        }
        
    mqttClient->subscribe(buildMqttTopic(remotePrefix, "house/cmnd/#").c_str());
    mqttClient->subscribe(buildMqttTopic(remotePrefix, "home/cmnd/#").c_str());
    bridgeConnected = true;

    mqttClient->publish(buildMqttTopic(remotePrefix, "bridge/status").c_str(), "connected");

        
        return true;
    } else {
        LOG_ERROR("EXT_BROK", "ОШИБКА: %d", mqttClient->state());
        bridgeConnected = false;
        return false;
    }
    return false; 
}

// Инициализация BME280
bool initBME280() {
    LOG_INFO("SENS", "Инициализация BME280...");
    
    I2CBME.begin(I2C_SDA_2, I2C_SCL_2, 400000);
    
    if (!bme.begin(0x76, &I2CBME)) {
        LOG_ERROR("SENS", "Не найден BME280!");
        return false;
    }
    
    bme.setSampling(Adafruit_BME280::MODE_NORMAL,
                   Adafruit_BME280::SAMPLING_X2,
                   Adafruit_BME280::SAMPLING_X16,
                   Adafruit_BME280::SAMPLING_X1,
                   Adafruit_BME280::FILTER_X16,
                   Adafruit_BME280::STANDBY_MS_1000);
    
    LOG_INFO("SENS", "BME280 инициализирован");
    return true;
}

// Функция для получения времени от оператора
bool updateGSMTime() {
    if (gprsState != GprsState::Connected) return false;
    
    String gsmTime = modem.getGSMDateTime(TinyGSMDateTimeFormat::DATE_FULL);
    
    if (gsmTime.length() > 10) {
        strncpy(currentTime, gsmTime.c_str(), sizeof(currentTime) - 1);
        currentTime[sizeof(currentTime) - 1] = '\0';
        
        LOG_INFO("TIME", "Получено время от GSM: %s", currentTime);
        return true;
    } else {
        LOG_WARN("TIME", "Не удалось получить время от GSM");
        return false;
    }
}

// Функция для публикации времени
void publishCurrentTime() {
    String timeTopic = configManager.getLocalTopic("time");
    String remotePrefix = configManager.getRemotePrefix();

    if (strlen(currentTime) > 0) {
        mqtt.publishToLocal(timeTopic.c_str(), currentTime);
        LOG_INFO("TIME", "Отправлено локально: %s\n", currentTime);
        
        if (shouldForwardTopic(timeTopic.c_str()) && bridgeConnected && 
            gprsState == GprsState::Connected) {
            char externalTimeTopic[64];
            snprintf(externalTimeTopic, sizeof(externalTimeTopic), "%s%s", 
                    remotePrefix.c_str(), timeTopic.c_str());
            
            if (mqttClient->publish(externalTimeTopic, currentTime)) {
                LOG_INFO("TIME", "Отправлено во внешний брокер: %s\n", externalTimeTopic);
            }
        }
    }
}

// Callback для запроса времени по требованию
void handleTimeCommand(const char* topic, const char* payload) {
    LOG_INFO("TIME", "Запрос времени из топика: %s\n", topic);
    
    if (strcmp(payload, "GET") == 0 || strcmp(payload, "get") == 0 || 
        strcmp(payload, "UPDATE") == 0 || strlen(payload) == 0) {
        
        if (updateGSMTime()) {
            publishCurrentTime();
        } else {
            mqtt.publishToLocal("iai/esp/time_error", "Failed to get GSM time");
        }
    }
}

// Обработчики команд Telnet
void handleHelp(WiFiClient* client, const std::vector<String>& args) {
    client->print("\r\nAvailable commands:\r\n");
    client->print("------------------\r\n");
    client->print("help               - Show this help\r\n");
    client->print("status             - System status\r\n");
    client->print("clear              - Clear screen\r\n");
    client->print("\r\nMQTT:\r\n");
    client->print("mqtt pub <topic> <payload> - Publish message\r\n");
    client->print("mqtt sub <topic>           - Subscribe to topic\r\n");
    client->print("mqtt status                 - MQTT status\r\n");
    client->print("\r\nSystem:\r\n");
    client->print("system reboot       - Reboot ESP32\r\n");
    client->print("system info         - System information\r\n");
}

void handleStatus(WiFiClient* client, const std::vector<String>& args) {
    client->print("\r\nSystem Status:\r\n");
    client->printf("Uptime: %lu seconds\r\n", millis() / 1000);
    client->printf("Free heap: %d bytes\r\n", ESP.getFreeHeap());
    client->printf("WiFi: %s\r\n", WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected");
    if (WiFi.status() == WL_CONNECTED) {
        client->printf("IP: %s\r\n", WiFi.localIP().toString().c_str());
        client->printf("RSSI: %d dBm\r\n", WiFi.RSSI());
    }
    
    const char* gprsStateStr = "Unknown";
    switch (gprsState) {
        case GprsState::Disabled: gprsStateStr = "Disabled"; break;
        case GprsState::Initializing: gprsStateStr = "Initializing"; break;
        case GprsState::Connecting: gprsStateStr = "Connecting"; break;
        case GprsState::Connected: gprsStateStr = "Connected"; break;
        case GprsState::Reconnecting: gprsStateStr = "Reconnecting"; break;
        case GprsState::Failed: gprsStateStr = "Failed"; break;
    }
    
    client->printf("GPRS: %s\r\n", gprsStateStr);
    client->printf("MQTT: %s\r\n", mqttClient->connected() ? "Connected" : "Disconnected");
    client->printf("Queue size: %d/%d\r\n", msgQueue.getSize(), msgQueue.getMaxSize());
    client->print("> ");
}

void handleClear(WiFiClient* client, const std::vector<String>& args) {
    client->print("\033[2J\033[H");  // ANSI escape codes for clear screen
}

void handleMqttPub(WiFiClient* client, const std::vector<String>& args) {
    if (args.size() < 2) {
        client->println("Usage: mqtt pub <topic> <payload>");
        return;
    }
    
    String topic = args[0];
    String payload = args[1];
    
    if (mqttClient && mqttClient->connected()) {
        if (mqttClient->publish(topic.c_str(), payload.c_str())) {
            client->println("Message published");
        } else {
            client->println("Failed to publish");
        }
    } else {
        client->println("MQTT not connected");
    }
}

void handleMqttSub(WiFiClient* client, const std::vector<String>& args) {
    if (args.size() < 1) {
        client->println("Usage: mqtt sub <topic>");
        return;
    }
    
    String topic = args[0];
    
    if (mqttClient && mqttClient->connected()) {
        if (mqttClient->subscribe(topic.c_str())) {
            client->printf("Subscribed to %s\n", topic.c_str());
        } else {
            client->println("Failed to subscribe");
        }
    } else {
        client->println("MQTT not connected");
    }
}

void handleMqttStatus(WiFiClient* client, const std::vector<String>& args) {
    BridgeConfig& cfg = configManager.get();

    if (!mqttClient) {
        client->print("MQTT client not initialized\r\n> ");
        return;
    }
    
    client->print("\r\nMQTT Status:\r\n");
    client->printf("State: %s\r\n", mqttClient->connected() ? "Connected" : "Disconnected");
    if (!mqttClient->connected()) {
        client->printf("Last error: %d\r\n", mqttClient->state());
    }
    client->printf("Server: %s:%d\r\n", cfg.mqtt_remote_host.c_str(), cfg.mqtt_remote_port);
    client->printf("Client ID: ESP32Bridge\r\n");
    client->print("> ");
}

void handleSystemReboot(WiFiClient* client, const std::vector<String>& args) {
    client->println("Rebooting in 1 second...");
    delay(1000);
    ESP.restart();
}

void handleSystemInfo(WiFiClient* client, const std::vector<String>& args) {
    client->print("\r\nSystem Information:\r\n");
    client->printf("ESP32 Chip: %s\r\n", ESP.getChipModel());
    client->printf("Chip revision: %d\r\n", ESP.getChipRevision());
    client->printf("Flash size: %d MB\r\n", ESP.getFlashChipSize() / (1024 * 1024));
    client->printf("Free heap: %d bytes\r\n", ESP.getFreeHeap());
    client->printf("Max free block: %d bytes\r\n", ESP.getMaxAllocHeap());
    client->printf("Free sketch space: %d bytes\r\n", ESP.getFreeSketchSpace());
    client->printf("Sketch size: %d bytes\r\n", ESP.getSketchSize());
    client->printf("SDK version: %s\r\n", ESP.getSdkVersion());
    client->print("> ");
} 

// Обработчики команд для лога
void handleLogOn(WiFiClient* client, const std::vector<String>& args) {
    telnet.enableLogging(client, true);
}

void handleLogOff(WiFiClient* client, const std::vector<String>& args) {
    telnet.enableLogging(client, false);
}

void handleLogStatus(WiFiClient* client, const std::vector<String>& args) {
    auto info = telnet.getClientInfo(client);
    
    client->printf("Log output is %s\r\n", 
                   info.loggingEnabled ? "enabled" : "disabled");
    client->printf("Your IP: %s\r\n", info.remoteIP.toString().c_str());
    
    auto allClients = telnet.getAllClientsInfo();
    client->printf("Total clients connected: %d\r\n", allClients.size());
    
    for (size_t i = 0; i < allClients.size(); i++) {
        client->printf("  Client %d: %s, log: %s\r\n", 
                       i + 1,
                       allClients[i].remoteIP.toString().c_str(),
                       allClients[i].loggingEnabled ? "on" : "off");
    }
}

void indicateBlink() {
    // Мигаем 3 раза для подтверждения
    for(int i = 0; i < 3; i++) {
        digitalWrite(LED_PIN, LED_ON);
        delay(300);
        digitalWrite(LED_PIN, LED_OFF);
        delay(300);
    }
}
  
// void publishSensorData(bool forcePublish = false) {
//     // 1. Читаем данные с датчиков
//     float temperature = bme.readTemperature();
//     float humidity = bme.readHumidity();
//     float pressure = bme.readPressure() / 100.0F;
    
//     // 2. Конвертируем в строки
//     char tempStr[8], humStr[8], presStr[8];
//     dtostrf(temperature, 1, 2, tempStr);
//     dtostrf(humidity, 1, 2, humStr);
//     dtostrf(pressure, 1, 2, presStr);
    
//     // 3. Логируем данные
//     LOG_INFO("SENSOR", "Данные: T=%sC, H=%s%%, P=%s hPa", tempStr, humStr, presStr);
    
//     // 4. Публикуем в локальный MQTT брокер
//     mqtt.publishToLocal(tempTopic.c_str(), tempStr);
//     mqtt.publishToLocal(humTopic.c_str(), humStr);
//     mqtt.publishToLocal(presTopic.c_str(), presStr);
    
//     // 5. Отправляем во внешний брокер, если есть соединение
//     if (bridgeConnected && gprsState == GprsState::Connected) {
//         char extTempTopic[64], extHumTopic[64], extPresTopic[64];
        
//         snprintf(extTempTopic, sizeof(extTempTopic), "%s%s", remotePrefix.c_str(), tempTopic.c_str());
//         snprintf(extHumTopic, sizeof(extHumTopic), "%s%s", remotePrefix.c_str(), humTopic.c_str());
//         snprintf(extPresTopic, sizeof(extPresTopic), "%s%s", remotePrefix.c_str(), presTopic.c_str());
        
//         // Если MQTT клиент подключен, отправляем напрямую
//         if (mqttClient && mqttClient->connected()) {
//             bool tempSent = mqttClient->publish(extTempTopic, tempStr);
//             bool humSent = mqttClient->publish(extHumTopic, humStr);
//             bool presSent = mqttClient->publish(extPresTopic, presStr);
            
//             if (tempSent && humSent && presSent) {
//                 LOG_INFO("SENSOR", "Данные отправлены во внешний брокер");
//             } else {
//                 // Если какие-то не отправились, добавляем их в очередь с приоритетом
//                 if (!tempSent) msgQueue.addPriority(extTempTopic, tempStr);
//                 if (!humSent) msgQueue.addPriority(extHumTopic, humStr);
//                 if (!presSent) msgQueue.addPriority(extPresTopic, presStr);
//                 LOG_DEBUG("SENSOR", "Данные добавлены в очередь с приоритетом");
//             }
//         } else {
//             // MQTT не подключен - добавляем в обычную очередь
//             msgQueue.add(extTempTopic, tempStr);
//             msgQueue.add(extHumTopic, humStr);
//             msgQueue.add(extPresTopic, presStr);
//             LOG_DEBUG("SENSOR", "Данные добавлены в очередь (MQTT не подключен)");
//         }
//     }
// } 
void publishSensorData(const SensorTopics& topics, bool forcePublish = false) {
    // 1. Читаем данные с датчиков
    float temperature = bme.readTemperature();
    float humidity = bme.readHumidity();
    float pressure = bme.readPressure() / 100.0F;
    
    // 2. Конвертируем в строки
    char tempStr[8], humStr[8], presStr[8];
    dtostrf(temperature, 1, 2, tempStr);
    dtostrf(humidity, 1, 2, humStr);
    dtostrf(pressure, 1, 2, presStr);
    
    // 3. Логируем данные
    LOG_INFO("SENSOR", "Данные: T=%sC, H=%s%%, P=%s hPa", tempStr, humStr, presStr);
    
    // 4. Публикуем в локальный MQTT брокер (используем переданные топики)
    mqtt.publishToLocal(topics.temperature.c_str(), tempStr);
    mqtt.publishToLocal(topics.humidity.c_str(), humStr);
    mqtt.publishToLocal(topics.pressure.c_str(), presStr);
    
    // 5. Отправляем во внешний брокер, если есть соединение (с префиксом)
    if (bridgeConnected && gprsState == GprsState::Connected) {
        String remotePrefix = configManager.getRemotePrefix();
        
        // Формируем полные топики для внешнего брокера с использованием buildMqttTopic
        String extTempTopic = buildMqttTopic(remotePrefix, topics.temperature);
        String extHumTopic = buildMqttTopic(remotePrefix, topics.humidity);
        String extPresTopic = buildMqttTopic(remotePrefix, topics.pressure);
        
        // Если MQTT клиент подключен, отправляем напрямую
        if (mqttClient && mqttClient->connected()) {
            bool tempSent = mqttClient->publish(extTempTopic.c_str(), tempStr);
            bool humSent = mqttClient->publish(extHumTopic.c_str(), humStr);
            bool presSent = mqttClient->publish(extPresTopic.c_str(), presStr);
            
            if (tempSent && humSent && presSent) {
                LOG_INFO("SENSOR", "Данные отправлены во внешний брокер: %s", remotePrefix.c_str());
            } else {
                // Если какие-то не отправились, добавляем их в очередь с приоритетом
                if (!tempSent) msgQueue.addPriority(extTempTopic.c_str(), tempStr);
                if (!humSent) msgQueue.addPriority(extHumTopic.c_str(), humStr);
                if (!presSent) msgQueue.addPriority(extPresTopic.c_str(), presStr);
                LOG_DEBUG("SENSOR", "Данные добавлены в очередь с приоритетом");
            }
        } else {
            // MQTT не подключен - добавляем в обычную очередь
            msgQueue.add(extTempTopic.c_str(), tempStr);
            msgQueue.add(extHumTopic.c_str(), humStr);
            msgQueue.add(extPresTopic.c_str(), presStr);
            LOG_DEBUG("SENSOR", "Данные добавлены в очередь (MQTT не подключен)");
        }
    } else if (bridgeConnected) {
        LOG_DEBUG("SENSOR", "Нет GPRS соединения, внешняя отправка отложена");
    }
}

/**
 * @brief Формирует полный MQTT топик с указанным префиксом
 * @param prefix Префикс (например, "remote" или "local")
 * @param topic Базовый топик (например, "house/cmnd/#")
 * @return String Полный топик с префиксом
 */
String buildMqttTopic(const String& prefix, const String& topic) {
    // Удаляем лишние слеши
    String cleanPrefix = prefix;
    while (cleanPrefix.length() > 0 && cleanPrefix.charAt(cleanPrefix.length() - 1) == '/') {
        cleanPrefix = cleanPrefix.substring(0, cleanPrefix.length() - 1);
    }
    
    String cleanTopic = topic;
    while (cleanTopic.length() > 0 && cleanTopic.charAt(0) == '/') {
        cleanTopic = cleanTopic.substring(1);
    }
    
    if (cleanPrefix.isEmpty()) {
        return cleanTopic;
    } else {
        return cleanPrefix + "/" + cleanTopic;
    }
}

// Вспомогательная функция для загрузки топиков из конфига
SensorTopics loadSensorTopics() {
    SensorTopics topics;
    topics.temperature = configManager.getLocalTopic("temperature");
    topics.humidity = configManager.getLocalTopic("humidity");
    topics.pressure = configManager.getLocalTopic("pressure");
    return topics;
}

void setup() {

    //CLEAR_PERI_REG_MASK(RTC_CNTL_BROWN_OUT_REG, RTC_CNTL_BROWN_OUT_ENA); //TODO: Remove after Debug of BOD

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LED_ON);

    SerialMon.begin(115200);
    delay(1000);

    #ifdef BUILD_TIME
    Serial.print("Build time: ");
    Serial.println(BUILD_TIME);
    #endif
    
    #ifdef BUILD_VERSION
    Serial.print("Version: ");
    Serial.println(BUILD_VERSION);
    #endif
    
    // === ЛОГГЕР ===
    Logger::begin(LogLevel::DEBUG);
    Logger::addOutput(OutputType::TELNET, nullptr, LogLevel::DEBUG, true, true);
    LOG_INFO("SET", "Логгер инициализирован");
    // === КОНФИГ ===
    if (!configManager.begin()) {
        LOG_ERROR("SET", "Не удалось загрузить конфигурацию");
        return;
    }

    // Логируем с указанием модуля
    LOG_INFO("SET", "Система запущена, свободная память: %d", ESP.getFreeHeap());
    LOG_INFO("SET", "=== ESP32 MQTT Bridge с внешним SIM800L ===");
    LOG_INFO("SET", "Примечание: SIM800L должен быть включен и питаться отдельно");
    
    BridgeConfig& cfg = configManager.get();
    LOG_INFO("MAIN", "Device: %s", cfg.device_name.c_str());

    // === WiFi ===
    wifiManager.begin();  // WiFi.begin() будет вызван внутри
    webServer.begin();
    LOG_INFO("WEB", "Веб-сервер запущен на порту 80");
    indicateBlink();////
    if (wifiManager.isConnected()) {
        if (!MDNS.begin(LOCALNAME)) {
            LOG_ERROR("WIFI", "Ошибка запуска mDNS");
        } else {
            LOG_INFO("WIFI", "mDNS запущен: %s.local", LOCALNAME);
        }
        LOG_INFO("WEB", "Откройте браузер: http://%s", WiFi.localIP().toString().c_str());
    } else {
        LOG_INFO("WEB", "Режим AP, откройте браузер: http://192.168.4.1");
    }
    // === ЛОКАЛЬНЫЙ MQTT ===
    if (WiFi.status() == WL_CONNECTED) {
        LOG_INFO("SET", "Запуск локального MQTT сервера...");
        mqtt.subscribe("#", onLocalMessage);
        mqtt.begin();
        LOG_INFO("SET", "Локальный MQTT сервер запущен");
    }

    // === TELNET ===
    telnet.begin();
    telnet.registerCommand("help", "Show this help", handleHelp);
    telnet.registerCommand("status", "System status", handleStatus);
    telnet.registerCommand("clear", "Clear screen", handleClear);
    telnet.registerCommand("mqtt pub", "Publish MQTT message", handleMqttPub);
    telnet.registerCommand("mqtt sub", "Subscribe to MQTT topic", handleMqttSub);
    telnet.registerCommand("mqtt status", "MQTT status", handleMqttStatus);
    telnet.registerCommand("system reboot", "Reboot ESP32", handleSystemReboot);
    telnet.registerCommand("system info", "System information", handleSystemInfo);
    telnet.registerCommand("log on", "Enable log output", handleLogOn); // TODO: не забыть добавить их в руководство пользователя!
    telnet.registerCommand("log off", "Disable log output", handleLogOff); // -//-
    telnet.registerCommand("log status", "Show log status", handleLogStatus);
    LOG_INFO("TELNET", "Командный процессор запущен на порту 23");

    // === Инициализация кнопки ===
    button.begin([](ButtonEvent event) {
        switch(event) {
            case BUTTON_EVENT_CLICK:
                // Короткое нажатие: публикуем статус
                LOG_INFO("BTN", "Кнопка: публикация статуса");
                mqtt.publishToLocal("bridge/button", "click");
                mqttClient->publish("bridge/status/button", "click"); // Также дублируем во внешний брокер
                break;
                
            case BUTTON_EVENT_DOUBLE_CLICK:
                // Двойное нажатие: принудительное обновление датчиков
                LOG_INFO("BTN", "Кнопка: принудительное обновление датчиков");
                publishSensorData(loadSensorTopics(), true);
                break;
                
            case BUTTON_EVENT_TRIPLE_CLICK:
                // Тройное нажатие: перезагрузка GSM
                LOG_INFO("BTN", "Кнопка: перезагрузка GSM");
                button.indicateReset();
                if (modem.hardReset()){
                    LOG_INFO("BTN", "Перезагружаем GSM");
                }
                break;
                
            case BUTTON_EVENT_LONG_PRESS:
                // Длинное нажатие (5с): сброс WiFi
                LOG_INFO("BTN", "Кнопка: СБРОС WiFi");
                //mqttClient->publish("bridge_IAI/button", "BUTTON_EVENT_LONG_PRESS"); //TODO: Remove after Debug
                button.indicateReset();
                wifiManager.resetToAPMode();
                
                // Перезапускаем веб-сервер в AP режиме
                // if (webServer) delete webServer;
                // webServer = new WebConfigServer(&configManager, &wifiManager);
                webServer.begin();
                break;
                
            case BUTTON_EVENT_EXTRA_LONG:
                // Супер-длинное (10с): полный сброс
                LOG_INFO("BTN", "Кнопка: ПОЛНЫЙ СБРОС");
                mqttClient->publish("bridge_IAI/button", "BUTTON_EVENT_EXTRA_LONG"); //TODO: Remove this line after Debug ?
                button.indicateReset();
                wifiManager.factoryReset();
                break;
                
            default:
                break;
        }
    });
    // === МОДЕМ (ПОСЛЕ WiFi!) ===
    LOG_INFO("GSM", "Инициализация модема SIM800L...");
    if (!modem.begin(SerialAT, MODEM_RX, MODEM_TX, 115200)) {
        LOG_ERROR("GSM", "Ошибка инициализации модема!");
    } else {
        LOG_INFO("GSM", "Модем инициализирован успешно");
        modem.setDebugPort(&SerialMon);

        // === PubSubClient ===
        mqttClient = new PubSubClient(modem.getClient());
        mqttClient->setServer(cfg.mqtt_remote_host.c_str(), cfg.mqtt_remote_port);
        mqttClient->setCallback(onExternalMessage);
        mqttClient->setBufferSize(512);
        mqttClient->setKeepAlive(30);
        LOG_INFO("MQTT", "Внешний MQTT клиент инициализирован");
    }

    // === БМЕ280 ===
    if (!initBME280()) {
        LOG_ERROR("SENS", "Работа без датчика BME280");
    }

    // === GPRS ===
    LOG_INFO("SET", "Задержка перед инициализацией GPRS...");
    delay(10000);
    
    if (initGPRS()) {
        LOG_INFO("SET", "GPRS инициализировано успешно");
        gprsState = GprsState::Connected;
    } else {
        LOG_WARN("SET", "GPRS не доступно, работаем только локально");
        gprsState = GprsState::Failed;
    }
  
    // === Очередь сообщений ===
    msgQueue.setMaxRetries(5);          // Максимум 5 попыток
    msgQueue.setRetryDelay(2000);       // Задержка 2 секунды между попытками
    LOG_INFO("QUEUE", "Очередь инициализирована, размер: %d", msgQueue.getMaxSize());
    
    LOG_WARN("SET", "=== Система готова ===");
    digitalWrite(LED_PIN, LED_OFF);
}
void loop() {
    String remotePrefix = configManager.getRemotePrefix();

    button.handle(); // Обработка кнопки Reset
    wifiManager.handle();
    telnet.process();

    static unsigned long lastTimeUpdate = 0;
    static unsigned long lastNetworkCheck = 0;
    static unsigned long lastGprsCheck = 0;
    static unsigned long lastWifiCheck = 0;
    static unsigned long lastHeartbeat = 0;
    static unsigned long lastQueueCleanup = 0;
    static unsigned long lastQueueStats = 0;
    
    unsigned long now = millis();

    // 0. Обслуживание локального MQTT
    mqtt.loop();

    // 1. Периодическое обновление времени
    if (gprsState == GprsState::Connected && now - lastTimeUpdate > TIME_UPDATE_INTERVAL) {
        lastTimeUpdate = now;
        
        if (updateGSMTime()) {
            publishCurrentTime();
        }
    }
    
    // 2. Проверка состояния GPRS каждые 30 секунд
    if (gprsState == GprsState::Connected && now - lastGprsCheck > 30000) {
        lastGprsCheck = now;
        
        if (!checkGPRSConnection()) {
            LOG_WARN("MONITOR", "Потеряно GPRS соединение");
            gprsState = GprsState::Reconnecting;
            bridgeConnected = false;
        }
    }
    
    // 3. Проверка состояния сети GSM каждые 2 минуты
    if (now - lastNetworkCheck > 120000) {
        lastNetworkCheck = now;
        checkGSMSignal();
    }
    
    // 4. Логика восстановления соединения
    if (gprsState == GprsState::Reconnecting || gprsState == GprsState::Failed) {
        recoverGPRSConnection();
    }

    // 5. Обслуживание внешнего MQTT если GPRS активно
    if (gprsState == GprsState::Connected) {
        if (!mqttClient->connected()) {
            bridgeConnected = false;
            
            if (now - lastReconnectAttempt > getReconnectDelay()) {
                lastReconnectAttempt = now;
                LOG_INFO("MONITOR", "Переподключение к внешнему MQTT...");
                
                if (connectToExternalBroker()) {
                    reconnectAttempts = 0;
                } else {
                    reconnectAttempts++;
                    LOG_INFO("MONITOR", "Попыток переподключения MQTT: %d", reconnectAttempts);
                }
            }
        } else {
            bridgeConnected = true;
            mqttClient->loop();
            
            // Отправляем сообщения из очереди (до 5 за цикл, чтобы не блокировать)
            if (!msgQueue.isEmpty()) {
                size_t sent = msgQueue.process(mqttClient);
                if (sent > 0) {
                    LOG_DEBUG("QUEUE", "Отправлено %d сообщений, осталось: %d", 
                             sent, msgQueue.getSize());
                }
            }
            
            // Heartbeat каждые 60 секунд
            if (now - lastHeartbeat > 60000) {
                lastHeartbeat = now;
                
                float gsmDbm = modem.getSignalDbm();
                int wifiDbm = WiFi.RSSI();
                
                char gsmStr[16], wifiStr[16];
                dtostrf(gsmDbm, 1, 2, gsmStr);
                dtostrf(wifiDbm, 1, 2, wifiStr);
                
                mqttClient->publish(buildMqttTopic(remotePrefix, "bridge/status/GSM_signal_dBm").c_str(), gsmStr);
                mqttClient->publish(buildMqttTopic(remotePrefix, "bridge/status/WiFi_signal_dBm").c_str(), wifiStr);
                LOG_INFO("STATUS", "Heartbeat отправлен");
            }
        }
    }
    
    // 6. Периодическая очистка устаревших сообщений
    if (now - lastQueueCleanup > 60000) {  // Каждую минуту
        lastQueueCleanup = now;
        size_t cleaned = msgQueue.cleanup();
        if (cleaned > 0) {
            LOG_INFO("QUEUE", "Очищено %d устаревших сообщений", cleaned);
        }
    }
    
    // 7. Периодическая статистика очереди
    if (now - lastQueueStats > 300000) {  // Каждые 5 минут
        lastQueueStats = now;
        if (msgQueue.getSize() > 0 || msgQueue.getTotalAdded() > 0) {
            LOG_INFO("QUEUE", "Статистика: добавлено=%d, отправлено=%d, удалено=%d, в очереди=%d",
                     msgQueue.getTotalAdded(),
                     msgQueue.getTotalSent(),
                     msgQueue.getTotalDropped(),
                     msgQueue.getSize());
        }
    }
    
    // 8. Публикация данных с BME280
    if (now - lastSensorPublish > THREE_MINUTES) {
        lastSensorPublish = now;
        
        publishSensorData(loadSensorTopics());
    // Небольшая задержка
    delay(10);
    }
}