## Current project status:
# 1\. Logger - works with Telnet support
# 2\. MessageQueue - message queue
# 3\. TelnetCommand - remote console
# 4\. ConfigManager - configuration in JSON
# 5\. WebServer - web interface is available
# 6\. WebServer is available by name via mDNS
# 7\. SPIFFS - files are loaded
# 8\. WiFi - connects to a network using json details
# 9\. Reset button added

## mDNS added

## ConfigManager and WebServer module added

## TelnetCommand module added:========================================
ESP32 Telnet Console
========================================
Type 'help' for available commands
> help
help

Available commands:
------------------
help               - Show this help
status             - System status
clear              - Clear screen

MQTT:
mqtt pub <topic> <payload> - Publish message
mqtt sub <topic>           - Subscribe to topic
mqtt status                 - MQTT status

System:
system reboot       - Reboot ESP32
system info         - System information

## Added a queue module. The advantages of this module are:
# 1\. Reliability - messages are not lost during temporary network problems

# 2\. Priority - you can add urgent messages to the beginning of the queue

# 3\. Anti-outdated - old messages are automatically deleted

# 4\. Statistics - tracking the performance of the work

# 5\. Flexible settings - the number of attempts, delays, queue size
# ---

# 1\. Created a universal logging system for ESP32 with support for multiple pins (UART, Telnet, MQTT, SD card) and logging levels.
# ---

# 1\. Created a Modem library with proper encapsulation

# 2\. Added support for StreamDebugger for debugging AT commands

# 3\. Fixed issues with types (TinyGSMDateTimeFormat)

# 4\. Fixed an issue with initialization order (setDebugPort method)

# 5\. All access to the modem is now through a class object
# ---

