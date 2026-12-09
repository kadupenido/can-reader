#include "ble/obd_ble.h"
#include "app_state.h"
#include "obd/elm327.h"
#include "obd/session.h"
#include "obd/pid_table.h"
#include "storage/nvs_prefs.h"
#include "storage/sd_log.h"
#include "storage/app_log.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <queue>
#include <mutex>
#include <algorithm>
#include <cstring>

static BleRxCallback rx_cb;
static NimBLEClient* client = nullptr;
static NimBLERemoteCharacteristic* tx_char = nullptr;
static NimBLERemoteCharacteristic* rx_char = nullptr;
static bool connected = false;
static std::queue<ObdBleCommand> cmd_queue;
static std::mutex cmd_mutex;
static Elm327 elm;
static std::vector<uint8_t> active_pids;
static uint32_t last_dtc_ms = 0;
static uint32_t last_poll_ms = 0;
static size_t poll_index = 0;
static bool session_ready = false;

static constexpr size_t kBleRxRingCap = 1024;
static constexpr uint32_t kMinHeapIntForElm = 16384;
static constexpr uint32_t kMinDmaForElm = 4096;

static uint8_t ble_rx_ring[kBleRxRingCap];
static volatile size_t ble_rx_head = 0;
static volatile size_t ble_rx_tail = 0;

static const NimBLEUUID kSvcFfe0("0000ffe0-0000-1000-8000-00805f9b34fb");
static const NimBLEUUID kChrFfe1("0000ffe1-0000-1000-8000-00805f9b34fb");
static const NimBLEUUID kSvcFff0("0000fff0-0000-1000-8000-00805f9b34fb");
static const NimBLEUUID kChrFff1("0000fff1-0000-1000-8000-00805f9b34fb");
static const NimBLEUUID kChrFff2("0000fff2-0000-1000-8000-00805f9b34fb");
static const NimBLEUUID kSvcNus("6e400001-b5a3-f393-e0a9-e50e24dcca9e");
static const NimBLEUUID kChrNusTx("6e400002-b5a3-f393-e0a9-e50e24dcca9e");
static const NimBLEUUID kChrNusRx("6e400003-b5a3-f393-e0a9-e50e24dcca9e");

enum class GattProfile : uint8_t {
    None,
    Nus,
    Ffe0Mux,
    Fff0Mux,
    Fff0Split,
};

static GattProfile active_profile = GattProfile::None;

static bool nameLooksLikeObd(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    String n = name.c_str();
    n.toUpperCase();
    return n.indexOf("OBD") >= 0 || n.indexOf("ELM") >= 0 || n.indexOf("VGATE") >= 0 ||
           n.indexOf("VLINK") >= 0 || n.indexOf("V-LINK") >= 0 || n.indexOf("LINK") >= 0 ||
           n.indexOf("SCAN") >= 0 || n.indexOf("KONNWEI") >= 0 || n.indexOf("VEEPEAK") >= 0 ||
           n.indexOf("327") >= 0 || n.indexOf("IOS") >= 0;
}

static void formatDeviceName(const NimBLEAdvertisedDevice* dev, char* out, size_t out_len) {
    const std::string name = dev->getName();
    if (!name.empty()) {
        strncpy(out, name.c_str(), out_len - 1);
        out[out_len - 1] = '\0';
        return;
    }
    const std::string addr = dev->getAddress().toString();
    snprintf(out, out_len, "Sem nome (%s)", addr.c_str());
}

static int obdLikelihood(const char* name) {
    if (nameLooksLikeObd(name)) {
        return 1000;
    }
    if (strncmp(name, "Sem nome", 8) == 0) {
        return 0;
    }
    return 100;
}

static void bleRxRingPush(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        const size_t next = (ble_rx_head + 1) % kBleRxRingCap;
        if (next == ble_rx_tail) {
            break;
        }
        ble_rx_ring[ble_rx_head] = data[i];
        ble_rx_head = next;
    }
}

void obdBleDrainRxQueue() {
    uint8_t chunk[128];
    while (ble_rx_tail != ble_rx_head) {
        size_t n = 0;
        while (ble_rx_tail != ble_rx_head && n < sizeof(chunk)) {
            chunk[n++] = ble_rx_ring[ble_rx_tail];
            ble_rx_tail = (ble_rx_tail + 1) % kBleRxRingCap;
        }
        if (n > 0) {
            elm.onRxData(chunk, n);
        }
    }
}

static void notifyCb(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
    if (rx_cb) {
        rx_cb(data, len);
    }
    bleRxRingPush(data, len);
}

