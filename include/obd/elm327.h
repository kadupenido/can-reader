#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>

using ElmWriteFn = std::function<void(const char* data, size_t len)>;
using ElmDrainRxFn = std::function<void()>;

struct ElmResponse {
    bool ok;
    bool no_data;
    char payload[256];
};

class Elm327 {
public:
    void setWriteCallback(ElmWriteFn fn);
    void setDrainRxCallback(ElmDrainRxFn fn);
    void onRxData(const uint8_t* data, size_t len);

    bool sendCommand(const char* cmd, ElmResponse& out, uint32_t timeout_ms = 3000);
    bool initialize(ElmResponse& version_out, char* protocol_out = nullptr, size_t protocol_len = 0);

    bool sendObdHex(const char* mode_pid, ElmResponse& out, uint32_t timeout_ms = 6000);

    void clearLockedEcuHeader();
    void setLockedEcuHeader(uint32_t header);
    uint32_t lockedEcuHeader() const;
    bool hasLockedEcuHeader() const;

private:
    bool waitForPrompt(ElmResponse& out, uint32_t timeout_ms);
    void appendRx(const char* s, size_t len);

    ElmWriteFn write_fn_;
    ElmDrainRxFn drain_rx_fn_;
    mutable std::mutex rx_mutex_;
    char rx_buf_[512];
    size_t rx_len_ = 0;
    uint32_t locked_ecu_header_ = 0;
};