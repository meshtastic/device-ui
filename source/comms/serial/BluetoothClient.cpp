#if defined(STANDALONE_UI)

#include "comms/BluetoothClient.h"

#if defined(ARCH_ESP32)

#include "comms/MeshEnvelope.h"
#include "util/ILog.h"
#include <cstdlib>
#include <cstring>

// GATT table of the firmware server, see src/BluetoothCommon.h
static const char *MESH_SERVICE_UUID = "6ba1b218-15a8-461f-9fa8-5dcae273eafd";
static const char *TORADIO_UUID = "f75c76d2-129e-4dad-a1dd-7866124401e7";
static const char *FROMRADIO_UUID = "2c55e69e-4993-11ed-b878-0242ac120002";
static const char *FROMNUM_UUID = "ed9da18c-a800-4f66-a670-aa7547e34453";

static std::string bleDisplayName(const char *name)
{
    std::string label = name ? name : "";
    for (char &c : label) {
        if (c == '\n' || c == '\r')
            c = ' ';
    }
    return label;
}

static const uint32_t SCAN_CHUNK_MS = 500;
static const int DISCOVERY_CHUNKS = 6;
static const uint32_t CONNECT_TIMEOUT_MS = 8000;
static const uint32_t POLL_MS = 50;
static const uint32_t RETRY_MS = 5000;
static const uint32_t RETRY_FAIL_MS = 30000;
static const uint8_t MAX_CONSECUTIVE_FAILS = 3;
static const size_t RX_LIMIT = 8192;
static const size_t TX_LIMIT = 32;

// --- transport-agnostic machinery (shared by both BLE APIs) ---

BluetoothClient::BluetoothClient(void) : SerialClient("ble") {}

BluetoothClient::~BluetoothClient()
{
    m_shutdown = true;
    m_scan.cancel();
    m_scan.waitForEnd();
    while (m_taskHandle != nullptr && !m_taskDone)
        vTaskDelay(pdMS_TO_TICKS(10));
    stop_stack();
}

void BluetoothClient::init(void)
{
    SerialClient::init();

    if (m_taskHandle != nullptr)
        return;
    start_stack();
    xTaskCreate(task_entry, "blelink", 8192, this, 1, &m_taskHandle);
}

void BluetoothClient::setDeviceName(const std::string &name)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_name = name;
}

void BluetoothClient::setPasskey(uint32_t passkey)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_passkey = passkey;
}

bool BluetoothClient::connect(void)
{
    m_retryAt = 0;
    m_consecutiveFails = 0;
    m_want = true;
    phase(eConnecting, "connecting");
    return true;
}

bool BluetoothClient::disconnect(void)
{
    m_want = false;
    return SerialClient::disconnect();
}

bool BluetoothClient::isConnected(void)
{
    return m_linkUp;
}

bool BluetoothClient::send(const uint8_t *buf, size_t len)
{
    if (len < MT_HEADER_SIZE + 1 || buf[0] != 0x94 || buf[1] != 0xC3) {
        ILOG_WARN("BLE send: bad envelope header");
        return false;
    }
    size_t flen = ((size_t)buf[2] << 8) | buf[3];
    if (len < MT_HEADER_SIZE + flen)
        return false;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_tx.size() >= TX_LIMIT) {
        ILOG_WARN("BLE send: tx queue full, dropping %d bytes", flen);
        return false;
    }
    m_tx.emplace_back(buf + MT_HEADER_SIZE, buf + MT_HEADER_SIZE + flen);
    return true;
}

size_t BluetoothClient::receive(uint8_t *buf, size_t space_left)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (space_left == 0) {
        // The base buffer filled up mid-frame: the frame is larger than
        // PB_BUFSIZE and can never validate. Drop it whole; frame boundaries
        // in the ring keep the stream in sync for the next packet.
        if (!m_rx.empty() && m_rxPartial > 0) {
            ILOG_WARN("BLE receive: fromRadio frame too large (%d), dropped", (int)m_rx.front().size());
            m_rx.pop_front();
            m_rxPartial = 0;
            pb_size = 0;
        }
        return 0;
    }

    size_t copied = 0;
    while (space_left > 0 && !m_rx.empty()) {
        const std::vector<uint8_t> &frame = m_rx.front();
        size_t remaining = frame.size() - m_rxPartial;
        size_t n = remaining < space_left ? remaining : space_left;
        memcpy(buf + copied, frame.data() + m_rxPartial, n);
        copied += n;
        m_rxPartial += n;
        space_left -= n;
        if (m_rxPartial == frame.size()) {
            m_rx.pop_front();
            m_rxPartial = 0;
        }
    }
    return copied;
}