static bool charCanWrite(NimBLERemoteCharacteristic* chr) {
    return chr && (chr->canWrite() || chr->canWriteNoResponse());
}

static bool writeCharacteristic(NimBLERemoteCharacteristic* chr, const uint8_t* data, size_t len) {
    if (!chr) {
        return false;
    }
    return chr->writeValue(data, len, chr->canWrite());
}

static bool subscribeRx(NimBLERemoteCharacteristic* chr) {
    if (!chr) {
        return false;
    }
    if (chr->canNotify() && chr->subscribe(true, notifyCb, true)) {
        return true;
    }
    if (chr->canIndicate() && chr->subscribe(false, notifyCb, true)) {
        return true;
    }
    return false;
}

static void clearGattChars() {
    tx_char = nullptr;
    rx_char = nullptr;
}

static const char* profileLabel(GattProfile profile) {
    switch (profile) {
    case GattProfile::Nus:
        return "NUS";
    case GattProfile::Ffe0Mux:
        return "FFE0";
    case GattProfile::Fff0Mux:
        return "FFF0";
    case GattProfile::Fff0Split:
        return "FFF0/FFF1+FFF2";
    default:
        return "?";
    }
}

static bool bindProfile(NimBLERemoteService* svc, GattProfile profile) {
    if (!svc) {
        return false;
    }
    clearGattChars();
    switch (profile) {
    case GattProfile::Nus:
        tx_char = svc->getCharacteristic(kChrNusTx);
        rx_char = svc->getCharacteristic(kChrNusRx);
        break;
    case GattProfile::Ffe0Mux:
        rx_char = svc->getCharacteristic(kChrFfe1);
        tx_char = rx_char;
        break;
    case GattProfile::Fff0Mux:
        rx_char = svc->getCharacteristic(kChrFff1);
        tx_char = rx_char;
        break;
    case GattProfile::Fff0Split:
        rx_char = svc->getCharacteristic(kChrFff1);
        tx_char = svc->getCharacteristic(kChrFff2);
        break;
    default:
        return false;
    }
    if (!subscribeRx(rx_char)) {
        return false;
    }
    if (!charCanWrite(tx_char)) {
        return false;
    }
    active_profile = profile;
    APP_LOG_I("ble", "GATT ativo: %s", profileLabel(profile));
    return true;
}

static bool discoverGattProfile(char* err, size_t err_len) {
    active_profile = GattProfile::None;
    clearGattChars();

    NimBLERemoteService* svc = client->getService(kSvcNus);
    if (svc && bindProfile(svc, GattProfile::Nus)) {
        return true;
    }
    clearGattChars();

    svc = client->getService(kSvcFfe0);
    if (svc && bindProfile(svc, GattProfile::Ffe0Mux)) {
        return true;
    }
    clearGattChars();

    svc = client->getService(kSvcFff0);
    if (svc) {
        NimBLERemoteCharacteristic* c1 = svc->getCharacteristic(kChrFff1);
        NimBLERemoteCharacteristic* c2 = svc->getCharacteristic(kChrFff2);
        const bool prefer_split =
            c1 && c2 && (c1->canNotify() || c1->canIndicate()) &&
            (c2->canWrite() || c2->canWriteNoResponse());
        if (prefer_split && bindProfile(svc, GattProfile::Fff0Split)) {
            return true;
        }
        clearGattChars();
        const bool mux_ok = c1 && (c1->canNotify() || c1->canIndicate()) &&
                            (c1->canWrite() || c1->canWriteNoResponse());
        if (mux_ok && bindProfile(svc, GattProfile::Fff0Mux)) {
            return true;
        }
        clearGattChars();
        if (bindProfile(svc, GattProfile::Fff0Split)) {
            return true;
        }
        snprintf(err, err_len, "FFF0 sem UART (FFF1/FFF2)");
        return false;
    }

    snprintf(err, err_len, "Servico OBD ausente (NUS/FFE0/FFF0)");
    return false;
}

static void stopScanAndClearResults() {
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->stop();
    scan->clearResults();
}

