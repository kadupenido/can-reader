#include <Arduino.h>
#include "bsp/display.h"
#include "ui/app_ui.h"
#include "ble/obd_ble.h"
#include "storage/nvs_prefs.h"
#include "storage/sd_log.h"
#include "storage/app_log.h"
#include "app_state.h"

static uint32_t s_lv_last_tick = 0;

static void obdTask(void* param) {
    (void)param;
    obdBleTaskSetup();
    for (;;) {
        obdBleTaskLoop();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("OBD2 CAN-Reader iniciando...");

    nvsPrefsBegin();
    appLogInit();

    if (!displayInit()) {
        APP_LOG_E("main", "Falha ao inicializar display");
        for (;;) {
            delay(1000);
        }
    }

    g_app.setSdLogging(nvsLoadSdLogging());

    appUiInit();
    displayRefreshNow();

    xTaskCreatePinnedToCore(obdTask, "obd", 32768, nullptr, 2, nullptr, 0);

    const bool sd_ok = sdLogBegin();
    g_app.setSdPresent(sd_ok);
    if (sd_ok) {
        APP_LOG_I("main", "Cartao SD montado");
    } else {
        APP_LOG_W("main", "Cartao SD ausente ou falha ao montar");
    }
    appLogSetSdEnabled(nvsLoadErrLogging());
    appLogBootReport();

    g_app.setLinkState(LinkState::Disconnected, "Toque em Buscar adaptadores");
    s_lv_last_tick = millis();
}

void loop() {
    const uint32_t now = millis();
    lv_tick_inc(now - s_lv_last_tick);
    s_lv_last_tick = now;

    const uint32_t wait_ms = lv_timer_handler();
    appUiTick();
    delay(wait_ms > 0 && wait_ms < 50 ? wait_ms : 5);
}