void BluetoothClient::push_rx(std::vector<uint8_t> &&frame)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (frame.size() > PB_BUFSIZE + MT_HEADER_SIZE) {
        ILOG_WARN("BLE rx frame too large (%d), dropped", (int)frame.size());
        return;
    }
    size_t total = 0;
    for (const auto &f : m_rx)
        total += f.size();
    if (total + frame.size() > RX_LIMIT) {
        ILOG_WARN("BLE rx ring full, dropping %d bytes", (int)frame.size());
        return;
    }
    m_rx.push_back(std::move(frame));
}

void BluetoothClient::task_entry(void *arg)
{
    static_cast<BluetoothClient *>(arg)->worker_loop();
}

void BluetoothClient::phase(ConnectionStatus status, const char *detail)
{
    if (m_lastPhase != detail) {
        m_lastPhase = detail;
        ILOG_INFO("BLE state: %s", detail);
    }
    setConnectionStatus(status, detail);
}

void BluetoothClient::worker_loop(void)
{
    while (!m_shutdown) {
        if (m_sleeping) {
            if (m_linkUp)
                teardown_link(false);
            m_workerIdle = true;
            ILOG_INFO("BLE worker parked");
            while (m_sleeping && !m_shutdown)
                vTaskDelay(pdMS_TO_TICKS(20));
            m_workerIdle = false;
            continue;
        }
        if (!m_want) {
            if (m_linkUp)
                teardown_link(false);
            phase(eDisconnected, "disconnected");
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (!m_linkUp) {
            if ((int32_t)(millis() - m_retryAt) >= 0)
                attempt_link();
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        serve_link();
        if (m_linkUp)
            teardown_link(m_want && !m_shutdown && !m_sleeping);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (m_linkUp)
        teardown_link(false);
    m_taskDone = true;
    vTaskDelete(nullptr);
}

bool BluetoothClient::sleep(int16_t pin)
{
    if (!m_allowLightSleep.load())
        return false;

    ILOG_INFO("BLE sleep request: parking worker");
    m_sleeping = true;
    m_scan.cancel();
    const auto ready = [this] {
        if (!m_workerIdle || m_scan.running())
            return false;
#ifndef HAVE_BLE_CLIENT
        // Classic disconnect() only requests GAP termination.
        if (m_client && m_client->isConnected())
            return false;
#endif
        return true;
    };
    uint32_t deadline = millis() + 1500;
    while (!ready() && (int32_t)(millis() - deadline) < 0)
        vTaskDelay(pdMS_TO_TICKS(20));
    if (!ready()) {
        ILOG_WARN("BLE still busy, deferring light sleep");
        m_sleeping = false;
        return false;
    }

    // the BLE controller does not survive light sleep - tear it down and restart below
    stop_stack();
    bool wokeByPin = SerialClient::sleep(pin);
    start_stack();

    m_retryAt = 0;
    m_consecutiveFails = 0;
    m_sleeping = false;
    ILOG_INFO("BLE resumed after light sleep (wakeByPin=%d), reconnecting", wokeByPin);
    return wokeByPin;
}

// --- IConfigurableParams ---

const std::vector<ParamSpec> &BluetoothClient::paramSpec(void) const
{
    static const std::vector<ParamSpec> specs = {
        {"bt.name", "Device", ParamType::list, false, ""},
        {"bt.passkey", "Passkey", ParamType::integer, false, "123456"},
        {"bt.sleep", "Sleep", ParamType::list, false, "False", 0, "False\nTrue"},
    };
    return specs;
}

bool BluetoothClient::setParams(const NVL &params)
{
    for (const auto &p : params) {
        if (p.first != "bt.passkey" || p.second.empty())
            continue;
        if (p.second.find_first_not_of("0123456789") != std::string::npos)
            return false;
        char *end = nullptr;
        long passkey = strtol(p.second.c_str(), &end, 10);
        if (*end != '\0' || passkey < 0 || passkey > 999999)
            return false;
    }

    for (const auto &p : params) {
        if (p.first == "bt.sleep" && p.second != "True" && p.second != "False")
            return false;
    }

    for (const auto &p : params) {
        if (p.first == "bt.name") {
            setDeviceName(p.second);
        } else if (p.first == "bt.passkey") {
            if (p.second.empty())
                continue;
            unsigned long passkey = strtoul(p.second.c_str(), nullptr, 10);
            if (passkey <= 999999)
                setPasskey((uint32_t)passkey);
        } else if (p.first == "bt.sleep") {
            m_allowLightSleep = p.second == "True";
        }
    }
    return true;
}

NVL BluetoothClient::getParams(void) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return {{"bt.name", m_name},
            {"bt.passkey", std::to_string(m_passkey)},
            {"bt.sleep", m_allowLightSleep.load() ? "True" : "False"}};
}

bool BluetoothClient::scanSupported(void)
{
    return true;
}

bool BluetoothClient::startScan(void)
{
    start_stack();
    return m_scan.start([this](std::vector<ScanResult> &results, const std::atomic<bool> &cancel) { scanJob(results, cancel); });
}

bool BluetoothClient::scanRunning(void)
{
    return m_scan.running();
}

std::vector<ScanResult> BluetoothClient::scanResults(void)
{
    return m_scan.takeResults();
}

void BluetoothClient::cancelScan(void)
{
    m_scan.cancel();
}

#ifdef HAVE_BLE_CLIENT

// ============================================================================
// arduino-esp32 >= 4.0 unified BLE API (BLE.h)
// ============================================================================

void BluetoothClient::start_stack(void)
{
    if (BLE.isInitialized())
        return;
    if (!BLE.begin("device-ui")) {
        ILOG_ERROR("BLE stack init failed");
        phase(eError, "BLE init failed");
        return;
    }
    ILOG_INFO("BLE stack started");
    BLE.setPower(9);

    BLESecurity security = BLE.getSecurity();
    security.setAuthenticationMode(true, true, true);
    security.setIOCapability(BLEIOCapability::KeyboardOnly);
    security.onPassKeyRequest([this](const BLEConnInfo &) {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_passkey;
    });

    BLEScan scan = BLE.getScan();
    scan.setActiveScan(true);
    scan.setInterval(100);
    scan.setWindow(99);
}

void BluetoothClient::stop_stack(void)
{
    if (BLE.isInitialized()) {
        BLE.end();
        ILOG_INFO("BLE stack stopped");
    }
}

void BluetoothClient::attempt_link(void)
{
    std::string name;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        name = m_name;
    }

    phase(eConnecting, "scanning");
    BLEScan::Results results = BLE.getScan().startBlocking(SCAN_CHUNK_MS);
    const BLEAdvertisedDevice *match = nullptr;
    for (const BLEAdvertisedDevice &d : results) {
        String dn = d.getName();
        bool hit = name.empty() ? dn.startsWith("Meshtastic_") : dn.equals(name.c_str());
        if (hit) {
            match = &d;
            break;
        }
    }
    if (!match) {
        m_retryAt = millis() + SCAN_CHUNK_MS;
        return;
    }

    BLEAdvertisedDevice dev = *match;
    ILOG_INFO("BLE peer %s %s found", dev.getName().c_str(), dev.getAddress().toString().c_str());

    phase(eConnecting, "connecting");
    BLEClient client = BLE.createClient();
    if (!client) {
        m_retryAt = millis() + RETRY_MS;
        return;
    }
    m_dropReason = -1;
    client.onDisconnect([this](BLEClient &, const BLEConnInfo &, uint8_t reason) { m_dropReason = (int)reason; });

    bool paired = false;
    if (!client.connect(dev, CONNECT_TIMEOUT_MS)) {
        ILOG_WARN("BLE connect failed");
    } else {
        phase(eConnecting, "pairing");
        BLE.getSecurity().setStaticPassKey([this]() {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_passkey;
        }());
        if (!client.secureConnection()) {
            ILOG_WARN("BLE pairing failed");
        } else {
            paired = true;
        }
    }

    if (paired && client.discoverServices()) {
        BLERemoteService svc = client.getService(BLEUUID(MESH_SERVICE_UUID));
        if (svc) {
            m_toRadio = svc.getCharacteristic(BLEUUID(TORADIO_UUID));
            m_fromRadio = svc.getCharacteristic(BLEUUID(FROMRADIO_UUID));
            m_fromNum = svc.getCharacteristic(BLEUUID(FROMNUM_UUID));
        }
        if (!m_toRadio || !m_fromRadio) {
            ILOG_WARN("BLE PhoneAPI characteristics not found");
            paired = false;
        }
    } else if (paired) {
        ILOG_WARN("BLE service discovery failed");
        paired = false;
    }

    if (paired) {
        if (m_fromNum) {
            m_fromNum.subscribe(BLESubscription::Notify, [this](BLERemoteCharacteristic &, const uint8_t *, size_t,
                                                                BLESubscription) { m_doorbell = true; });
        }
        m_client = client;
        m_linkUp = true;
        m_consecutiveFails = 0;
        ILOG_INFO("BLE GATT ready: mtu=%d fromNum=%s", client.getMTU(), m_fromNum ? "subscribed" : "unavailable");
        phase(eConnected, "connected");
        return;
    }

    if (client.isConnected())
        client.disconnect();
    m_toRadio = BLERemoteCharacteristic();
    m_fromRadio = BLERemoteCharacteristic();
    m_fromNum = BLERemoteCharacteristic();

    m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
    m_retryAt = millis() + (m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS);
    phase(eConnecting, "connecting");
}

void BluetoothClient::serve_link(void)
{
    uint32_t lastPoll = 0;
    uint8_t rbuf[517];

    while (!m_shutdown && !m_sleeping && m_want && m_linkUp && m_client.isConnected()) {
        if (m_doorbell.exchange(false) || millis() - lastPoll >= POLL_MS) {
            lastPoll = millis();
            for (int i = 0; i < 16; i++) {
                size_t n = m_fromRadio.readValue(rbuf, sizeof(rbuf));
                if (n == 0)
                    break;
                std::vector<uint8_t> frame;
                frame.reserve(MT_HEADER_SIZE + n);
                frame.push_back(0x94);
                frame.push_back(0xC3);
                frame.push_back((uint8_t)(n >> 8));
                frame.push_back((uint8_t)(n & 0xFF));
                frame.insert(frame.end(), rbuf, rbuf + n);
                push_rx(std::move(frame));
            }
        }

        std::vector<uint8_t> tx;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_tx.empty()) {
                tx = std::move(m_tx.front());
                m_tx.pop_front();
            }
        }
        if (!tx.empty()) {
            BTStatus st = m_toRadio.writeValue(tx.data(), tx.size(), true);
            if (!st)
                ILOG_WARN("BLE toRadio write failed (%s)", st.toString());
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void BluetoothClient::teardown_link(bool wanted)
{
    m_doorbell = false;
    if (m_client) {
        if (m_client.isConnected())
            m_client.disconnect();
        m_client.resetCallbacks();
        m_client = BLEClient();
    }
    m_toRadio = BLERemoteCharacteristic();
    m_fromRadio = BLERemoteCharacteristic();
    m_fromNum = BLERemoteCharacteristic();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_rx.clear();
        m_tx.clear();
        m_rxPartial = 0;
    }
    m_linkUp = false;

    int reason = m_dropReason.exchange(-1);
    ILOG_INFO("BLE link down (reason %d)", reason);

    if (wanted) {
        m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
        m_retryAt = millis() + (m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS);
        phase(eConnecting, "reconnecting");
    } else {
        m_consecutiveFails = 0;
        m_retryAt = 0;
        phase(eDisconnected, "disconnected");
    }
}

void BluetoothClient::scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
    // GAP discovery in short chunks so a cancel is honoured within half a second
    std::vector<std::string> known;
    for (int chunk = 0; chunk < DISCOVERY_CHUNKS && !cancel; chunk++) {
        BLEScan::Results found = BLE.getScan().startBlocking(SCAN_CHUNK_MS);
        for (const BLEAdvertisedDevice &d : found) {
            String name = d.getName();
            if (!name.startsWith("Meshtastic_"))
                continue;
            std::string address = d.getAddress().toString().c_str();
            bool seen = false;
            for (const auto &a : known) {
                if (a == address) {
                    seen = true;
                    break;
                }
            }
            if (seen)
                continue;
            known.push_back(address);

            ScanResult result;
            result.label = bleDisplayName(name.c_str());
            result.params.push_back({"bt.name", name.c_str()});
            results.push_back(std::move(result));
        }
    }
    ILOG_INFO("BLE scan: %d peers found", (int)results.size());
    // leave the radio to connect(), which brings the stack back up itself
    stop_stack();
}

