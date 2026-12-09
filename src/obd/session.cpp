#include "obd/session.h"
#include "obd/pid_table.h"
#include "storage/app_log.h"
#include <cstdio>
#include <cstring>
#include <string>

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool parseHexBytes(const char* text, uint8_t* out, size_t max_len, size_t& out_len) {
    out_len = 0;
    int hi = -1;
    for (const char* p = text; *p && out_len < max_len; ++p) {
        const int n = hexNibble(*p);
        if (n < 0) {
            if (*p == ' ' || *p == '\r' || *p == '\n' || *p == '>') {
                continue;
            }
            hi = -1;
            continue;
        }
        if (hi < 0) {
            hi = n;
        } else {
            out[out_len++] = static_cast<uint8_t>((hi << 4) | n);
            hi = -1;
        }
    }
    return out_len > 0;
}

static bool extractModePid(const uint8_t* bytes, size_t blen, uint8_t mode, uint8_t pid,
                           uint8_t* data_out, size_t max_out, size_t& len_out) {
    len_out = 0;
    const uint8_t expect = static_cast<uint8_t>(mode + 0x40);
    for (size_t i = 0; i + 1 < blen; i++) {
        if (bytes[i] == expect && (pid == 0xFF || bytes[i + 1] == pid)) {
            const size_t avail = (i + 2 < blen) ? blen - i - 2 : 0;
            // Varias ECUs vem concatenadas no mesmo texto. So cabe o destino.
            len_out = avail > max_out ? max_out : avail;
            if (len_out > 0 && data_out) {
                memcpy(data_out, bytes + i + 2, len_out);
            }
            return true;
        }
    }
    return false;
}

static void dtcFromBytes(uint8_t a, uint8_t b, char* code, size_t code_len) {
    const char type[] = "PCBU";
    const int t = (a >> 6) & 0x03;
    snprintf(code, code_len, "%c%01X%02X", type[t], a & 0x3F, b);
}

ObdSession::ObdSession(Elm327& elm) : elm_(elm) {}

bool ObdSession::parseObdPayload(const char* payload, uint8_t expected_mode, uint8_t expected_pid,
                                 uint8_t* data_out, size_t max_out, size_t& len_out) {
    len_out = 0;
    uint8_t bytes[96];
    size_t blen = 0;
    if (!payload || !data_out || max_out == 0) {
        return false;
    }
    if (!parseHexBytes(payload, bytes, sizeof(bytes), blen) || blen < 2) {
        return false;
    }
    return extractModePid(bytes, blen, expected_mode, expected_pid, data_out, max_out, len_out);
}

bool ObdSession::discoverSupportedPids(std::vector<uint8_t>& out_pids, bool* used_fallback) {
    out_pids.clear();
    if (used_fallback) {
        *used_fallback = false;
    }

    const uint8_t queries[] = {0x00, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0};
    for (uint8_t base : queries) {
        char cmd[8];
        snprintf(cmd, sizeof(cmd), "01%02X", base);
        ElmResponse r{};
        APP_LOG_I("obd", "bitmap consultando %s", cmd);
        if (!elm_.sendObdHex(cmd, r, 8000)) {
            APP_LOG_W("obd", "bitmap 01%02X timeout", base);
            if (base >= 0x40 && out_pids.size() > 0) {
                break;
            }
            continue;
        }
        if (r.no_data) {
            APP_LOG_I("obd", "bitmap 01%02X sem dado", base);
            if (base >= 0x40 && out_pids.size() > 0) {
                break;
            }
            continue;
        }
        uint8_t data[4];
        size_t dlen = 0;
        if (!parseObdPayload(r.payload, 0x01, base, data, sizeof(data), dlen) || dlen < 4) {
            APP_LOG_W("obd", "bitmap 01%02X invalido raw=%s", base, r.payload);
            continue;
        }
        APP_LOG_I("obd", "bitmap 01%02X %02X %02X %02X %02X", base, data[0], data[1], data[2],
                  data[3]);
        bool any_bit = false;
        for (uint8_t bit = 0; bit < 32; bit++) {
            const uint8_t byte_idx = bit / 8;
            const uint8_t mask = static_cast<uint8_t>(1u << (7 - (bit % 8)));
            if (data[byte_idx] & mask) {
                const uint8_t pid = static_cast<uint8_t>(base + 1 + bit);
                if (pid != 0x00) {
                    out_pids.push_back(pid);
                    any_bit = true;
                }
            }
        }
        if (!any_bit && base >= 0x40) {
            break;
        }
    }

    if (out_pids.empty()) {
        static const uint8_t kMinimal[] = {0x0C, 0x0D, 0x05, 0x04, 0x0B, 0x0F, 0x10, 0x11};
        for (uint8_t pid : kMinimal) {
            out_pids.push_back(pid);
        }
        if (used_fallback) {
            *used_fallback = true;
        }
    }
    APP_LOG_I("obd", "PIDs no bitmap=%u fallback=%d", static_cast<unsigned>(out_pids.size()),
              (used_fallback && *used_fallback) ? 1 : 0);
    return !out_pids.empty();
}

