#pragma once

#define LED_PIN             2     // Встроенный LED на большинстве ESP32
#define LED_ON              HIGH
#define LED_OFF             LOW
#define BUTTON_PIN           0     // GPIO0 (встроенная кнопка)
#define BUTTON_PRESSED       LOW   // Кнопка замыкает на GND
#define LONG_PRESS_TIME      5000  // 5 секунд для сброса

//#define TINY_GSM_MODEM_SIM800  // Модем - SIM800L
#define MODEM_TX             17  // Подключаем к RX SIM800L
#define MODEM_RX             16  // Подключаем к TX SIM800L
#define I2C_SDA_2 18
#define I2C_SCL_2 19