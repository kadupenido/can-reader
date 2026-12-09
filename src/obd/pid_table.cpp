#include "obd/pid_table.h"
#include <cstdio>
#include <cstring>

static const PidMeta kTable[] = {
    {0x00, "PIDs suportados 01-20", "Sistema", "bitmap", PidFormula::RawHex},
    {0x01, "Status MIL", "Sistema", "", PidFormula::MilStatus},
    {0x02, "Freeze DTC", "Sistema", "", PidFormula::FreezeDtc},
    {0x03, "Sistema combustível", "Combustível", "", PidFormula::FuelSystem},
    {0x04, "Carga do motor", "Motor", "%", PidFormula::PercentA},
    {0x05, "Temp. arrefecimento", "Motor", "°C", PidFormula::TempA_minus40},
    {0x06, "STFT banco 1", "Combustível", "%", PidFormula::PercentA_half},
    {0x07, "LTFT banco 1", "Combustível", "%", PidFormula::PercentA_half},
    {0x08, "STFT banco 2", "Combustível", "%", PidFormula::PercentA_half},
    {0x09, "LTFT banco 2", "Combustível", "%", PidFormula::PercentA_half},
    {0x0A, "Pressão combustível", "Combustível", "kPa", PidFormula::PressureA},
    {0x0B, "Pressão coletor MAP", "Motor", "kPa", PidFormula::PressureA},
    {0x0C, "RPM", "Motor", "rpm", PidFormula::RpmAB},
    {0x0D, "Velocidade", "Motor", "km/h", PidFormula::SpeedA},
    {0x0E, "Avanço ignição", "Motor", "°", PidFormula::TimingA_half_minus64},
    {0x0F, "Temp. ar admissão", "Motor", "°C", PidFormula::TempA_minus40},
    {0x10, "Vazão MAF", "Combustível", "g/s", PidFormula::MAF_AB_div100},
    {0x11, "Posição borboleta", "Motor", "%", PidFormula::PercentA},
    {0x12, "Ar secundário", "Emissões", "", PidFormula::SecondaryAir},
    {0x13, "Sensores O2", "Emissões", "", PidFormula::O2SensorLoc},
    {0x14, "O2 B1S1", "Emissões", "V", PidFormula::A_div200},
    {0x15, "O2 B1S2", "Emissões", "V", PidFormula::A_div200},
    {0x1C, "Padrão OBD", "Sistema", "", PidFormula::ObdStandard},
    {0x1F, "Tempo desde partida", "Sistema", "", PidFormula::RuntimeAB},
    {0x21, "Distância com MIL", "Sistema", "km", PidFormula::DistanceAB},
    {0x2C, "Cmd EGR", "Emissões", "%", PidFormula::PercentA},
    {0x2D, "Erro EGR", "Emissões", "%", PidFormula::PercentA_half},
    {0x2E, "Cmd purge", "Emissões", "%", PidFormula::PercentA},
    {0x2F, "Nível combustível", "Combustível", "%", PidFormula::PercentA},
    {0x30, "Aquec. desde clear", "Sistema", "", PidFormula::SpeedA},
    {0x31, "Distância pós-DTC clear", "Sistema", "km", PidFormula::DistanceAB},
    {0x32, "Pressão vapor EVAP", "Emissões", "kPa", PidFormula::SignedAB_div4_kPa},
    {0x33, "Pressão barométrica", "Emissões", "kPa", PidFormula::PressureA},
    {0x34, "O2 B1S1 wide", "Emissões", "lambda", PidFormula::WidebandO2},
    {0x3C, "Temp. catalisador B1S1", "Emissões", "°C", PidFormula::TempAB_div10_minus40},
    {0x42, "Tensão módulo", "Elétrico", "V", PidFormula::VoltageAB_div1000},
    {0x43, "Carga absoluta", "Motor", "%", PidFormula::PercentA},
    {0x44, "Eq. combustível cmd", "Combustível", "lambda", PidFormula::LambdaAB_div32768},
    {0x52, "Pct. etanol", "Combustível", "%", PidFormula::PercentA},
    {0x62, "Torque real", "Motor", "%", PidFormula::TorqueA_minus125},
    {0x63, "Torque referência", "Motor", "N·m", PidFormula::TorqueRefAB},
    {0x8E, "Torque atrito", "Motor", "%", PidFormula::TorqueA_minus125},
    {0x9D, "Vazão combustível", "Combustível", "g/s", PidFormula::FlowAB_div50},
    {0xA6, "Hodômetro", "Sistema", "km", PidFormula::Odometer32_div10},
    {0x45, "Throttle relativo", "Motor", "%", PidFormula::PercentA},
    {0x46, "Temp. ambiente", "Motor", "°C", PidFormula::TempA_minus40},
    {0x47, "Throttle absoluto B", "Motor", "%", PidFormula::PercentA},
    {0x49, "Acelerador pedal", "Motor", "%", PidFormula::PercentA},
    {0x4C, "Comando TB", "Motor", "%", PidFormula::PercentA},
    {0x51, "Tipo combustível", "Combustível", "", PidFormula::FuelType},
    {0x5E, "Taxa consumo motor", "Combustível", "L/h", PidFormula::FuelRateAB_div20},
};

