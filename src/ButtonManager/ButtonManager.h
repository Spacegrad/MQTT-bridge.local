// modules/ButtonManager/ButtonManager.h
#pragma once
#include <Arduino.h>
#include <functional>
#include "hw_config.h"

enum ButtonEvent {
    BUTTON_EVENT_NONE,
    BUTTON_EVENT_CLICK,        // Короткое нажатие (<1 сек)
    BUTTON_EVENT_DOUBLE_CLICK, // Двойное нажатие
    BUTTON_EVENT_TRIPLE_CLICK, // Тройное нажатие
    BUTTON_EVENT_LONG_PRESS,   // Длинное нажатие (5 сек)
    BUTTON_EVENT_EXTRA_LONG    // Супер-длинное (10 сек)
};

class ButtonManager {
private:
    uint8_t pin;
    uint8_t pressedState;
    
    // Состояние кнопки
    bool lastState;
    unsigned long pressStartTime;
    unsigned long lastClickTime;
    int clickCount;
    bool longPressReported;
    bool extraLongReported;
    
    // Callbacks
    std::function<void(ButtonEvent)> eventCallback;
    
public:
    ButtonManager(uint8_t buttonPin = BUTTON_PIN, 
                  uint8_t pressed = BUTTON_PRESSED);
    
    void begin(std::function<void(ButtonEvent)> callback = nullptr);
    void handle();
    
    // Проверка текущего состояния
    bool isPressed() const;
    unsigned long getPressDuration() const;
    void indicateReset();
    
private:
    void resetClickDetection();
};