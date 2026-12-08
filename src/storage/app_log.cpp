#include "storage/app_log.h"
#include "storage/sd_log.h"
#include "storage/nvs_prefs.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <FS.h>
#include <esp_system.h>
#include <esp32-hal.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <cstring>
#include <cstdio>
#include <cstdint>

static const char* kDiagDir = "/logs";
static const char* kDiagFile = "/logs/diag.log";
static const char* kDiagBackup = "/logs/diag.log.1";
static constexpr uint32_t kDiagMaxBytes = 256 * 1024;
static constexpr uint32_t kWarnFlushIntervalMs = 5000;

static constexpr uint32_t kPanicMagic = 0xC0DE600Du;

struct PanicRtcStamp {
    uint32_t magic;
    uint32_t uptime_ms;
    char msg[128];
    char bt[192];
};

static RTC_NOINIT_ATTR PanicRtcStamp s_panic_rtc;

static SemaphoreHandle_t log_mutex;
static bool sd_enabled = false;
static File diag_file;
static uint32_t sd_lines_since_flush = 0;
static uint32_t last_warn_flush_ms = 0;

static const char* levelName(AppLogLevel level) {
    switch (level) {
    case AppLogLevel::Debug:
        return "DEBUG";
    case AppLogLevel::Info:
        return "INFO";
    case AppLogLevel::Warn:
        return "WARN";
    case AppLogLevel::Error:
        return "ERROR";
    }
    return "?";
}

static AppLogLevel serialMinLevel() {
#ifdef OBD_DEBUG
    return AppLogLevel::Debug;
#else
    return AppLogLevel::Info;
#endif
}

static const char* resetReasonText() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
        return "POWERON";
    case ESP_RST_EXT:
        return "EXT";
    case ESP_RST_SW:
        return "SW";
    case ESP_RST_PANIC:
        return "PANIC";
    case ESP_RST_INT_WDT:
        return "INT_WDT";
    case ESP_RST_TASK_WDT:
        return "TASK_WDT";
    case ESP_RST_WDT:
        return "WDT";
    case ESP_RST_DEEPSLEEP:
        return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
        return "BROWNOUT";
    case ESP_RST_SDIO:
        return "SDIO";
    case ESP_RST_USB:
        return "USB";
    case ESP_RST_JTAG:
        return "JTAG";
    case ESP_RST_EFUSE:
        return "EFUSE";
    case ESP_RST_PWR_GLITCH:
        return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP:
        return "CPU_LOCKUP";
    default:
        return "UNKNOWN";
    }
}

static void sanitizeField(char* s, size_t cap) {
    if (!s || cap == 0) {
        return;
    }
    for (size_t i = 0; i < cap && s[i]; i++) {
        if (s[i] == '\r' || s[i] == '\n' || s[i] == ',') {
            s[i] = ' ';
        }
    }
}

static void buildBacktraceString(const arduino_panic_info_t* info, char* out, size_t out_len) {
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!info) {
        return;
    }
    size_t pos = 0;
    const unsigned int n = info->backtrace_len > 16 ? 16 : info->backtrace_len;
    for (unsigned int i = 0; i < n && pos + 12 < out_len; i++) {
        const int w = snprintf(out + pos, out_len - pos, i == 0 ? "0x%08x" : " 0x%08x",
                               static_cast<unsigned>(info->backtrace[i]));
        if (w < 0) {
            break;
        }
        pos += static_cast<size_t>(w);
    }
}