const PidMeta* pidMetaFor(uint8_t pid) {
    for (const auto& m : kTable) {
        if (m.pid == pid) {
            return &m;
        }
    }
    return nullptr;
}

size_t pidMetaCount() {
    return sizeof(kTable) / sizeof(kTable[0]);
}

const PidMeta* pidMetaAt(size_t index) {
    if (index >= pidMetaCount()) {
        return nullptr;
    }
    return &kTable[index];
}

bool pidMetaIsLoggable(uint8_t pid) {
    const PidMeta* meta = pidMetaFor(pid);
    if (!meta) {
        return false;
    }
    return meta->formula != PidFormula::RawHex;
}

static const char* kUiSections[] = {
    "Motor",
    "Combustível",
    "Emissões",
    "Sistema",
    "Elétrico",
    "Outros",
};

const char* pidUiDropdownOptions() {
    return "Motor\n"
           "Combustível\n"
           "Emissões\n"
           "Sistema\n"
           "Elétrico\n"
           "Outros";
}

size_t pidUiSectionCount() {
    return sizeof(kUiSections) / sizeof(kUiSections[0]);
}

const char* pidUiSectionLabelAt(size_t index) {
    if (index >= pidUiSectionCount()) {
        return nullptr;
    }
    return kUiSections[index];
}

bool pidBelongsToUiSection(uint8_t pid, size_t section_index) {
    const char* section = pidUiSectionLabelAt(section_index);
    if (!section) {
        return false;
    }
    const PidMeta* meta = pidMetaFor(pid);
    if (strcmp(section, "Outros") == 0) {
        return meta == nullptr || !pidMetaIsLoggable(pid);
    }
    if (!pidMetaIsLoggable(pid) || meta == nullptr) {
        return false;
    }
    return strcmp(meta->category, section) == 0;
}

void pidDecodeHexRaw(const uint8_t* data, size_t len, char* text, size_t text_len) {
    if (!data || len == 0) {
        snprintf(text, text_len, "--");
        return;
    }
    char* p = text;
    size_t rem = text_len;
    for (size_t i = 0; i < len && rem > 4; i++) {
        const int n = snprintf(p, rem, "%s%02X", i > 0 ? " " : "", data[i]);
        if (n < 0) {
            break;
        }
        p += static_cast<size_t>(n);
        rem -= static_cast<size_t>(n);
    }
}

static void dtcFromBytes(uint8_t a, uint8_t b, char* code, size_t code_len) {
    if (a == 0 && b == 0) {
        snprintf(code, code_len, "--");
        return;
    }
    const char type[] = "PCBU";
    const int t = (a >> 6) & 0x03;
    snprintf(code, code_len, "%c%01X%02X", type[t], a & 0x3F, b);
}

static const char* fuelSystemShort(uint8_t v) {
    switch (v) {
    case 1:
        return "aberta (frio)";
    case 2:
        return "fechada";
    case 4:
        return "aberta (carga)";
    case 8:
        return "aberta (falha)";
    case 16:
        return "fechada (falha)";
    default:
        return nullptr;
    }
}

