#pragma once

#include "obd/elm327.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

class ObdSession {
public:
    explicit ObdSession(Elm327& elm);

    bool discoverSupportedPids(std::vector<uint8_t>& out_pids, bool* used_fallback = nullptr);
    bool readPid(uint8_t pid, uint8_t* data_out, size_t max_out, size_t& len_out,
                 char* raw_out = nullptr, size_t raw_len = 0);
    bool readDtcs(std::vector<std::pair<std::string, std::string>>& dtcs);
    bool readVin(char* vin_out, size_t vin_len);
    bool probeEcu();

private:
    void lockEcuFromPayload(const char* payload, uint8_t mode, uint8_t pid);
    bool parseObdPayload(const char* payload, uint8_t expected_mode, uint8_t expected_pid,
                         uint8_t* data_out, size_t max_out, size_t& len_out);

    Elm327& elm_;
};