#else

// ============================================================================
// arduino-esp32 3.x classic BLEDevice/NimBLE API
// ============================================================================

// classic BLEScan::start() takes the duration in seconds, not milliseconds
static const uint32_t SCAN_CHUNK_S = 1;

void BluetoothClient::start_stack(void)
{
    if (BLEDevice::getInitialized())
        return;
    if (!BLEDevice::init("device-ui")) {
        ILOG_ERROR("BLE stack init failed");
        phase(eError, "BLE init failed");
        return;
    }
    ILOG_INFO("BLE stack started");
    BLEDevice::setPower(ESP_PWR_LVL_P9);

    BLESecurity::setAuthenticationMode(true, true, true);
    BLESecurity::setCapability(BLE_HS_IO_KEYBOARD_ONLY);

    BLEScan *scan = BLEDevice::getScan();
    scan->setActiveScan(true);
    scan->setInterval(100);
    scan->setWindow(99);
}

void BluetoothClient::stop_stack(void)
{
    if (BLEDevice::getInitialized()) {
        // release_memory=false: keep the controller allocation. Re-running
        // BLEDevice::init() after a full release corrupts the heap on 3.x.
        BLEDevice::deinit(false);
        m_client = nullptr;
        ILOG_INFO("BLE stack stopped");
    }
}