bool ObdSession::readPid(uint8_t pid, uint8_t* data_out, size_t max_out, size_t& len_out,
                         char* raw_out, size_t raw_len) {
    char cmd[8];
    snprintf(cmd, sizeof(cmd), "01%02X", pid);
    ElmResponse r{};
    if (!elm_.sendObdHex(cmd, r, 8000)) {
        return false;
    }
    if (raw_out && raw_len > 0) {
        strncpy(raw_out, r.payload, raw_len - 1);
        raw_out[raw_len - 1] = '\0';
    }
    if (r.no_data) {
        return false;
    }
#ifdef OBD_DEBUG
    Serial.printf("PID %02X: %s\n", pid, r.payload);
#endif
    return parseObdPayload(r.payload, 0x01, pid, data_out, max_out, len_out);
}

bool ObdSession::probeEcu() {
    uint8_t data[8];
    size_t len = 0;
    if (readPid(0x0C, data, sizeof(data), len) && len > 0) {
        return true;
    }
    len = 0;
    return readPid(0x00, data, sizeof(data), len) && len > 0;
}

bool ObdSession::readDtcs(std::vector<std::pair<std::string, std::string>>& dtcs) {
    dtcs.clear();
    ElmResponse r{};
    if (!elm_.sendObdHex("03", r, 8000) || r.no_data) {
        return true;
    }
    uint8_t bytes[64];
    size_t blen = 0;
    parseHexBytes(r.payload, bytes, sizeof(bytes), blen);
    size_t idx = 0;
    for (size_t i = 0; i + 1 < blen; i++) {
        if (bytes[i] == 0x43) {
            idx = i + 1;
            break;
        }
    }
    if (idx >= blen) {
        return true;
    }
    const size_t count = bytes[idx];
    idx++;
    for (size_t j = 0; j < count && idx + 1 < blen; j++, idx += 2) {
        char code[8];
        dtcFromBytes(bytes[idx], bytes[idx + 1], code, sizeof(code));
        dtcs.emplace_back(code, "Código OBD-II genérico");
    }
    return true;
}

bool ObdSession::readVin(char* vin_out, size_t vin_len) {
    ElmResponse r{};
    if (!elm_.sendObdHex("0902", r, 10000) || r.no_data) {
        return false;
    }
    uint8_t bytes[96];
    size_t blen = 0;
    parseHexBytes(r.payload, bytes, sizeof(bytes), blen);
    uint8_t vin_bytes[64];
    size_t vlen = 0;
    if (!extractModePid(bytes, blen, 0x09, 0x02, vin_bytes, sizeof(vin_bytes), vlen)) {
        return false;
    }
    size_t pos = 0;
    for (size_t i = 0; i < vlen && pos + 1 < vin_len; i++) {
        const char c = static_cast<char>(vin_bytes[i]);
        if (c >= 0x20 && c <= 0x7E) {
            vin_out[pos++] = c;
        }
    }
    vin_out[pos] = '\0';
    return pos >= 11;
}