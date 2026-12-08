#pragma once

#include <cstddef>
#include <cstdint>

enum class PidFormula : uint8_t {
    RawHex,
    PercentA,
    RpmAB,
    SpeedA,
    TempA_minus40,
    PercentA_half,
    MAF_AB_div100,
    PressureA,
    TimingA_half_minus64,
    FuelRateAB_div20,
    VoltageAB_div1000,
    AB_div100,
    A_div200,
};

struct PidMeta {
    uint8_t pid;
    const char* name_pt;
    const char* category;
    const char* unit;
    PidFormula formula;
};

const PidMeta* pidMetaFor(uint8_t pid);
size_t pidMetaCount();
const PidMeta* pidMetaAt(size_t index);
bool pidDecode(uint8_t pid, const uint8_t* data, size_t len, float& value, char* text, size_t text_len);
void pidDecodeHexRaw(const uint8_t* data, size_t len, char* text, size_t text_len);