#include "MessageQueue.h"
#include <cstring>

MessageQueue::MessageQueue(size_t maxSize) 
    : maxSize(maxSize), head(0), tail(0), size(0),
      totalAdded(0), totalSent(0), totalDropped(0),
      maxRetries(3), retryDelayMs(1000) {
    
    // Выделяем память под очередь
    queue = new Message[maxSize];
}

MessageQueue::~MessageQueue() {
    delete[] queue;
}

bool MessageQueue::add(const char* topic, const char* payload) {
    if (!topic || !payload) return false;
    if (size >= maxSize) {
        totalDropped++;
        return false;  // Очередь переполнена
    }
    
    // Проверяем длину топика и payload
    size_t topicLen = strlen(topic);
    size_t payloadLen = strlen(payload);
    
    if (topicLen >= MESSAGE_TOPIC_MAX_LEN || 
        payloadLen >= MESSAGE_PAYLOAD_MAX_LEN) {
        totalDropped++;
        return false;  // Слишком длинное сообщение
    }
    
    // Заполняем сообщение
    Message* msg = &queue[tail];
    strcpy(msg->topic, topic);
    strcpy(msg->payload, payload);
    msg->timestamp = millis();
    msg->retryCount = 0;
    
    // Обновляем указатели
    tail = nextIndex(tail);
    size++;
    totalAdded++;
    
    return true;
}

bool MessageQueue::addPriority(const char* topic, const char* payload) {
    if (!topic || !payload) return false;
    if (size >= maxSize) {
        totalDropped++;
        return false;  // Очередь переполнена
    }
    
    // Проверяем длину
    if (strlen(topic) >= MESSAGE_TOPIC_MAX_LEN || 
        strlen(payload) >= MESSAGE_PAYLOAD_MAX_LEN) {
        totalDropped++;
        return false;
    }
    
    // Для приоритетного добавления сдвигаем голову назад
    head = (head == 0) ? maxSize - 1 : head - 1;
    
    // Заполняем сообщение
    Message* msg = &queue[head];
    strcpy(msg->topic, topic);
    strcpy(msg->payload, payload);
    msg->timestamp = millis();
    msg->retryCount = 0;
    
    size++;
    totalAdded++;
    
    return true;
}

bool MessageQueue::isMessageExpired(const Message& msg, unsigned long maxAge) const {
    if (msg.timestamp == 0) return true;  // Пустое сообщение
    return (millis() - msg.timestamp) > maxAge;
}

size_t MessageQueue::cleanup(unsigned long maxAge) {
    size_t cleaned = 0;
    
    // Проверяем сообщения в начале очереди
    while (size > 0 && isMessageExpired(queue[head], maxAge)) {
        // Удаляем устаревшее сообщение
        head = nextIndex(head);
        size--;
        cleaned++;
        totalDropped++;
    }
    
    return cleaned;
}

size_t MessageQueue::process(PubSubClient* mqttClient) {
    if (!mqttClient || !mqttClient->connected() || size == 0) {
        return 0;
    }
    
    size_t sent = 0;
    unsigned long now = millis();
    
    // Пытаемся отправить сообщения из начала очереди
    while (size > 0) {
        Message& msg = queue[head];
        
        // Проверяем не устарело ли сообщение
        if (isMessageExpired(msg, MESSAGE_MAX_AGE_MS)) {
            head = nextIndex(head);
            size--;
            totalDropped++;
            continue;  // Переходим к следующему
        }
        
        // Проверяем задержку между повторами
        if (msg.retryCount > 0 && (now - msg.timestamp) < retryDelayMs) {
            break;  // Еще рано для повтора
        }
        
        // Пытаемся отправить
        if (mqttClient->publish(msg.topic, msg.payload)) {
            // Успешно отправлено
            head = nextIndex(head);
            size--;
            sent++;
            totalSent++;
        } else {
            // Не удалось отправить
            msg.retryCount++;
            
            if (maxRetries > 0 && msg.retryCount >= maxRetries) {
                // Превышено число попыток - удаляем
                head = nextIndex(head);
                size--;
                totalDropped++;
            } else {
                // Оставляем в очереди для повторной попытки
                // Перемещаем в конец очереди, чтобы не блокировать другие сообщения
                if (size > 1) {
                    // Сохраняем сообщение
                    Message temp = msg;
                    
                    // Удаляем из начала
                    head = nextIndex(head);
                    size--;
                    
                    // Добавляем в конец с обновленной временной меткой
                    Message* newMsg = &queue[tail];
                    *newMsg = temp;
                    newMsg->timestamp = now;  // Обновляем время для задержки
                    
                    tail = nextIndex(tail);
                    size++;
                }
            }
            break;  // Прерываем обработку при первой ошибке
        }
    }
    
    return sent;
}

void MessageQueue::clear() {
    head = 0;
    tail = 0;
    size = 0;
    // Статистику не сбрасываем
}