static void decodeFuelSystem(uint8_t a, uint8_t b, char* text, size_t text_len) {
    const char* s1 = fuelSystemShort(a);
    const char* s2 = fuelSystemShort(b);
    if (s1 && s2 && b != 0) {
        snprintf(text, text_len, "S1 %s · S2 %s", s1, s2);
        return;
    }
    if (s1) {
        snprintf(text, text_len, "%s", s1);
        return;
    }
    if (a == 0 && b == 0) {
        snprintf(text, text_len, "--");
        return;
    }
    snprintf(text, text_len, "sis. %u", static_cast<unsigned>(a));
}

static void decodeMilStatus(uint8_t a, char* text, size_t text_len) {
    const bool mil = (a & 0x80) != 0;
    const unsigned faults = a & 0x7F;
    snprintf(text, text_len, "MIL %s · %u falha%s", mil ? "on" : "off", faults,
             faults == 1 ? "" : "s");
}

static void decodeSecondaryAir(uint8_t a, char* text, size_t text_len) {
    switch (a) {
    case 1:
        snprintf(text, text_len, "antes do cat.");
        break;
    case 2:
        snprintf(text, text_len, "depois do cat.");
        break;
    case 4:
        snprintf(text, text_len, "desligado");
        break;
    case 8:
        snprintf(text, text_len, "bomba diag.");
        break;
    default:
        snprintf(text, text_len, "modo %u", static_cast<unsigned>(a));
        break;
    }
}

static void decodeObdStandard(uint8_t a, char* text, size_t text_len) {
    switch (a) {
    case 1:
        snprintf(text, text_len, "OBD-II");
        break;
    case 2:
        snprintf(text, text_len, "OBD");
        break;
    case 3:
        snprintf(text, text_len, "EOBD");
        break;
    case 4:
        snprintf(text, text_len, "EOBD+OBD-II");
        break;
    case 5:
        snprintf(text, text_len, "JOBD");
        break;
    case 6:
        snprintf(text, text_len, "JOBD+OBD-II");
        break;
    case 7:
        snprintf(text, text_len, "OBD+EOBD");
        break;
    case 8:
        snprintf(text, text_len, "OBD+EOBD+JOBD");
        break;
    case 9:
        snprintf(text, text_len, "OBD-I");
        break;
    case 10:
        snprintf(text, text_len, "OBD-I+OBD-II");
        break;
    case 11:
        snprintf(text, text_len, "EMP");
        break;
    case 12:
        snprintf(text, text_len, "EMP+OBD");
        break;
    case 13:
        snprintf(text, text_len, "EMP+OBD+OBD-II");
        break;
    case 23:
        snprintf(text, text_len, "OBDBr-1");
        break;
    default:
        snprintf(text, text_len, "padrão %u", static_cast<unsigned>(a));
        break;
    }
}

static void decodeFuelType(uint8_t a, char* text, size_t text_len) {
    switch (a) {
    case 0:
        snprintf(text, text_len, "não equipado");
        break;
    case 1:
        snprintf(text, text_len, "gasolina");
        break;
    case 2:
        snprintf(text, text_len, "metanol");
        break;
    case 3:
        snprintf(text, text_len, "etanol");
        break;
    case 4:
        snprintf(text, text_len, "diesel");
        break;
    case 5:
        snprintf(text, text_len, "GNV");
        break;
    case 6:
        snprintf(text, text_len, "GPL");
        break;
    case 7:
        snprintf(text, text_len, "elétrico");
        break;
    case 8:
        snprintf(text, text_len, "híbrido gas.");
        break;
    case 9:
        snprintf(text, text_len, "híbrido etanol");
        break;
    case 10:
        snprintf(text, text_len, "híbrido diesel");
        break;
    case 11:
        snprintf(text, text_len, "híbrido GNV");
        break;
    case 12:
        snprintf(text, text_len, "híbrido elét.");
        break;
    case 13:
        snprintf(text, text_len, "flex");
        break;
    case 14:
        snprintf(text, text_len, "flex GNV");
        break;
    case 15:
        snprintf(text, text_len, "flex etanol");
        break;
    case 16:
        snprintf(text, text_len, "flex GNC");
        break;
    case 17:
        snprintf(text, text_len, "NGV");
        break;
    case 18:
        snprintf(text, text_len, "diesel/elet.");
        break;
    case 19:
        snprintf(text, text_len, "biodiesel");
        break;
    default:
        snprintf(text, text_len, "tipo %u", static_cast<unsigned>(a));
        break;
    }
}