static bool waitClientDisconnected(uint32_t timeout_ms) {
    const uint32_t start = millis();
    while (client && client->isConnected() && (millis() - start) < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return client == nullptr || !client->isConnected();
}

static void recreateBleClient() {
    session_ready = false;
    connected = false;
    clearGattChars();
    active_profile = GattProfile::None;
    if (client) {
        NimBLEDevice::deleteClient(client);
        client = nullptr;
    }
    client = NimBLEDevice::createClient();
}

static void prepareBleForConnect() {
    stopScanAndClearResults();
    if (client == nullptr) {
        client = NimBLEDevice::createClient();
        return;
    }
    if (client->isConnected()) {
        client->disconnect();
        if (!waitClientDisconnected(3000)) {
            APP_LOG_W("ble", "Client zumbi apos disconnect; recriando");
            recreateBleClient();
        }
    }
}

static void logConnectMemory(const char* phase) {
    const uint32_t heap_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const uint32_t dma = heap_caps_get_free_size(MALLOC_CAP_DMA);
    const UBaseType_t hwm = uxTaskGetStackHighWaterMark(nullptr);
    APP_LOG_I("ble", "%s heap_int=%u dma=%u obd_stack_free=%u", phase ? phase : "mem",
              static_cast<unsigned>(heap_int), static_cast<unsigned>(dma),
              static_cast<unsigned>(hwm * sizeof(StackType_t)));
}

static bool bleMemoryOkForElm(char* err, size_t err_len) {
    const uint32_t heap_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const uint32_t dma = heap_caps_get_free_size(MALLOC_CAP_DMA);
    if (heap_int >= kMinHeapIntForElm && dma >= kMinDmaForElm) {
        return true;
    }
    snprintf(err, err_len, "Memoria BLE baixa (int=%u dma=%u). Reinicie.",
             static_cast<unsigned>(heap_int), static_cast<unsigned>(dma));
    APP_LOG_E("ble", "%s", err);
    return false;
}

static bool connectAndDiscover(const char* address, uint8_t addr_type) {
    prepareBleForConnect();
    logConnectMemory("connect");
    g_app.setLinkState(LinkState::Connecting, "Conectando...");
    NimBLEAddress peer(std::string(address), addr_type);
    if (!client->connect(peer)) {
        const uint8_t alt = addr_type == BLE_ADDR_PUBLIC ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC;
        peer = NimBLEAddress(std::string(address), alt);
        if (!client->connect(peer)) {
            g_app.setLinkState(LinkState::Error, "Falha ao conectar BLE");
            APP_LOG_E("ble", "Falha ao conectar BLE addr=%s", address);
            recreateBleClient();
            return false;
        }
    }
    char gatt_err[96] = {};
    if (!discoverGattProfile(gatt_err, sizeof(gatt_err))) {
        const char* err_msg = gatt_err[0] ? gatt_err : "GATT OBD nao encontrado";
        g_app.setLinkState(LinkState::Error, err_msg);
        APP_LOG_E("ble", "%s", err_msg);
        client->disconnect();
        return false;
    }
    connected = true;
    session_ready = false;
    return true;
}

static void elmWrite(const char* data, size_t len) {
    writeCharacteristic(tx_char, reinterpret_cast<const uint8_t*>(data), len);
}

static void startObdSession(const char* name, const char* address) {
    ble_rx_head = 0;
    ble_rx_tail = 0;
    APP_LOG_I("obd", "Iniciando sessao OBD adaptador=%s", name ? name : "?");
    g_app.setLinkState(LinkState::InitializingElm, "Inicializando ELM327...");
    elm.setWriteCallback(elmWrite);
    elm.setDrainRxCallback(obdBleDrainRxQueue);

    char mem_err[96] = {};
    logConnectMemory("pre-elm");
    if (!bleMemoryOkForElm(mem_err, sizeof(mem_err))) {
        g_app.setLinkState(LinkState::Error, mem_err);
        return;
    }

    ElmResponse ver{};
    char protocol[64] = {};
    APP_LOG_I("elm", "initialize inicio");
    if (!elm.initialize(ver, protocol, sizeof(protocol))) {
        g_app.setLinkState(LinkState::Error, "ELM327 nao respondeu");
        APP_LOG_E("elm", "ELM327 nao respondeu");
        return;
    }
    APP_LOG_I("elm", "initialize concluido");
    g_app.setAdapter(name, address);
    g_app.setElmVersion(ver.payload);
    g_app.setObdProtocol(protocol);
    nvsSaveLastAdapter(name, address);

    g_app.setStatusMessage("Descobrindo PIDs suportados...");
    APP_LOG_I("obd", "Descoberta de PIDs (bitmap)");
    ObdSession session(elm);
    std::vector<uint8_t> pids;
    bool used_fallback = false;
    if (!session.discoverSupportedPids(pids, &used_fallback)) {
        g_app.setLinkState(LinkState::Error, "Nenhum PID suportado");
        APP_LOG_E("obd", "Nenhum PID suportado");
        return;
    }
    g_app.setPidDiscoveryFallback(used_fallback);
    if (pids.size() > kMaxPids) {
        pids.resize(kMaxPids);
    }
    active_pids = pids;
    g_app.setPidCount(active_pids.size());
    for (size_t i = 0; i < active_pids.size(); i++) {
        PidReading pr{};
        pr.pid = active_pids[i];
        pr.support = PidSupport::Unknown;
        snprintf(pr.text, sizeof(pr.text), "--");
        g_app.updatePid(i, pr);
    }

    g_app.setStatusMessage("Lendo VIN e codigos de falha...");
    char vin[18] = {};
    if (session.readVin(vin, sizeof(vin))) {
        g_app.setVin(vin);
    }

    std::vector<std::pair<std::string, std::string>> dtcs;
    session.readDtcs(dtcs);
    std::vector<DtcEntry> out_dtcs;
    for (const auto& d : dtcs) {
        DtcEntry e{};
        strncpy(e.code, d.first.c_str(), sizeof(e.code) - 1);
        strncpy(e.description, d.second.c_str(), sizeof(e.description) - 1);
        out_dtcs.push_back(e);
    }
    g_app.setDtcs(out_dtcs);

    if (g_app.sdLogging()) {
        sdLogStartSession();
    }

    session_ready = true;
    const bool ecu_ok = session.probeEcu();
    g_app.setEcuResponding(ecu_ok);
    if (used_fallback) {
        g_app.setStatusMessage("Descoberta por lista padrao (bitmap falhou)");
        APP_LOG_W("obd", "Descoberta por lista padrao (bitmap falhou)");
    }
    if (ecu_ok) {
        g_app.setLinkState(LinkState::Ready, "Conectado e lendo dados");
    } else {
        g_app.setLinkState(LinkState::Ready,
                            "Adaptador OK\nECU sem resposta (ignicao ligada?)");
    }
}

static void pollObd() {
    if (!session_ready || active_pids.empty()) {
        return;
    }
    const uint32_t now = millis();
    if (now - last_poll_ms < 120) {
        return;
    }
    last_poll_ms = now;

    ObdSession session(elm);
    const uint8_t pid = active_pids[poll_index % active_pids.size()];
    poll_index++;

    uint8_t data[8];
    size_t dlen = 0;
    char raw[96];
    PidReading pr{};
    pr.pid = pid;
    if (session.readPid(pid, data, sizeof(data), dlen, raw, sizeof(raw))) {
        pr.support = PidSupport::Supported;
        g_app.setLastObdRaw(raw);
        pidDecode(pid, data, dlen, pr.value, pr.text, sizeof(pr.text));
        if (g_app.sdLogging() && pidMetaIsLoggable(pid)) {
            const PidMeta* meta = pidMetaFor(pid);
            sdLogRow(now, pid, meta ? meta->name_pt : "PID", pr.value,
                     (meta && meta->unit[0]) ? meta->unit : "", pr.text);
        }
    } else {
        pr.support = PidSupport::NoData;
        snprintf(pr.text, sizeof(pr.text), "s/ dado");
    }

    for (size_t i = 0; i < g_app.pidCount(); i++) {
        PidReading cur{};
        g_app.getPid(i, cur);
        if (cur.pid == pid) {
            g_app.updatePid(i, pr);
            break;
        }
    }

    if (now - last_dtc_ms > 15000) {
        last_dtc_ms = now;
        std::vector<std::pair<std::string, std::string>> dtcs;
        session.readDtcs(dtcs);
        std::vector<DtcEntry> out_dtcs;
        for (const auto& d : dtcs) {
            DtcEntry e{};
            strncpy(e.code, d.first.c_str(), sizeof(e.code) - 1);
            strncpy(e.description, d.second.c_str(), sizeof(e.description) - 1);
            out_dtcs.push_back(e);
        }
        g_app.setDtcs(out_dtcs);
    }
}

void obdBleInit() {
    NimBLEDevice::init("CAN-Reader");
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
    client = NimBLEDevice::createClient();
    elm.setWriteCallback(elmWrite);
    elm.setDrainRxCallback(obdBleDrainRxQueue);
}

void obdBleSetRxCallback(BleRxCallback cb) {
    rx_cb = std::move(cb);
}

void obdBleStartScan() {
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->stop();
    scan->clearResults();
    g_app.setBleDevices({});
    g_app.setLinkState(LinkState::Scanning, "Buscando BLE (~10 s)...\nDesligue o BT no celular");
    std::vector<BleDeviceInfo> found;
    scan->setActiveScan(true);
    scan->setInterval(45);
    scan->setWindow(30);
    scan->setDuplicateFilter(0);
    scan->setMaxResults(0x40);

    const NimBLEScanResults results = scan->getResults(10000, false);
    APP_LOG_I("ble", "Scan: %d dispositivos brutos", results.getCount());

    for (int i = 0; i < results.getCount(); i++) {
        const NimBLEAdvertisedDevice* dev = results.getDevice(i);
        BleDeviceInfo info{};
        formatDeviceName(dev, info.name, sizeof(info.name));
        strncpy(info.address, dev->getAddress().toString().c_str(), sizeof(info.address) - 1);
        info.rssi = dev->getRSSI();
        info.addr_type = dev->getAddress().getType();
        found.push_back(info);
    }

    struct ScoredDevice {
        BleDeviceInfo info;
        int score;
    };
    std::vector<ScoredDevice> scored;
    scored.reserve(found.size());
    for (size_t i = 0; i < found.size(); i++) {
        const NimBLEAdvertisedDevice* dev = results.getDevice(static_cast<int>(i));
        int bonus = 0;
        if (dev) {
            if (dev->isAdvertisingService(kSvcFff0) || dev->isAdvertisingService(kSvcFfe0) ||
                dev->isAdvertisingService(kSvcNus)) {
                bonus = 500;
            }
        }
        scored.push_back({found[i], obdLikelihood(found[i].name) + found[i].rssi + bonus});
    }
    std::sort(scored.begin(), scored.end(),
              [](const ScoredDevice& a, const ScoredDevice& b) { return a.score > b.score; });
    found.clear();
    for (const auto& s : scored) {
        found.push_back(s.info);
    }
    if (found.size() > kMaxBleDevices) {
        found.resize(kMaxBleDevices);
    }

    g_app.setBleDevices(found);
    if (found.empty()) {
        g_app.setLinkState(LinkState::Disconnected,
                            "Nenhum BLE encontrado.\nAdaptador e BLE (nao BT classico)?");
    } else {
        g_app.setLinkState(LinkState::Disconnected, "Toque no adaptador na lista");
    }
    scan->clearResults();
}

void obdBleStopScan() {
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->stop();
    scan->clearResults();
}

void obdBleConnect(const char* address) {
    std::vector<BleDeviceInfo> devices;
    g_app.getBleDevices(devices);
    const char* name = "";
    uint8_t addr_type = BLE_ADDR_PUBLIC;
    for (const auto& d : devices) {
        if (strcmp(d.address, address) == 0) {
            name = d.name;
            addr_type = d.addr_type;
            break;
        }
    }
    if (connectAndDiscover(address, addr_type)) {
        startObdSession(name, address);
    }
}

void obdBleDisconnect() {
    session_ready = false;
    APP_LOG_I("ble", "Desconectado");
    sdLogEndSession();
    if (client && client->isConnected()) {
        client->disconnect();
    }
    connected = false;
    active_profile = GattProfile::None;
    clearGattChars();
    g_app.setLinkState(LinkState::Disconnected, "Desconectado");
}

bool obdBleIsConnected() {
    return connected && client && client->isConnected();
}

bool obdBleWrite(const uint8_t* data, size_t len) {
    if (!tx_char) {
        return false;
    }
    return writeCharacteristic(tx_char, data, len);
}

void obdBlePostCommand(const ObdBleCommand& cmd) {
    std::lock_guard lock(cmd_mutex);
    cmd_queue.push(cmd);
}

void obdBleTaskSetup() {
    vTaskDelay(pdMS_TO_TICKS(300));
    obdBleInit();
}

void obdBleTaskLoop() {
    if (connected) {
        obdBleDrainRxQueue();
    }
    while (true) {
        ObdBleCommand cmd{};
        {
            std::lock_guard lock(cmd_mutex);
            if (cmd_queue.empty()) {
                break;
            }
            cmd = cmd_queue.front();
            cmd_queue.pop();
        }
        switch (cmd.type) {
        case ObdBleCommand::Scan:
            obdBleStartScan();
            break;
        case ObdBleCommand::StopScan:
            obdBleStopScan();
            break;
        case ObdBleCommand::Connect:
            obdBleConnect(cmd.address);
            break;
        case ObdBleCommand::Disconnect:
            obdBleDisconnect();
            break;
        case ObdBleCommand::ConnectLast: {
            SavedAdapter a = nvsLoadLastAdapter();
            if (a.valid) {
                if (connectAndDiscover(a.address, BLE_ADDR_PUBLIC)) {
                    startObdSession(a.name, a.address);
                }
            } else {
                g_app.setStatusMessage("Nenhum adaptador salvo");
            }
            break;
        }
        }
    }
    if (obdBleIsConnected()) {
        pollObd();
    }
}