static void panicHandler(arduino_panic_info_t* info, void*) {
    s_panic_rtc.magic = kPanicMagic;
    s_panic_rtc.uptime_ms = millis();
    s_panic_rtc.msg[0] = '\0';
    s_panic_rtc.bt[0] = '\0';
    const char* task_name = "unknown";
    if (TaskHandle_t th = xTaskGetCurrentTaskHandle()) {
        const char* n = pcTaskGetName(th);
        if (n) {
            task_name = n;
        }
    }
    if (info) {
        const char* reason = info->reason ? info->reason : "panic";
        const bool likely_stack_chk =
            reason && (strstr(reason, "IllegalInstruction") != nullptr ||
                       strstr(reason, "Stack canary") != nullptr);
        if (likely_stack_chk) {
            snprintf(s_panic_rtc.msg, sizeof(s_panic_rtc.msg),
                     "%s (provavel __stack_chk_fail) task=%s core=%d pc=0x%08x", reason, task_name,
                     info->core, static_cast<unsigned>(reinterpret_cast<uintptr_t>(info->pc)));
        } else if (info->reason) {
            snprintf(s_panic_rtc.msg, sizeof(s_panic_rtc.msg), "%s task=%s core=%d pc=0x%08x",
                     info->reason, task_name, info->core,
                     static_cast<unsigned>(reinterpret_cast<uintptr_t>(info->pc)));
        } else {
            snprintf(s_panic_rtc.msg, sizeof(s_panic_rtc.msg), "panic task=%s core=%d pc=0x%08x",
                     task_name, info->core,
                     static_cast<unsigned>(reinterpret_cast<uintptr_t>(info->pc)));
        }
    }
    buildBacktraceString(info, s_panic_rtc.bt, sizeof(s_panic_rtc.bt));
}

static void rotateDiagIfNeeded() {
    if (!sdLogIsPresent()) {
        return;
    }
    if (!SD_MMC.exists(kDiagFile)) {
        return;
    }
    File f = SD_MMC.open(kDiagFile, FILE_READ);
    if (!f) {
        return;
    }
    const size_t sz = f.size();
    f.close();
    if (sz <= kDiagMaxBytes) {
        return;
    }
    if (SD_MMC.exists(kDiagBackup)) {
        SD_MMC.remove(kDiagBackup);
    }
    SD_MMC.rename(kDiagFile, kDiagBackup);
}

static bool ensureDiagDir() {
    if (!sdLogIsPresent()) {
        return false;
    }
    if (!SD_MMC.exists(kDiagDir)) {
        SD_MMC.mkdir(kDiagDir);
    }
    return true;
}

static void closeDiagFile() {
    if (diag_file) {
        diag_file.flush();
        diag_file.close();
    }
}

static bool openDiagFileAppend() {
    if (!sd_enabled || !ensureDiagDir()) {
        return false;
    }
    if (diag_file) {
        return true;
    }
    rotateDiagIfNeeded();
    diag_file = SD_MMC.open(kDiagFile, FILE_APPEND);
    return static_cast<bool>(diag_file);
}

static void sdWriteLine(const char* line) {
    if (!openDiagFileAppend()) {
        return;
    }
    diag_file.println(line);
    sd_lines_since_flush++;
}

static void maybeFlushSd(AppLogLevel level) {
    const uint32_t now = millis();
    const bool flush_now = level == AppLogLevel::Error ||
                           sd_lines_since_flush >= 10 ||
                           (now - last_warn_flush_ms >= kWarnFlushIntervalMs &&
                            level >= AppLogLevel::Warn);
    if (flush_now && diag_file) {
        diag_file.flush();
        sd_lines_since_flush = 0;
        last_warn_flush_ms = now;
    }
}

