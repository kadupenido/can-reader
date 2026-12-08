#pragma once

#include <cstdint>

bool sdLogBegin();
bool sdLogIsPresent();
bool sdLogStartSession();
void sdLogRow(uint32_t ms, uint8_t pid, float value, const char* text);
void sdLogEndSession();