void BluetoothClient::attempt_link(void)
{
    std::string name;
    uint32_t passkey;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        name = m_name;
        passkey = m_passkey;
    }

    phase(eConnecting, "scanning");
    BLEScan *pScan = BLEDevice::getScan();
    BLEScanResults *found = pScan->start(SCAN_CHUNK_S, false);
    bool have = false;
    BLEAdvertisedDevice dev;
    if (found) {
        for (int i = 0; i < found->getCount(); i++) {
            BLEAdvertisedDevice d = found->getDevice(i);
            String dn = d.getName();
            bool hit = name.empty() ? dn.startsWith("Meshtastic_") : dn.equals(name.c_str());
            if (hit) {
                dev = d;
                have = true;
                break;
            }
        }
        pScan->clearResults();
    }
    if (!have) {
        ILOG_INFO("BLE scan saw no %s (target \"%s\")", name.empty() ? "Meshtastic_ peer" : "match", name.c_str());
        m_retryAt = millis() + SCAN_CHUNK_MS;
        return;
    }

    ILOG_INFO("BLE peer %s %s found", dev.getName().c_str(), dev.getAddress().toString().c_str());

    phase(eConnecting, "connecting");
    // fixed PIN pairing: the central enters the peer's passkey (KeyboardOnly)
    BLESecurity::setAuthenticationMode(true, true, true);
    BLESecurity::setCapability(BLE_HS_IO_KEYBOARD_ONLY);
    BLESecurity::setPassKey(true, passkey);

    // BLEDevice retains this pointer and deletes it in deinit(), even after disconnect.
    if (!m_client)
        m_client = BLEDevice::createClient();
    if (!m_client) {
        ILOG_WARN("BLE createClient() returned null (no free client slot), retrying");
        m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
        m_retryAt = millis() + (m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS);
        return;
    }
    m_dropReason = -1;

    bool paired = false;
    if (!m_client->connectTimeout(&dev, CONNECT_TIMEOUT_MS)) {
        ILOG_WARN("BLE connect failed");
    } else {
        phase(eConnecting, "pairing");
        if (!m_client->secureConnection()) {
            ILOG_WARN("BLE pairing failed");
        } else {
            paired = true;
        }
    }

    if (paired) {
        // getService() alone would reuse the previous connection's cached handles.
        const auto *services = m_client->getServices();
        const auto it = services->find(MESH_SERVICE_UUID);
        if (it != services->end()) {
            BLERemoteService *svc = it->second;
            m_toRadio = svc->getCharacteristic(BLEUUID((const char *)TORADIO_UUID));
            m_fromRadio = svc->getCharacteristic(BLEUUID((const char *)FROMRADIO_UUID));
            m_fromNum = svc->getCharacteristic(BLEUUID((const char *)FROMNUM_UUID));
        }
        if (!m_toRadio || !m_fromRadio) {
            ILOG_WARN("BLE PhoneAPI characteristics not found");
            paired = false;
        }
    }

    if (paired) {
        if (m_fromNum) {
            m_fromNum->subscribe(true, [this](BLERemoteCharacteristic *, uint8_t *, size_t, bool) { m_doorbell = true; });
        }
        m_linkUp = true;
        m_consecutiveFails = 0;
        ILOG_INFO("BLE GATT ready: mtu=%d fromNum=%s", m_client->getMTU(), m_fromNum ? "subscribed" : "unavailable");
        phase(eConnected, "connected");
        return;
    }

    if (m_client->isConnected())
        m_client->disconnect();
    m_toRadio = nullptr;
    m_fromRadio = nullptr;
    m_fromNum = nullptr;

    m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
    m_retryAt = millis() + (m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS);
    phase(eConnecting, "connecting");
}

