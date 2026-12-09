#include "storage/sd_log.h"
#include <SD_MMC.h>
#include <FS.h>
#include <cstring>

static const char* kLogDir = "/logs";
static File log_file;
static bool sd_mounted = false;
static uint32_t log_rows_since_flush = 0;

bool sdLogBegin() {
    SD_MMC.setPins(5, 4, 6, 7, 2, 3);
    sd_mounted = SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_DEFAULT, 4);
    if (sd_mounted && !SD_MMC.exists(kLogDir)) {
        SD_MMC.mkdir(kLogDir);
    }
    return sd_mounted;
}

bool sdLogIsPresent() {
    return sd_mounted;
}

static void makeLogPath(char* out, size_t len) {
    snprintf(out, len, "%s/session_%lu.csv", kLogDir, static_cast<unsigned long>(millis()));
}

bool sdLogStartSession() {
    if (!sd_mounted) {
        return false;
    }
    char path[64];
    makeLogPath(path, sizeof(path));
    log_file = SD_MMC.open(path, FILE_WRITE);
    if (!log_file) {
        return false;
    }
    log_file.println("ms,pid,nome,valor,unidade,leitura");
    return true;
}

static void printCsvField(File& file, const char* field) {
    if (!field) {
        return;
    }
    bool quote = strchr(field, ',') != nullptr || strchr(field, '"') != nullptr;
    if (!quote) {
        file.print(field);
        return;
    }
    file.print('"');
    for (const char* p = field; *p; ++p) {
        if (*p == '"') {
            file.print("\"\"");
        } else {
            file.write(static_cast<uint8_t>(*p));
        }
    }
    file.print('"');
}

void sdLogRow(uint32_t ms, uint8_t pid, const char* name, float value, const char* unit,
              const char* reading) {
    if (!log_file) {
        return;
    }
    log_file.printf("%lu,0x%02X,", static_cast<unsigned long>(ms), pid);
    printCsvField(log_file, name ? name : "");
    log_file.printf(",%.3f,", value);
    printCsvField(log_file, unit ? unit : "");
    log_file.print(',');
    printCsvField(log_file, reading ? reading : "");
    log_file.println();
    log_rows_since_flush++;
    if (log_rows_since_flush >= 10) {
        log_file.flush();
        log_rows_since_flush = 0;
    }
}

void sdLogEndSession() {
    if (log_file) {
        log_file.flush();
        log_file.close();
    }
    log_rows_since_flush = 0;
}