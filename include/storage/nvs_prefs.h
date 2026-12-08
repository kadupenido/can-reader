#pragma once

#include <cstddef>
#include <cstdint>

struct SavedAdapter {
    bool valid;
    char name[32];
    char address[18];
};

bool nvsPrefsBegin();
void nvsPrefsEnd();
SavedAdapter nvsLoadLastAdapter();
void nvsSaveLastAdapter(const char* name, const char* address);
bool nvsLoadSdLogging();
void nvsSaveSdLogging(bool enabled);
bool nvsLoadErrLogging();
void nvsSaveErrLogging(bool enabled);
uint32_t nvsIncrementBootCount();
bool nvsLoadPanicRecord(char* msg, size_t msg_len, char* bt, size_t bt_len, uint32_t* uptime_ms);
void nvsSavePanicRecord(const char* msg, const char* bt, uint32_t uptime_ms);
void nvsClearPanicRecord();