void BluetoothClient::serve_link(void)
{
    uint32_t lastPoll = 0;

    while (!m_shutdown && !m_sleeping && m_want && m_linkUp && m_client && m_client->isConnected()) {
        if (m_doorbell.exchange(false) || millis() - lastPoll >= POLL_MS) {
            lastPoll = millis();
            for (int i = 0; i < 16; i++) {
                String value = m_fromRadio->readValue();
                size_t n = value.length();
                if (n == 0)
                    break;
                const uint8_t *payload = reinterpret_cast<const uint8_t *>(value.c_str());
                std::vector<uint8_t> frame;
                frame.reserve(MT_HEADER_SIZE + n);
                frame.push_back(0x94);
                frame.push_back(0xC3);
                frame.push_back((uint8_t)(n >> 8));
                frame.push_back((uint8_t)(n & 0xFF));
                frame.insert(frame.end(), payload, payload + n);
                push_rx(std::move(frame));
            }
        }

        std::vector<uint8_t> tx;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_tx.empty()) {
                tx = std::move(m_tx.front());
                m_tx.pop_front();
            }
        }
        if (!tx.empty()) {
            if (!m_toRadio->writeValue(tx.data(), tx.size(), true))
                ILOG_WARN("BLE toRadio write failed");
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void BluetoothClient::teardown_link(bool wanted)
{
    m_doorbell = false;
    if (m_client && m_client->isConnected())
        m_client->disconnect();
    m_toRadio = nullptr;
    m_fromRadio = nullptr;
    m_fromNum = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_rx.clear();
        m_tx.clear();
        m_rxPartial = 0;
    }
    m_linkUp = false;

    int reason = m_dropReason.exchange(-1);
    ILOG_INFO("BLE link down (reason %d)", reason);

    if (wanted) {
        m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
        m_retryAt = millis() + (m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS);
        phase(eConnecting, "reconnecting");
    } else {
        m_consecutiveFails = 0;
        m_retryAt = 0;
        phase(eDisconnected, "disconnected");
    }
}