static void decodeO2SensorLoc(uint8_t a, char* text, size_t text_len) {
    static const char* kBits[] = {"B1S1", "B1S2", "B1S3", "B1S4", "B2S1", "B2S2", "B2S3", "B2S4"};
    char* p = text;
    size_t rem = text_len;
    bool any = false;
    for (int bit = 0; bit < 8 && rem > 2; bit++) {
        if (a & (1u << bit)) {
            const int n = snprintf(p, rem, "%s%s", any ? " " : "", kBits[bit]);
            if (n < 0) {
                break;
            }
            p += static_cast<size_t>(n);
            rem -= static_cast<size_t>(n);
            any = true;
        }
    }
    if (!any) {
        snprintf(text, text_len, "nenhum");
    }
}

static void formatRuntime(uint16_t seconds, char* text, size_t text_len) {
    if (seconds >= 3600) {
        const unsigned h = seconds / 3600;
        const unsigned m = (seconds % 3600) / 60;
        snprintf(text, text_len, "%u h %02u min", h, m);
        return;
    }
    const unsigned m = seconds / 60;
    const unsigned s = seconds % 60;
    snprintf(text, text_len, "%u min %02u s", m, s);
}

static void formatNumeric(PidFormula formula, float value, const char* unit, char* text, size_t text_len) {
    int decimals = 0;
    switch (formula) {
    case PidFormula::PercentA_half:
    case PidFormula::TimingA_half_minus64:
        decimals = 1;
        break;
    case PidFormula::MAF_AB_div100:
    case PidFormula::VoltageAB_div1000:
    case PidFormula::AB_div100:
    case PidFormula::A_div200:
    case PidFormula::FuelRateAB_div20:
    case PidFormula::LambdaAB_div32768:
    case PidFormula::FlowAB_div50:
    case PidFormula::SignedAB_div4_kPa:
    case PidFormula::Odometer32_div10:
        decimals = 2;
        break;
    case PidFormula::TempAB_div10_minus40:
        decimals = 1;
        break;
    default:
        decimals = 0;
        break;
    }
    if (unit && unit[0]) {
        if (decimals == 0) {
            snprintf(text, text_len, "%.0f %s", value, unit);
        } else if (decimals == 1) {
            snprintf(text, text_len, "%.1f %s", value, unit);
        } else {
            snprintf(text, text_len, "%.2f %s", value, unit);
        }
    } else if (decimals == 0) {
        snprintf(text, text_len, "%.0f", value);
    } else if (decimals == 1) {
        snprintf(text, text_len, "%.1f", value);
    } else {
        snprintf(text, text_len, "%.2f", value);
    }
}

