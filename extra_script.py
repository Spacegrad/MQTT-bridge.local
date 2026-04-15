Import("env")

# Отключаем brownout detector
env.Append(CPPDEFINES=[
    "CONFIG_ESP_BROWNOUT_DET=0",
    "CONFIG_ESP_BROWNOUT_DET_LVL_SEL_0=1"
])
