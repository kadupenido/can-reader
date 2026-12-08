#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <mutex>

constexpr size_t kMaxPids = 128;
constexpr size_t kMaxDtcs = 16;
constexpr size_t kMaxBleDevices = 20;

enum class LinkState : uint8_t {
    Disconnected,
    Scanning,
    Connecting,
    InitializingElm,
    Ready,
    Error,
};

enum class PidSupport : uint8_t {
    Unknown,
    Supported,
    NoData,
};

struct BleDeviceInfo {
    char name[32];
    char address[18];
    int rssi;
    uint8_t addr_type;  // BLE_ADDR_PUBLIC ou BLE_ADDR_RANDOM
};

struct PidReading {
    uint8_t pid;
    PidSupport support;
    float value;
    char text[48];
};

struct DtcEntry {
    char code[8];
    char description[64];
};

struct AppSnapshot {
    LinkState link_state;
    char status_message[128];
    char adapter_name[32];
    char adapter_address[18];
    char vin[18];
    char elm_version[32];
    char obd_protocol[64];
    char last_obd_raw[96];
    bool ecu_responding;
    bool pid_discovery_fallback;
    bool sd_present;
    bool sd_logging;
    uint32_t ble_list_revision;
    std::vector<BleDeviceInfo> ble_devices;
    PidReading pids[kMaxPids];
    size_t pid_count;
    DtcEntry dtcs[kMaxDtcs];
    size_t dtc_count;
};

class AppState {
public:
    void setLinkState(LinkState s, const char* msg = nullptr);
    LinkState linkState() const;

    void setStatusMessage(const char* msg);
    void getStatusMessage(char* out, size_t len) const;

    void setAdapter(const char* name, const char* address);
    void getAdapter(char* name, size_t name_len, char* addr, size_t addr_len) const;

    void setVin(const char* vin);
    void setElmVersion(const char* ver);
    void setObdProtocol(const char* proto);
    void setLastObdRaw(const char* raw);
    void setEcuResponding(bool ok);
    void setPidDiscoveryFallback(bool fallback);

    void setBleDevices(const std::vector<BleDeviceInfo>& devices);
    void getBleDevices(std::vector<BleDeviceInfo>& out) const;

    void updatePid(size_t index, const PidReading& reading);
    void setPidCount(size_t count);
    size_t pidCount() const;
    void getPid(size_t index, PidReading& out) const;

    void setDtcs(const std::vector<DtcEntry>& dtcs);
    void getDtcs(std::vector<DtcEntry>& out) const;

    void setSdPresent(bool present);
    void setSdLogging(bool enabled);
    bool sdLogging() const;

    void snapshot(AppSnapshot& snap) const;

    std::mutex& mutex() { return mutex_; }

private:
    mutable std::mutex mutex_;
    LinkState link_state_ = LinkState::Disconnected;
    char status_message_[128] = "Desconectado";
    char adapter_name_[32] = {};
    char adapter_address_[18] = {};
    char vin_[18] = {};
    char elm_version_[32] = {};
    char obd_protocol_[64] = {};
    char last_obd_raw_[96] = {};
    bool ecu_responding_ = false;
    bool pid_discovery_fallback_ = false;
    bool sd_present_ = false;
    bool sd_logging_ = false;
    uint32_t ble_list_revision_ = 0;
    std::vector<BleDeviceInfo> ble_devices_;
    PidReading pids_[kMaxPids] = {};
    size_t pid_count_ = 0;
    std::vector<DtcEntry> dtcs_;
};

extern AppState g_app;