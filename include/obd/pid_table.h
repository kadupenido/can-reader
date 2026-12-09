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
    RuntimeAB,
    DistanceAB,
    MilStatus,
    FreezeDtc,
    FuelSystem,
    SecondaryAir,
    O2SensorLoc,
    ObdStandard,
    FuelType,
    LambdaAB_div32768,
    TempAB_div10_minus40,
    TorqueA_minus125,
    TorqueRefAB,
    FlowAB_div50,
    Odometer32_div10,
    WidebandO2,
    SignedAB_div4_kPa,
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
bool pidMetaIsLoggable(uint8_t pid);
const char* pidUiDropdownOptions();
size_t pidUiSectionCount();
const char* pidUiSectionLabelAt(size_t index);
bool pidBelongsToUiSection(uint8_t pid, size_t section_index);