bool pidDecode(uint8_t pid, const uint8_t* data, size_t len, float& value, char* text, size_t text_len) {
    if (!data || len == 0) {
        snprintf(text, text_len, "--");
        value = 0;
        return false;
    }
    const PidMeta* meta = pidMetaFor(pid);
    if (!meta) {
        pidDecodeHexRaw(data, len, text, text_len);
        value = data[0];
        return true;
    }
    const uint8_t A = data[0];
    const uint8_t B = len > 1 ? data[1] : 0;
    const uint8_t C = len > 2 ? data[2] : 0;
    const uint8_t D = len > 3 ? data[3] : 0;

    switch (meta->formula) {
    case PidFormula::RawHex:
        pidDecodeHexRaw(data, len, text, text_len);
        value = A;
        return true;
    case PidFormula::MilStatus:
        decodeMilStatus(A, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::FreezeDtc: {
        char code[8];
        dtcFromBytes(A, B, code, sizeof(code));
        snprintf(text, text_len, "%s", code);
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B);
        return true;
    }
    case PidFormula::FuelSystem:
        decodeFuelSystem(A, B, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::SecondaryAir:
        decodeSecondaryAir(A, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::O2SensorLoc:
        decodeO2SensorLoc(A, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::ObdStandard:
        decodeObdStandard(A, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::FuelType:
        decodeFuelType(A, text, text_len);
        value = static_cast<float>(A);
        return true;
    case PidFormula::RuntimeAB: {
        const uint16_t sec = static_cast<uint16_t>((static_cast<uint16_t>(A) << 8) | B);
        formatRuntime(sec, text, text_len);
        value = static_cast<float>(sec);
        return true;
    }
    case PidFormula::DistanceAB:
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B);
        formatNumeric(PidFormula::SpeedA, value, meta->unit, text, text_len);
        return true;
    case PidFormula::WidebandO2: {
        const uint16_t lam_raw = static_cast<uint16_t>((static_cast<uint16_t>(A) << 8) | B);
        value = static_cast<float>(lam_raw) * 2.0f / 65536.0f;
        if (len >= 4) {
            const uint16_t v_raw = static_cast<uint16_t>((static_cast<uint16_t>(C) << 8) | D);
            const float volts = static_cast<float>(v_raw) * 8.0f / 65536.0f;
            snprintf(text, text_len, "%.3f lambda · %.3f V", value, volts);
        } else {
            snprintf(text, text_len, "%.3f lambda", value);
        }
        return true;
    }
    case PidFormula::LambdaAB_div32768:
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B) * 2.0f / 65536.0f;
        formatNumeric(meta->formula, value, meta->unit, text, text_len);
        return true;
    case PidFormula::TempAB_div10_minus40:
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B) / 10.0f - 40.0f;
        formatNumeric(meta->formula, value, meta->unit, text, text_len);
        return true;
    case PidFormula::TorqueA_minus125:
        value = static_cast<float>(A) - 125.0f;
        formatNumeric(PidFormula::SpeedA, value, meta->unit, text, text_len);
        return true;
    case PidFormula::TorqueRefAB:
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B);
        formatNumeric(PidFormula::SpeedA, value, meta->unit, text, text_len);
        return true;
    case PidFormula::FlowAB_div50:
        value = static_cast<float>((static_cast<uint16_t>(A) << 8) | B) / 50.0f;
        formatNumeric(meta->formula, value, meta->unit, text, text_len);
        return true;
    case PidFormula::SignedAB_div4_kPa: {
        const int16_t raw = static_cast<int16_t>((static_cast<uint16_t>(A) << 8) | B);
        value = static_cast<float>(raw) / 4000.0f;
        formatNumeric(meta->formula, value, meta->unit, text, text_len);
        return true;
    }
    case PidFormula::Odometer32_div10:
        if (len < 4) {
            snprintf(text, text_len, "--");
            value = 0;
            return false;
        }
        value = static_cast<float>((static_cast<uint32_t>(A) << 24) |
                                   (static_cast<uint32_t>(B) << 16) |
                                   (static_cast<uint32_t>(C) << 8) |
                                   static_cast<uint32_t>(D)) /
                10.0f;
        formatNumeric(meta->formula, value, meta->unit, text, text_len);
        return true;
    case PidFormula::PercentA:
        value = (100.0f / 255.0f) * A;
        break;
    case PidFormula::PercentA_half:
        value = (100.0f / 128.0f) * (A - 128.0f);
        break;
    case PidFormula::RpmAB:
        value = ((256.0f * A) + B) / 4.0f;
        break;
    case PidFormula::SpeedA:
        value = A;
        break;
    case PidFormula::TempA_minus40:
        value = static_cast<float>(A) - 40.0f;
        break;
    case PidFormula::MAF_AB_div100:
        value = ((256.0f * A) + B) / 100.0f;
        break;
    case PidFormula::PressureA:
        value = A;
        break;
    case PidFormula::TimingA_half_minus64:
        value = (A / 2.0f) - 64.0f;
        break;
    case PidFormula::FuelRateAB_div20:
        value = ((256.0f * A) + B) / 20.0f;
        break;
    case PidFormula::VoltageAB_div1000:
        value = ((256.0f * A) + B) / 1000.0f;
        break;
    case PidFormula::AB_div100:
        value = ((256.0f * A) + B) / 100.0f;
        break;
    case PidFormula::A_div200:
        value = A / 200.0f;
        break;
    }

    formatNumeric(meta->formula, value, meta->unit, text, text_len);
    return true;
}