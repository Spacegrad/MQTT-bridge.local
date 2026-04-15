#pragma once

#include <Arduino.h>
#include <PubSubClient.h>

// Конфигурация очереди (можно вынести в конструктор)
#ifndef MESSAGE_QUEUE_SIZE
#define MESSAGE_QUEUE_SIZE 50
#endif

#ifndef MESSAGE_TOPIC_MAX_LEN
#define MESSAGE_TOPIC_MAX_LEN 100
#endif

#ifndef MESSAGE_PAYLOAD_MAX_LEN
#define MESSAGE_PAYLOAD_MAX_LEN 300
#endif

#ifndef MESSAGE_MAX_AGE_MS
#define MESSAGE_MAX_AGE_MS 300000  // 5 минут по умолчанию
#endif

class MessageQueue {
public:
    // Структура сообщения
    struct Message {
        char topic[MESSAGE_TOPIC_MAX_LEN];
        char payload[MESSAGE_PAYLOAD_MAX_LEN];
        unsigned long timestamp;
        uint8_t retryCount;  // Счетчик попыток отправки
        
        Message() : timestamp(0), retryCount(0) {
            topic[0] = '\0';
            payload[0] = '\0';
        }
    };
    
    // Конструктор
    MessageQueue(size_t maxSize = MESSAGE_QUEUE_SIZE);
    
    // Деструктор
    ~MessageQueue();
    
    // Добавление сообщения в очередь
    bool add(const char* topic, const char* payload);
    
    // Добавление сообщения с приоритетом (в начало очереди)
    bool addPriority(const char* topic, const char* payload);
    
    // Обработка очереди (отправка через MQTT клиент)
    size_t process(PubSubClient* mqttClient);
    
    // Очистка устаревших сообщений
    size_t cleanup(unsigned long maxAge = MESSAGE_MAX_AGE_MS);
    
    // Очистка всей очереди
    void clear();
    
    // Геттеры
    size_t getSize() const { return size; }
    size_t getMaxSize() const { return maxSize; }
    bool isFull() const { return size >= maxSize; }
    bool isEmpty() const { return size == 0; }
    
    // Статистика
    size_t getTotalAdded() const { return totalAdded; }
    size_t getTotalSent() const { return totalSent; }
    size_t getTotalDropped() const { return totalDropped; }
    
    // Настройки
    void setMaxRetries(uint8_t retries) { maxRetries = retries; }
    void setRetryDelay(unsigned long delay) { retryDelayMs = delay; }
    
private:
    Message* queue;           // Динамический массив сообщений
    size_t maxSize;           // Максимальный размер очереди
    size_t head;              // Указатель на начало (для чтения)
    size_t tail;              // Указатель на конец (для записи)
    size_t size;              // Текущий размер
    
    // Статистика
    size_t totalAdded;        // Всего добавлено
    size_t totalSent;         // Всего отправлено
    size_t totalDropped;      // Всего удалено (устарело/переполнено)
    
    // Настройки повторных попыток
    uint8_t maxRetries;       // Максимальное количество попыток (0 - без повторов)
    unsigned long retryDelayMs; // Задержка перед повтором
    
    // Вспомогательные функции
    size_t nextIndex(size_t index) const { return (index + 1) % maxSize; }
    bool isMessageExpired(const Message& msg, unsigned long maxAge) const;
};