static void writeFormatted(AppLogLevel level, const char* tag, const char* fmt, va_list args) {
    char msg[192];
    vsnprintf(msg, sizeof(msg), fmt, args);
    sanitizeField(msg, sizeof(msg));

    const char* tg = tag ? tag : "app";
    if (level >= serialMinLevel()) {
        Serial.printf("[%s] %s: %s\n", levelName(level), tg, msg);
    }

    if (!sd_enabled || level < AppLogLevel::Warn) {
        return;
    }

    char line[320];
    snprintf(line, sizeof(line), "%lu,%s,%s,%s", static_cast<unsigned long>(millis()),
             levelName(level), tg, msg);
    sanitizeField(line, sizeof(line));

    if (log_mutex && xSemaphoreTake(log_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        sdWriteLine(line);
        maybeFlushSd(level);
        xSemaphoreGive(log_mutex);
    }
}

void appLogInit() {
    if (!log_mutex) {
        log_mutex = xSemaphoreCreateMutex();
    }
    set_arduino_panic_handler(panicHandler, nullptr);
}

void appLogSetSdEnabled(bool enabled) {
    if (log_mutex && xSemaphoreTake(log_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        if (sd_enabled && !enabled) {
            closeDiagFile();
        }
        sd_enabled = enabled;
        xSemaphoreGive(log_mutex);
    } else {
        sd_enabled = enabled;
    }
}

bool appLogSdEnabled() {
    return sd_enabled;
}

void appLogWriteV(AppLogLevel level, const char* tag, const char* fmt, va_list args) {
    writeFormatted(level, tag, fmt, args);
}

void appLogWrite(AppLogLevel level, const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    appLogWriteV(level, tag, fmt, args);
    va_end(args);
}

static void drainRtcPanicToNvs() {
    if (s_panic_rtc.magic != kPanicMagic) {
        return;
    }
    nvsSavePanicRecord(s_panic_rtc.msg, s_panic_rtc.bt, s_panic_rtc.uptime_ms);
    memset(&s_panic_rtc, 0, sizeof(s_panic_rtc));
}

static void logPanicLine(const char* msg, const char* bt, uint32_t uptime_ms) {
    char line[384];
    snprintf(line, sizeof(line), "%lu,PANIC,panic,\"%s\" bt=%s uptime=%lu",
             static_cast<unsigned long>(millis()), msg ? msg : "", bt ? bt : "",
             static_cast<unsigned long>(uptime_ms));
    sanitizeField(line, sizeof(line));
    sdWriteLine(line);
    Serial.printf("[PANIC] %s bt=%s\n", msg ? msg : "", bt ? bt : "");
}

void appLogBootReport() {
    drainRtcPanicToNvs();

    const uint32_t boot_n = nvsIncrementBootCount();
    const char* rr = resetReasonText();

    APP_LOG_I("boot", "build %s %s reason=%s boot#%lu heap=%u psram=%u", __DATE__, __TIME__, rr,
              static_cast<unsigned long>(boot_n), static_cast<unsigned>(ESP.getFreeHeap()),
              static_cast<unsigned>(ESP.getFreePsram()));

    if (!sd_enabled || !sdLogIsPresent()) {
        return;
    }

    if (log_mutex && xSemaphoreTake(log_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        char msg[128];
        char bt[96];
        uint32_t uptime_ms = 0;
        if (nvsLoadPanicRecord(msg, sizeof(msg), bt, sizeof(bt), &uptime_ms)) {
            logPanicLine(msg, bt, uptime_ms);
            nvsClearPanicRecord();
        } else if (strcmp(rr, "PANIC") == 0 || strcmp(rr, "TASK_WDT") == 0 ||
                   strcmp(rr, "INT_WDT") == 0 || strcmp(rr, "WDT") == 0 ||
                   strcmp(rr, "BROWNOUT") == 0 || strcmp(rr, "CPU_LOCKUP") == 0) {
            snprintf(msg, sizeof(msg), "reset_reason=%s (sem stamp RTC)", rr);
            logPanicLine(msg, "", 0);
        }

        char boot_line[256];
        snprintf(boot_line, sizeof(boot_line),
                 "%lu,INFO,boot,\"build %s %s reason=%s boot#%lu heap=%u psram=%u\"",
                 static_cast<unsigned long>(millis()), __DATE__, __TIME__, rr,
                 static_cast<unsigned long>(boot_n), static_cast<unsigned>(ESP.getFreeHeap()),
                 static_cast<unsigned>(ESP.getFreePsram()));
        sanitizeField(boot_line, sizeof(boot_line));
        sdWriteLine(boot_line);
        if (diag_file) {
            diag_file.flush();
        }
        xSemaphoreGive(log_mutex);
    }
}