void BluetoothClient::scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
    // GAP discovery in short chunks so a cancel is honoured within half a second
    std::vector<std::string> known;
    for (int chunk = 0; chunk < DISCOVERY_CHUNKS && !cancel; chunk++) {
        BLEScanResults *found = BLEDevice::getScan()->start(SCAN_CHUNK_S, false);
        if (found) {
            for (int i = 0; i < found->getCount(); i++) {
                BLEAdvertisedDevice d = found->getDevice(i);
                String name = d.getName();
                if (!name.startsWith("Meshtastic_"))
                    continue;
                std::string address = d.getAddress().toString().c_str();
                bool seen = false;
                for (const auto &a : known) {
                    if (a == address) {
                        seen = true;
                        break;
                    }
                }
                if (seen)
                    continue;
                known.push_back(address);

                ScanResult result;
                result.label = bleDisplayName(name.c_str());
                result.params.push_back({"bt.name", name.c_str()});
                results.push_back(std::move(result));
            }
            BLEDevice::getScan()->clearResults();
        }
    }
    ILOG_INFO("BLE scan: %d peers found", (int)results.size());
    // leave the stack running: connect() reuses it. Tearing it down here would
    // force a BLEDevice::init() on the next use, which crashes on 3.x.
}

#endif // HAVE_BLE_CLIENT

#endif // ARCH_ESP32

#endif