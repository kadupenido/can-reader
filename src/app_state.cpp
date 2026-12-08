#include "app_state.h"
#include <cstring>

AppState g_app;

void AppState::setLinkState(LinkState s, const char* msg) {
    std::lock_guard lock(mutex_);
    link_state_ = s;
    if (msg) {
        strncpy(status_message_, msg, sizeof(status_message_) - 1);
        status_message_[sizeof(status_message_) - 1] = '\0';
    }
}

LinkState AppState::linkState() const {
    std::lock_guard lock(mutex_);
    return link_state_;
}

void AppState::setStatusMessage(const char* msg) {
    std::lock_guard lock(mutex_);
    strncpy(status_message_, msg, sizeof(status_message_) - 1);
    status_message_[sizeof(status_message_) - 1] = '\0';
}

void AppState::getStatusMessage(char* out, size_t len) const {
    std::lock_guard lock(mutex_);
    strncpy(out, status_message_, len - 1);
    out[len - 1] = '\0';
}

void AppState::setAdapter(const char* name, const char* address) {
    std::lock_guard lock(mutex_);
    strncpy(adapter_name_, name ? name : "", sizeof(adapter_name_) - 1);
    strncpy(adapter_address_, address ? address : "", sizeof(adapter_address_) - 1);
}

void AppState::getAdapter(char* name, size_t name_len, char* addr, size_t addr_len) const {
    std::lock_guard lock(mutex_);
    strncpy(name, adapter_name_, name_len - 1);
    name[name_len - 1] = '\0';
    strncpy(addr, adapter_address_, addr_len - 1);
    addr[addr_len - 1] = '\0';
}

void AppState::setVin(const char* vin) {
    std::lock_guard lock(mutex_);
    strncpy(vin_, vin ? vin : "", sizeof(vin_) - 1);
}

void AppState::setElmVersion(const char* ver) {
    std::lock_guard lock(mutex_);
    strncpy(elm_version_, ver ? ver : "", sizeof(elm_version_) - 1);
}

void AppState::setObdProtocol(const char* proto) {
    std::lock_guard lock(mutex_);
    strncpy(obd_protocol_, proto ? proto : "", sizeof(obd_protocol_) - 1);
}

void AppState::setLastObdRaw(const char* raw) {
    std::lock_guard lock(mutex_);
    strncpy(last_obd_raw_, raw ? raw : "", sizeof(last_obd_raw_) - 1);
}

void AppState::setEcuResponding(bool ok) {
    std::lock_guard lock(mutex_);
    ecu_responding_ = ok;
}

void AppState::setPidDiscoveryFallback(bool fallback) {
    std::lock_guard lock(mutex_);
    pid_discovery_fallback_ = fallback;
}

void AppState::setBleDevices(const std::vector<BleDeviceInfo>& devices) {
    std::lock_guard lock(mutex_);
    ble_devices_ = devices;
    ++ble_list_revision_;
}

void AppState::getBleDevices(std::vector<BleDeviceInfo>& out) const {
    std::lock_guard lock(mutex_);
    out = ble_devices_;
}

void AppState::updatePid(size_t index, const PidReading& reading) {
    std::lock_guard lock(mutex_);
    if (index < kMaxPids) {
        pids_[index] = reading;
    }
}

void AppState::setPidCount(size_t count) {
    std::lock_guard lock(mutex_);
    pid_count_ = count > kMaxPids ? kMaxPids : count;
}

size_t AppState::pidCount() const {
    std::lock_guard lock(mutex_);
    return pid_count_;
}

void AppState::getPid(size_t index, PidReading& out) const {
    std::lock_guard lock(mutex_);
    if (index < pid_count_) {
        out = pids_[index];
    }
}

void AppState::setDtcs(const std::vector<DtcEntry>& dtcs) {
    std::lock_guard lock(mutex_);
    dtcs_ = dtcs;
}

void AppState::getDtcs(std::vector<DtcEntry>& out) const {
    std::lock_guard lock(mutex_);
    out = dtcs_;
}

void AppState::setSdPresent(bool present) {
    std::lock_guard lock(mutex_);
    sd_present_ = present;
}

void AppState::setSdLogging(bool enabled) {
    std::lock_guard lock(mutex_);
    sd_logging_ = enabled;
}

bool AppState::sdLogging() const {
    std::lock_guard lock(mutex_);
    return sd_logging_;
}

void AppState::snapshot(AppSnapshot& snap) const {
    std::lock_guard lock(mutex_);
    snap.link_state = link_state_;
    strncpy(snap.status_message, status_message_, sizeof(snap.status_message));
    strncpy(snap.adapter_name, adapter_name_, sizeof(snap.adapter_name));
    strncpy(snap.adapter_address, adapter_address_, sizeof(snap.adapter_address));
    strncpy(snap.vin, vin_, sizeof(snap.vin));
    strncpy(snap.elm_version, elm_version_, sizeof(snap.elm_version));
    strncpy(snap.obd_protocol, obd_protocol_, sizeof(snap.obd_protocol));
    strncpy(snap.last_obd_raw, last_obd_raw_, sizeof(snap.last_obd_raw));
    snap.ecu_responding = ecu_responding_;
    snap.pid_discovery_fallback = pid_discovery_fallback_;
    snap.sd_present = sd_present_;
    snap.sd_logging = sd_logging_;
    snap.ble_list_revision = ble_list_revision_;
    snap.ble_devices = ble_devices_;
    snap.pid_count = pid_count_;
    memcpy(snap.pids, pids_, sizeof(PidReading) * pid_count_);
    snap.dtc_count = dtcs_.size() > kMaxDtcs ? kMaxDtcs : dtcs_.size();
    for (size_t i = 0; i < snap.dtc_count; i++) {
        snap.dtcs[i] = dtcs_[i];
    }
}