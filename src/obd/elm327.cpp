#include "obd/elm327.h"
#include "storage/app_log.h"
#include <Arduino.h>
#include <cstring>
#include <cstdio>

void Elm327::setWriteCallback(ElmWriteFn fn) {
    write_fn_ = std::move(fn);
}

void Elm327::setDrainRxCallback(ElmDrainRxFn fn) {
    drain_rx_fn_ = std::move(fn);
}

void Elm327::appendRx(const char* s, size_t len) {
    std::lock_guard lock(rx_mutex_);
    for (size_t i = 0; i < len && rx_len_ + 1 < sizeof(rx_buf_); i++) {
        rx_buf_[rx_len_++] = s[i];
    }
    rx_buf_[rx_len_] = '\0';
}

void Elm327::onRxData(const uint8_t* data, size_t len) {
    appendRx(reinterpret_cast<const char*>(data), len);
}

static void trimPayload(char* payload, size_t cap) {
    for (size_t i = 0; i < cap && payload[i]; i++) {
        if (payload[i] == '\r' || payload[i] == '>') {
            payload[i] = '\n';
        }
    }
}

void Elm327::clearLockedEcuHeader() {
    locked_ecu_header_ = 0;
}

void Elm327::setLockedEcuHeader(uint32_t header) {
    locked_ecu_header_ = header;
}

uint32_t Elm327::lockedEcuHeader() const {
    return locked_ecu_header_;
}

bool Elm327::hasLockedEcuHeader() const {
    return locked_ecu_header_ != 0;
}

bool Elm327::waitForPrompt(ElmResponse& out, uint32_t timeout_ms) {
    const uint32_t start = millis();
    while (millis() - start < timeout_ms) {
        if (drain_rx_fn_) {
            drain_rx_fn_();
        }
        bool has_prompt = false;
        {
            std::lock_guard lock(rx_mutex_);
            has_prompt = strchr(rx_buf_, '>') != nullptr;
            if (has_prompt) {
                strncpy(out.payload, rx_buf_, sizeof(out.payload) - 1);
                out.payload[sizeof(out.payload) - 1] = '\0';
                rx_len_ = 0;
                rx_buf_[0] = '\0';
            }
        }
        if (has_prompt) {
            trimPayload(out.payload, sizeof(out.payload));
            const char* upper = out.payload;
            out.no_data = strstr(upper, "NO DATA") != nullptr || strstr(upper, "UNABLE") != nullptr ||
                          strstr(upper, "STOPPED") != nullptr;
            out.ok = !out.no_data && strstr(upper, "ERROR") == nullptr;
            return true;
        }
        delay(5);
    }
    {
        std::lock_guard lock(rx_mutex_);
        rx_len_ = 0;
        rx_buf_[0] = '\0';
    }
    out.ok = false;
    out.no_data = false;
    out.payload[0] = '\0';
    return false;
}

bool Elm327::sendCommand(const char* cmd, ElmResponse& out, uint32_t timeout_ms) {
    if (!write_fn_) {
        return false;
    }
    {
        std::lock_guard lock(rx_mutex_);
        rx_len_ = 0;
        rx_buf_[0] = '\0';
    }
    char line[64];
    snprintf(line, sizeof(line), "%s\r", cmd);
    write_fn_(line, strlen(line));
    delay(35);
    if (drain_rx_fn_) {
        drain_rx_fn_();
    }
    return waitForPrompt(out, timeout_ms);
}

bool Elm327::initialize(ElmResponse& version_out, char* protocol_out, size_t protocol_len) {
    clearLockedEcuHeader();
    ElmResponse r{};
    const char* init_cmds[] = {"ATZ", "ATE0", "ATL0", "ATH1", "ATSP0", "ATST64", "ATCAF1"};
    for (const char* cmd : init_cmds) {
        const uint32_t t = (cmd[2] == 'Z') ? 5000 : 2500;
        APP_LOG_I("elm", "init enviando %s", cmd);
        if (!sendCommand(cmd, r, t)) {
            APP_LOG_E("elm", "Timeout no init: %s", cmd);
            return false;
        }
        APP_LOG_I("elm", "init ok %s", cmd);
        delay(150);
    }

    APP_LOG_I("elm", "init enviando ATI");
    if (!sendCommand("ATI", version_out, 3000)) {
        APP_LOG_E("elm", "Timeout em ATI");
        return false;
    }
    APP_LOG_I("elm", "init ok ATI");

    if (protocol_out && protocol_len > 0) {
        protocol_out[0] = '\0';
        ElmResponse dp{};
        if (sendCommand("ATDP", dp, 3000) && dp.ok) {
            strncpy(protocol_out, dp.payload, protocol_len - 1);
            protocol_out[protocol_len - 1] = '\0';
        }
        ElmResponse dpn{};
        if (sendCommand("ATDPN", dpn, 2000) && dpn.ok) {
            const size_t used = strlen(protocol_out);
            if (used + 4 < protocol_len) {
                snprintf(protocol_out + used, protocol_len - used, " (#%s)", dpn.payload);
            }
        }
    }

    ElmResponse probe{};
    if (!sendCommand("0100", probe, 8000) || probe.no_data) {
        if (!sendCommand("ATSP6", r, 2000)) {
            APP_LOG_W("elm", "Falha ATSP6 apos 0100 sem dado");
            return false;
        }
        delay(200);
        sendCommand("0100", probe, 8000);
    }

#ifdef OBD_DEBUG
    Serial.printf("ELM 0100: %s\n", probe.payload);
#endif
    return true;
}

bool Elm327::sendObdHex(const char* mode_pid, ElmResponse& out, uint32_t timeout_ms) {
    return sendCommand(mode_pid, out, timeout_ms > 0 ? timeout_ms : 6000);
}