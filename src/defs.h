#pragma once

//#include <Arduino.h> //for byte

// Прототипы функций, которые используются в нескольких файлах
bool reconnectGPRS();
void onExternalMessage(char* topic, byte* payload, unsigned int length);
void handleTimeCommand(const char* topic, const char* payload);
bool updateGSMTime();
void publishCurrentTime();

// Дополнительные прототипы для новых функций
bool initGPRS();
bool connectToExternalBroker();
void recoverGPRSConnection();