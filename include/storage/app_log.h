#pragma once

#include <cstdarg>
#include <cstdint>

enum class AppLogLevel : uint8_t {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
};

void appLogInit();
void appLogSetSdEnabled(bool enabled);
bool appLogSdEnabled();
void appLogBootReport();
void appLogWrite(AppLogLevel level, const char* tag, const char* fmt, ...);
void appLogWriteV(AppLogLevel level, const char* tag, const char* fmt, va_list args);

#define APP_LOG_D(tag, fmt, ...) appLogWrite(AppLogLevel::Debug, tag, fmt, ##__VA_ARGS__)
#define APP_LOG_I(tag, fmt, ...) appLogWrite(AppLogLevel::Info, tag, fmt, ##__VA_ARGS__)
#define APP_LOG_W(tag, fmt, ...) appLogWrite(AppLogLevel::Warn, tag, fmt, ##__VA_ARGS__)
#define APP_LOG_E(tag, fmt, ...) appLogWrite(AppLogLevel::Error, tag, fmt, ##__VA_ARGS__)