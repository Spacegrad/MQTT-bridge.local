// modules/ButtonManager/ButtonManager.cpp
/*
Режимы работы кнопки:
Короткое нажатие (< 1 сек) → Обычно игнорируется или показать статус
Длинное нажатие (5 сек)    → Сброс конфигурации и переход в AP режим
Супер-длинное (10 сек)     → Полный сброс к заводским настройкам
*/

#include "ButtonManager.h"
#include "Logger.h"

ButtonManager::ButtonManager(uint8_t buttonPin, uint8_t pressed) 
    : pin(buttonPin), pressedState(pressed), lastState(true),
      pressStartTime(0), lastClickTime(0), clickCount(0),
      longPressReported(false), extraLongReported(false) {}

void ButtonManager::begin(std::function<void(ButtonEvent)> callback) {
    pinMode(pin, INPUT_PULLUP);
    lastState = digitalRead(pin) == pressedState;
    eventCallback = callback;
    LOG_INFO("BTN", "ButtonManager инициализирован на пине %d", pin);
}

void ButtonManager::handle() {
    bool currentState = (digitalRead(pin) == pressedState);
    unsigned long now = millis();
    
    // Обработка изменения состояния
    if (currentState != lastState) {
        lastState = currentState;
        
        if (currentState) {  // Кнопка нажата
            pressStartTime = now;
            longPressReported = false;
            extraLongReported = false;
        } else {  // Кнопка отпущена
            unsigned long pressDuration = now - pressStartTime;
            
            if (pressDuration < 1000) {  // Короткое нажатие
                clickCount++;
                lastClickTime = now;
                LOG_DEBUG("BTN", "Короткое нажатие #%d", clickCount);
            }
            else if (pressDuration >= 5000 && pressDuration < 10000) {
                LOG_INFO("BTN", "Длинное нажатие 5с: сброс WiFi");
                if (eventCallback) eventCallback(BUTTON_EVENT_LONG_PRESS);
            }
            else if (pressDuration >= 10000) {
                LOG_INFO("BTN", "Супер-длинное нажатие 10с: полный сброс");
                if (eventCallback) eventCallback(BUTTON_EVENT_EXTRA_LONG);
            }
        }
    }
    
    // Обработка длинных нажатий (пока кнопка держится)
    if (currentState) {
        unsigned long pressDuration = now - pressStartTime;
        
        if (pressDuration >= 5000 && !longPressReported) {
            // Уже обработано при отпускании, но можно добавить визуальный/звуковой сигнал
            longPressReported = true;
            LOG_DEBUG("BTN", "Держится 5с...");
        }
        if (pressDuration >= 10000 && !extraLongReported) {
            extraLongReported = true;
            LOG_DEBUG("BTN", "Держится 10с...");
        }
    }
    
    // Обработка мультикликов (после последнего клика ждем 500мс)
    if (clickCount > 0 && now - lastClickTime > 500) {
        if (clickCount == 1) {
            LOG_DEBUG("BTN", "Одиночный клик");
            if (eventCallback) eventCallback(BUTTON_EVENT_CLICK);
        } else if (clickCount == 2) {
            LOG_DEBUG("BTN", "Двойной клик");
            if (eventCallback) eventCallback(BUTTON_EVENT_DOUBLE_CLICK);
        } else if (clickCount >= 3) {
            LOG_DEBUG("BTN", "Тройной клик");
            if (eventCallback) eventCallback(BUTTON_EVENT_TRIPLE_CLICK);
        }
        clickCount = 0;
    }
}

bool ButtonManager::isPressed() const {
    return digitalRead(pin) == pressedState;
}

unsigned long ButtonManager::getPressDuration() const {
    if (isPressed()) {
        return millis() - pressStartTime;
    }
    return 0;
}

void ButtonManager::indicateReset() {
        digitalWrite(LED_PIN, LED_OFF);
        delay(100);
    // Мигаем 3 раза для подтверждения
    for(int i = 0; i < 3; i++) {
        digitalWrite(LED_PIN, LED_ON);
        delay(200);
        digitalWrite(LED_PIN, LED_OFF);
        delay(200);
    }
}