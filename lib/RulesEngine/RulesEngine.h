#pragma once
#include <vector>
#include "config.h"

// Структура одного правила
struct Rule {
    uint8_t id;
    bool enabled;
    String trigger;      // Топик-триггер
    String condition;    // Условие (<20, >30, ON, OFF)
    String action;       // Действие
    uint32_t lastTriggered;
    
    bool checkCondition(const String& value);
    bool execute(const String& triggerValue);
};

// Парсер Tasmota-like правил
class RuleParser {
public:
    static Rule parse(const String& ruleString);
    static String serialize(const Rule& rule);
};

// Движок правил
class RulesEngine {
private:
    std::vector<Rule> rules;
    bool rulesLoaded;
    
    void loadRulesFromFS();
    void saveRulesToFS();
    
public:
    RulesEngine();
    
    bool begin();
    void handleTrigger(const char* topic, const char* payload);
    
    // Управление правилами
    bool addRule(const String& ruleString);
    bool removeRule(uint8_t id);
    bool enableRule(uint8_t id);
    bool disableRule(uint8_t id);
    std::vector<Rule> getRules() const;
    
    // Статистика
    uint8_t getRuleCount() const { return rules.size(); }
    uint8_t getActiveCount() const;
};