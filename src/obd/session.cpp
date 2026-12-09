#include "obd/session.h"
#include "obd/pid_table.h"
#include "storage/app_log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

static bool parseHexBytes(const char* text, uint8_t* out, size_t max_len, size_t& out_len) {
    out_len = 0;
    int hi = -1;
    for (const char* p = text; *p && out_len < max_len; ++p) {
        const int n = hexNibble(*p);
        if (n < 0) {
            if (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t' || *p == '>') {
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

static size_t dataLenUntilNextFrame(const uint8_t* data, size_t avail) {
    for (size_t i = 0; i < avail; i++) {
        if (data[i] == 0x41 || data[i] == 0x7F) {
            return i;
        }
    }
    return avail;
}

static bool isHeaderToken(const char* tok, uint32_t& header_out) {
    const size_t len = strlen(tok);
    if (len != 3 && len != 8) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (hexNibble(tok[i]) < 0) {
            return false;
        }
    }
    header_out = static_cast<uint32_t>(strtoul(tok, nullptr, 16));
    return true;
}

static bool parseLineTokens(const char* line, uint8_t* bytes, size_t max_len, size_t& blen,
                            uint32_t& line_header) {
    blen = 0;
    line_header = 0;
    char copy[200];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char* ctx = nullptr;
    char* tok = strtok_r(copy, " \t", &ctx);
    bool header_done = false;
    while (tok && blen < max_len) {
        if (!header_done) {
            uint32_t hdr = 0;
            if (isHeaderToken(tok, hdr)) {
                line_header = hdr;
                header_done = true;
                tok = strtok_r(nullptr, " \t", &ctx);
                continue;
            }
        }
        header_done = true;
        if (strlen(tok) != 2) {
            tok = strtok_r(nullptr, " \t", &ctx);
            continue;
        }
        const int hi = hexNibble(tok[0]);
        const int lo = hexNibble(tok[1]);
        if (hi < 0 || lo < 0) {
            tok = strtok_r(nullptr, " \t", &ctx);
            continue;
        }
        bytes[blen++] = static_cast<uint8_t>((hi << 4) | lo);
        tok = strtok_r(nullptr, " \t", &ctx);
    }
    return blen > 0;
}

static bool lineHasNegativeResponse(const uint8_t* bytes, size_t blen) {
    for (size_t i = 0; i + 2 < blen; i++) {
        if (bytes[i] == 0x7F && bytes[i + 1] == 0x01) {
            return true;
        }
    }
    return false;
}

static bool extractServicePayload(const uint8_t* bytes, size_t blen, uint8_t mode, uint8_t pid,
                                  uint8_t* data_out, size_t max_out, size_t& len_out) {
    len_out = 0;
    const uint8_t expect = static_cast<uint8_t>(mode + 0x40);
    for (size_t i = 0; i < blen; i++) {
        if (bytes[i] != expect) {
            continue;
        }
        size_t start = 0;
        if (mode == 0x03) {
            start = i + 1;
        } else {
            if (i + 1 >= blen) {
                return false;
            }
            if (pid != 0xFF && bytes[i + 1] != pid) {
                continue;
            }
            start = i + 2;
        }
        if (start >= blen) {
            return true;
        }
        const size_t avail = blen - start;
        const size_t span = dataLenUntilNextFrame(bytes + start, avail);
        len_out = span > max_out ? max_out : span;
        if (len_out > 0 && data_out) {
            memcpy(data_out, bytes + start, len_out);
        }
        return true;
    }
    return false;
}

static unsigned popcountBitmap32(const uint8_t* data, size_t len) {
    unsigned count = 0;
    const size_t n = len < 4 ? len : 4;
    for (size_t b = 0; b < 32; b++) {
        const uint8_t byte_idx = static_cast<uint8_t>(b / 8);
        if (byte_idx >= n) {
            break;
        }
        const uint8_t mask = static_cast<uint8_t>(1u << (7 - (b % 8)));
        if (data[byte_idx] & mask) {
            count++;
        }
    }
    return count;
}

static void dtcFromBytes(uint8_t a, uint8_t b, char* code, size_t code_len) {
    const char type[] = "PCBU";
    const int t = (a >> 6) & 0x03;
    snprintf(code, code_len, "%c%01X%02X", type[t], a & 0x3F, b);
}

ObdSession::ObdSession(Elm327& elm) : elm_(elm) {}

void ObdSession::lockEcuFromPayload(const char* payload, uint8_t mode, uint8_t pid) {
    if (!payload || elm_.hasLockedEcuHeader()) {
        return;
    }

    char buf[256];
    strncpy(buf, payload, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    uint32_t best_hdr = 0;
    unsigned best_bits = 0;

    for (char* line = buf; line != nullptr;) {
        char* next = strchr(line, '\n');
        if (next) {
            *next = '\0';
            ++next;
        }
        if (line[0] == '\0') {
            line = next;
            continue;
        }

        uint8_t bytes[64];
        size_t blen = 0;
        uint32_t line_hdr = 0;
        if (!parseLineTokens(line, bytes, sizeof(bytes), blen, line_hdr) ||
            lineHasNegativeResponse(bytes, blen)) {
            line = next;
            continue;
        }

        uint8_t data[8];
        size_t dlen = 0;
        if (!extractServicePayload(bytes, blen, mode, pid, data, sizeof(data), dlen)) {
            line = next;
            continue;
        }

        const unsigned bits = popcountBitmap32(data, dlen);
        if (bits > best_bits && line_hdr != 0) {
            best_bits = bits;
            best_hdr = line_hdr;
        }
        line = next;
    }

    if (best_hdr != 0) {
        elm_.setLockedEcuHeader(best_hdr);
        APP_LOG_I("obd", "ECU travada cabecalho=%03lX bitmap_bits=%u",
                  static_cast<unsigned long>(best_hdr), best_bits);
    }
}

bool ObdSession::parseObdPayload(const char* payload, uint8_t expected_mode, uint8_t expected_pid,
                                 uint8_t* data_out, size_t max_out, size_t& len_out) {
    len_out = 0;
    if (!payload || !data_out || max_out == 0) {
        return false;
    }

    const uint32_t locked = elm_.lockedEcuHeader();
    bool any_line = false;

    char buf[256];
    strncpy(buf, payload, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    for (char* line = buf; line != nullptr;) {
        char* next = strchr(line, '\n');
        if (next) {
            *next = '\0';
            ++next;
        }
        if (line[0] == '\0') {
            line = next;
            continue;
        }
        any_line = true;

        uint8_t bytes[64];
        size_t blen = 0;
        uint32_t line_hdr = 0;
        if (!parseLineTokens(line, bytes, sizeof(bytes), blen, line_hdr)) {
            line = next;
            continue;
        }
        if (lineHasNegativeResponse(bytes, blen)) {
            line = next;
            continue;
        }
        if (locked != 0 && line_hdr != 0 && line_hdr != locked) {
            line = next;
            continue;
        }

        size_t dlen = 0;
        if (extractServicePayload(bytes, blen, expected_mode, expected_pid, data_out, max_out,
                                  dlen)) {
            len_out = dlen;
            return true;
        }
        line = next;
    }

    if (!any_line || strchr(payload, '\n') != nullptr) {
        return false;
    }

    uint8_t bytes[96];
    size_t blen = 0;
    if (!parseHexBytes(payload, bytes, sizeof(bytes), blen) || blen < 2) {
        return false;
    }
    if (lineHasNegativeResponse(bytes, blen)) {
        return false;
    }
    return extractServicePayload(bytes, blen, expected_mode, expected_pid, data_out, max_out,
                                 len_out);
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
        if (base == 0x00) {
            lockEcuFromPayload(r.payload, 0x01, 0x00);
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

    uint8_t data[64];
    size_t dlen = 0;
    if (!parseObdPayload(r.payload, 0x03, 0x00, data, sizeof(data), dlen) || dlen == 0) {
        return true;
    }

    const size_t count = data[0];
    size_t idx = 1;
    for (size_t j = 0; j < count && idx + 1 < dlen; j++, idx += 2) {
        char code[8];
        dtcFromBytes(data[idx], data[idx + 1], code, sizeof(code));
        dtcs.emplace_back(code, "Código OBD-II genérico");
    }
    return true;
}

bool ObdSession::readVin(char* vin_out, size_t vin_len) {
    ElmResponse r{};
    if (!elm_.sendObdHex("0902", r, 10000) || r.no_data) {
        return false;
    }
    uint8_t vin_bytes[64];
    size_t vlen = 0;
    if (!parseObdPayload(r.payload, 0x09, 0x02, vin_bytes, sizeof(vin_bytes), vlen)) {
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