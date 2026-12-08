#pragma once

#include <cstdint>
#include <functional>
#include <string>

using BleRxCallback = std::function<void(const uint8_t* data, size_t len)>;

void obdBleInit();
void obdBleSetRxCallback(BleRxCallback cb);
void obdBleStartScan();
void obdBleStopScan();
void obdBleConnect(const char* address);
void obdBleDisconnect();
bool obdBleIsConnected();
bool obdBleWrite(const uint8_t* data, size_t len);

struct ObdBleCommand {
    enum Type : uint8_t {
        Scan,
        StopScan,
        Connect,
        Disconnect,
        ConnectLast,
    } type;
    char address[18];
};

void obdBlePostCommand(const ObdBleCommand& cmd);
void obdBleTaskSetup();
void obdBleTaskLoop();
void obdBleDrainRxQueue();