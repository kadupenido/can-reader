#include "obd/pid_table.h"
#include <cstdio>
#include <cstring>

static const PidMeta kTable[] = {
    {0x00, "PIDs suportados 01-20", "Sistema", "bitmap", PidFormula::RawHex},
    {0x01, "Status MIL e DTCs", "Sistema", "flags", PidFormula::RawHex},
    {0x02, "Freeze DTC", "Sistema", "hex", PidFormula::RawHex},
    {0x03, "Tipo combustível", "Combustível", "", PidFormula::SpeedA},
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
    {0x12, "Ar secundário", "Emissões", "", PidFormula::RawHex},
    {0x13, "Sensores O2", "Emissões", "", PidFormula::RawHex},
    {0x14, "O2 B1S1", "Emissões", "V", PidFormula::A_div200},
    {0x15, "O2 B1S2", "Emissões", "V", PidFormula::A_div200},
    {0x1C, "Padrão OBD", "Sistema", "", PidFormula::SpeedA},
    {0x1F, "Tempo desde partida", "Sistema", "s", PidFormula::SpeedA},
    {0x21, "Distância com MIL", "Sistema", "km", PidFormula::SpeedA},
    {0x2C, "Cmd EGR", "Emissões", "%", PidFormula::PercentA},
    {0x2D, "Erro EGR", "Emissões", "%", PidFormula::PercentA_half},
    {0x2F, "Nível combustível", "Combustível", "%", PidFormula::PercentA},
    {0x31, "Distância pós-DTC clear", "Sistema", "km", PidFormula::SpeedA},
    {0x33, "Pressão barométrica", "Emissões", "kPa", PidFormula::PressureA},
    {0x34, "O2 B1S1 wide", "Emissões", "ratio", PidFormula::AB_div100},
    {0x3C, "Temp. catalisador B1S1", "Emissões", "°C", PidFormula::TempA_minus40},
    {0x42, "Tensão módulo", "Elétrico", "V", PidFormula::VoltageAB_div1000},
    {0x43, "Carga absoluta", "Motor", "%", PidFormula::PercentA},
    {0x44, "Eq. combustível cmd", "Combustível", "ratio", PidFormula::AB_div100},
    {0x45, "Throttle relativo", "Motor", "%", PidFormula::PercentA},
    {0x46, "Temp. ambiente", "Motor", "°C", PidFormula::TempA_minus40},
    {0x47, "Throttle absoluto B", "Motor", "%", PidFormula::PercentA},
    {0x49, "Acelerador pedal", "Motor", "%", PidFormula::PercentA},
    {0x4C, "Comando TB", "Motor", "%", PidFormula::PercentA},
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

    switch (meta->formula) {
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
    default:
        pidDecodeHexRaw(data, len, text, text_len);
        value = A;
        return true;
    }
    if (meta->unit[0]) {
        snprintf(text, text_len, "%.1f %s", value, meta->unit);
    } else {
        snprintf(text, text_len, "%.1f", value);
    }
    return true;
}