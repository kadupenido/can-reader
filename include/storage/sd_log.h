#pragma once

#include <cstdint>

bool sdLogBegin();
bool sdLogIsPresent();
bool sdLogStartSession();
void sdLogRow(uint32_t ms, uint8_t pid, const char* name, float value, const char* unit,
              const char* reading);
void sdLogEndSession();