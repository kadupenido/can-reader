#include "storage/nvs_prefs.h"
#include <Preferences.h>
#include <cstring>

static Preferences prefs;
static const char* kNs = "obd2";

bool nvsPrefsBegin() {
    return prefs.begin(kNs, false);
}

void nvsPrefsEnd() {
    prefs.end();
}

SavedAdapter nvsLoadLastAdapter() {
    SavedAdapter a{};
    a.valid = prefs.getBool("last_ok", false);
    prefs.getString("last_name", a.name, sizeof(a.name));
    prefs.getString("last_addr", a.address, sizeof(a.address));
    return a;
}

void nvsSaveLastAdapter(const char* name, const char* address) {
    prefs.putBool("last_ok", true);
    prefs.putString("last_name", name ? name : "");
    prefs.putString("last_addr", address ? address : "");
}

bool nvsLoadSdLogging() {
    return prefs.getBool("sd_log", false);
}

void nvsSaveSdLogging(bool enabled) {
    prefs.putBool("sd_log", enabled);
}

bool nvsLoadErrLogging() {
    return prefs.getBool("err_log", false);
}

void nvsSaveErrLogging(bool enabled) {
    prefs.putBool("err_log", enabled);
}

uint32_t nvsIncrementBootCount() {
    const uint32_t n = prefs.getUInt("boot_count", 0u) + 1u;
    prefs.putUInt("boot_count", n);
    return n;
}

bool nvsLoadPanicRecord(char* msg, size_t msg_len, char* bt, size_t bt_len, uint32_t* uptime_ms) {
    if (!prefs.getBool("panic_pending", false)) {
        return false;
    }
    if (msg && msg_len > 0) {
        prefs.getString("panic_msg", msg, msg_len);
    }
    if (bt && bt_len > 0) {
        prefs.getString("panic_bt", bt, bt_len);
    }
    if (uptime_ms) {
        *uptime_ms = prefs.getUInt("panic_uptime", 0u);
    }
    return true;
}

void nvsSavePanicRecord(const char* msg, const char* bt, uint32_t uptime_ms) {
    prefs.putBool("panic_pending", true);
    prefs.putString("panic_msg", msg ? msg : "");
    prefs.putString("panic_bt", bt ? bt : "");
    prefs.putUInt("panic_uptime", uptime_ms);
}

void nvsClearPanicRecord() {
    prefs.putBool("panic_pending", false);
    prefs.putString("panic_msg", "");
    prefs.putString("panic_bt", "");
    prefs.putUInt("panic_uptime", 0u);
}