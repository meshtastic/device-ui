#if defined(STANDALONE_UI)

#include "comms/WLANClient.h"
#include "Arduino.h"
#include "comms/MeshEnvelope.h"
#include "util/HeapProbe.h" // TEMP DIAGNOSTIC
#include "util/ILog.h"
#include <utility>

#if defined(ARCH_ESP32)
#include "WiFi.h"
#include "WiFiClient.h"
#include "comms/NetScan.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/etharp.h"
#include "lwip/ip4_addr.h"
#include "lwip/sys.h"
#include "lwip/tcpip.h"
#include <algorithm>
#include <inttypes.h>
#include <lwip/sockets.h> // SO_KEEPALIVE / TCP_KEEPIDLE for the API socket
#endif

#define ASSOCIATE_TIMEOUT_MS 15000
#define RETRY_MS 3000
#define RETRY_FAIL_MS 30000
#define MAX_CONSECUTIVE_FAILS 5
#define WRITE_TIMEOUT_MS 2000
// TCP keepalive: catches a peer that vanished or an association that dropped without a
// FIN, which a plain connected() check never notices. ~45s to detect a dead link.
#define KEEPALIVE_IDLE_S 15
#define KEEPALIVE_INTERVAL_S 10
#define KEEPALIVE_COUNT 3

#define MAX_PACKET_SIZE 284
#define TCP_CONNECT_TIMEOUT_MS 8000
// ARP requests go out in small groups: the lwIP ARP table is tiny, so the replies of a
// group have to be read back before the next one is sent. A group is over once no new
// reply arrived for ARP_QUIET_MS, and its silent addresses are asked a second time -
// broadcast ARP is unacknowledged and one lost frame would hide a live host.
#define ARP_BATCH 6
#define ARP_POLL_MS 10
#define ARP_QUIET_MS 60
#define ARP_FIRST_WAIT_MS 250
#define ARP_RETRY_WAIT_MS 150

WLANClient::WLANClient(void)
    : SerialClient("wifi"), m_want(false), m_stage(0), m_apUp(false), m_sleeping(false), m_pumpParked(false), m_linkUp(false),
      m_state(eLinkIdle), m_retryAt(0), m_assocDeadline(0), m_consecutiveFails(0)
{
}

void WLANClient::init(void)
{
#if defined(ARCH_ESP32)
    if (!client) {
        client = new WiFiClient();
        static_cast<WiFiClient *>(client)->setTimeout(WRITE_TIMEOUT_MS);
    }
#endif
    SerialClient::init();
}

bool WLANClient::connect(void)
{
#if defined(ARCH_ESP32)
    std::string ssid_c, host_c;
    {
        std::lock_guard<std::mutex> lock(m_paramMutex);
        ssid_c = ssid;
        host_c = host;
    }
    if (m_stage == 0 && ssid_c.empty()) {
        setConnectionStatus(eError, "No network set");
        return false;
    }
    if (m_stage >= 1 && host_c.empty()) {
        setConnectionStatus(eError, "No API host set");
        return false;
    }
    if (!client) {
        client = new WiFiClient();
        static_cast<WiFiClient *>(client)->setTimeout(WRITE_TIMEOUT_MS);
    }
    if (m_stage >= 1 && m_linkUp && clientStatus == eConnected) {
        // the view calls connect() again when it attaches a client the connect screen handed
        // over: report the existing link instead of restarting it
        return true;
    }
    // The task_loop thread does the radio and socket work. connect() is called either from
    // the connect screen's worker thread or at boot, never from the UI update path, so
    // waiting for the stage here is safe - and required, because the caller must not
    // mistake the request itself for a connection.
    m_want = true;
    // An attempt is already in flight: let it run rather than restarting WiFi.begin().
    // Only an explicit request skips the remaining backoff.
    if (m_state == eLinkBackoff) {
        m_consecutiveFails = 0;
        m_retryAt = 0;
        m_state = eLinkIdle;
    }
    // clear a stale error from an earlier attempt before waiting
    setConnectionStatus(eConnecting, m_stage == 0 ? "associating" : "connecting");
    if (waitStage())
        return true;
    // one attempt per press: stop the background retries so the panel owns the state
    m_want = false;
    return false;
#else
    setConnectionStatus(eDisconnected, "no WiFi radio on this platform");
    return false;
#endif
}

bool WLANClient::waitStage(void)
{
#if defined(ARCH_ESP32)
    uint32_t timeout = (m_stage == 0) ? ASSOCIATE_TIMEOUT_MS + 2000 : TCP_CONNECT_TIMEOUT_MS;
    if (m_stage >= 1 && !m_apUp)
        timeout += ASSOCIATE_TIMEOUT_MS; // the station link has to come back up first
    uint32_t start = millis();
    while ((uint32_t)(millis() - start) < timeout) {
        if (m_stage == 0 ? m_apUp : m_linkUp)
            return true;
        // the pump gave up on this attempt and went into backoff: for the connect screen a
        // single attempt is enough - it shows the reason and the user retries
        if (clientStatus == eError || !m_want)
            break;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    ILOG_WARN("WLANClient: stage %u not up within %d ms", (unsigned)m_stage, (int)timeout);
    return false;
#else
    return false;
#endif
}

bool WLANClient::disconnect(void)
{
    m_want = false;
    m_apUp = false;
    // Teardown runs on the task_loop thread (see task_pump) so the socket is only ever
    // touched there; report the intent so the UI updates immediately.
    setConnectionStatus(eDisconnected, "Disconnected!");
    return SerialClient::disconnect();
}

bool WLANClient::isConnected(void)
{
    return m_linkUp && clientStatus == eConnected;
}

bool WLANClient::send(meshtastic_ToRadio &&to)
{
    return SerialClient::send(std::move(to));
}

meshtastic_FromRadio WLANClient::receive(void)
{
    return SerialClient::receive();
}

WLANClient::~WLANClient(void)
{
    // The task_loop thread uses `client`. Signal it to stop and wait for it to leave the
    // loop *before* deleting the socket, otherwise we free it while the task is in
    // receive()/send()/task_pump(). The base destructor later frees the buffer.
    m_want = false;
    shutdown = true;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    uint32_t waited = 0;
    while (!taskExited && waited < 3000) {
        vTaskDelay(pdMS_TO_TICKS(10));
        waited += 10;
    }
    if (!taskExited)
        ILOG_ERROR("WLANClient: task still running at destruction, leaking socket to avoid use-after-free");
#endif
    if (taskExited) {
#if defined(ARCH_ESP32)
        if (client) {
            client->stop();
            delete static_cast<WiFiClient *>(client);
        }
#endif
        client = nullptr;
    }
}

// --- protected part ---

bool WLANClient::send(const uint8_t *buf, size_t len)
{
#if defined(ARCH_ESP32)
    WiFiClient *wc = static_cast<WiFiClient *>(client);
    if (!wc || !wc->connected()) {
        return false;
    }
    size_t wrote = 0;
    uint32_t start = millis();
    while (wrote < len) {
        size_t n = wc->write(buf + wrote, len - wrote);
        if (n > 0) {
            wrote += n;
            continue;
        }
        // write returned 0 (socket buffer full / would block): give it a moment, but do
        // not spin past the timeout or on a dropped connection.
        if (!wc->connected() || (uint32_t)(millis() - start) >= WRITE_TIMEOUT_MS) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (wrote != len) {
        ILOG_ERROR("WLANClient: only %d of %d bytes written", (int)wrote, (int)len);
        return false;
    }
    return true;
#else
    (void)buf;
    (void)len;
    return false;
#endif
}

size_t WLANClient::receive(uint8_t *buf, size_t space_left)
{
#if defined(ARCH_ESP32)
    if (!client || space_left == 0) {
        return 0;
    }
    size_t bytes_read = 0;
    while (bytes_read < space_left && bytes_read < MAX_PACKET_SIZE) {
        if (!client->available()) {
            break;
        }
        int read = client->read();
        if (read < 0) {
            break;
        }
        buf[bytes_read++] = read & 0xff;
    }
    return bytes_read;
#else
    (void)buf;
    (void)space_left;
    return 0;
#endif
}

void WLANClient::enterBackoff(void)
{
    m_consecutiveFails = m_consecutiveFails < MAX_CONSECUTIVE_FAILS ? m_consecutiveFails + 1 : MAX_CONSECUTIVE_FAILS;
    uint32_t delay_ms = m_consecutiveFails >= MAX_CONSECUTIVE_FAILS ? RETRY_FAIL_MS : RETRY_MS;
    m_retryAt = millis() + delay_ms;
    m_state = eLinkBackoff;
}

void WLANClient::teardownLink(bool wanted)
{
    m_linkUp = false;
#if defined(ARCH_ESP32)
    if (client) {
        // close politely: the API host serves one client at a time, and a session that is
        // only implicitly dropped keeps that slot occupied and rejects the next connect
        client->stop();
    }
    m_apUp = (WiFi.status() == WL_CONNECTED);
#endif
    if (wanted) {
        enterBackoff();
        setConnectionStatus(eConnecting, "reconnecting");
    } else {
        m_state = eLinkIdle;
        setConnectionStatus(eDisconnected, "Disconnected!");
    }
}

bool WLANClient::sleep(int16_t pin)
{
#if defined(ARCH_ESP32)
    // Park the link state machine first: task_loop runs on the other core, so it must be
    // out of any socket/radio call before the link is torn down for light sleep.
    m_sleeping = true;
    setConnectionStatus(eDisconnected, "Sleeping");
    uint32_t waited = 0;
    while (!m_pumpParked && waited < 2500) {
        vTaskDelay(pdMS_TO_TICKS(5));
        waited += 5;
    }
    if (!m_pumpParked)
        ILOG_WARN("WLANClient: link task did not park before sleep");
    m_linkUp = false;
    m_apUp = false;
    if (client) {
        client->stop();
    }
    WiFi.disconnect(true);
    m_state = eLinkIdle;

    bool woke = SerialClient::sleep(pin);

    m_state = eLinkIdle;
    m_retryAt = 0;
    m_consecutiveFails = 0;
    m_sleeping = false;
    if (m_want) {
        setConnectionStatus(eConnecting, "reconnecting");
    }
    return woke;
#else
    return SerialClient::sleep(pin);
#endif
}

void WLANClient::task_pump(void)
{
#if defined(ARCH_ESP32)
    if (!client) {
        return;
    }
    if (m_sleeping) {
        // park: sleep() owns the radio and the socket until it clears the flag
        m_pumpParked = true;
        return;
    }
    m_pumpParked = false;
    // a background scan drives the radio; do not fight it for the WiFi driver
    if (scan.running()) {
        return;
    }

    // snapshot parameters so the UI thread can call setParams() concurrently
    std::string ssid_c, psk_c, host_c;
    uint16_t port_c;
    {
        std::lock_guard<std::mutex> lock(m_paramMutex);
        ssid_c = ssid;
        psk_c = psk;
        host_c = host;
        port_c = serverPort;
    }

    WiFiClient *wc = static_cast<WiFiClient *>(client);

    // a cancel during an in-flight attempt: drop the half-open socket/station link now
    // instead of completing a connection nobody asked for anymore
    if (!m_want && m_state != eLinkIdle && m_state != eLinkBackoff) {
        wc->stop();
        WiFi.disconnect(true);
        m_linkUp = false;
        m_apUp = false;
        m_state = eLinkIdle;
        setConnectionStatus(eDisconnected, "Disconnected!");
        return;
    }

    switch (m_state) {
    case eLinkIdle:
        if (!m_want) {
            if (clientStatus != eDisconnected) {
                setConnectionStatus(eDisconnected, "Disconnected!");
            }
            break;
        }
        if (WiFi.status() == WL_CONNECTED) {
            // WiFi.begin() while associated makes the driver leave and rejoin the AP, which
            // costs seconds and - unlike a clean socket close - leaves the old TCP session
            // standing on the API host. Only a real dropout needs a new association.
            ILOG_INFO("WLANClient: station already up, ip=%s", WiFi.localIP().toString().c_str());
            m_apUp = true;
            m_state = eLinkAssociate;
            break;
        }
        setConnectionStatus(eConnecting, "associating");
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);
        WiFi.begin(ssid_c.c_str(), psk_c.empty() ? nullptr : psk_c.c_str());
        m_assocDeadline = millis() + ASSOCIATE_TIMEOUT_MS;
        m_state = eLinkAssociate;
        break;

    case eLinkAssociate:
        if (WiFi.status() == WL_CONNECTED) {
            ILOG_INFO("WLANClient: station up, ip=%s", WiFi.localIP().toString().c_str());
            m_apUp = true;
            if (m_stage == 0) {
                // stage 0 was all that was asked for: wait for the endpoint choice
                setConnectionStatus(eConnecting, "network up");
                m_state = eLinkApUp;
                break;
            }
            setConnectionStatus(eConnecting, "connecting");
            m_state = eLinkTcp;
        } else if ((int32_t)(millis() - m_assocDeadline) < 0) {
            break; // still within the association window
        } else {
            ILOG_WARN("WLANClient: associate failed on '%s'", ssid_c.c_str());
            WiFi.disconnect(true);
            setConnectionStatus(eError, "WiFi associate failed");
            enterBackoff();
        }
        break;

    case eLinkApUp:
        if (!m_want) {
            teardownLink(false);
        } else if (WiFi.status() != WL_CONNECTED) {
            ILOG_WARN("WLANClient: station lost while waiting for the endpoint");
            m_apUp = false;
            setConnectionStatus(eError, "WiFi lost");
            enterBackoff();
        } else if (!host_c.empty()) {
            setConnectionStatus(eConnecting, "connecting");
            m_state = eLinkTcp;
        }
        // no endpoint chosen yet: stay on the station link, which the connect screen's
        // endpoint scan needs. Falling through to eLinkTcp here would fail on the empty host,
        // back off and re-associate in a loop.
        break;

    case eLinkTcp:
        if (host_c.empty()) {
            ILOG_WARN("WLANClient: no API host configured");
            setConnectionStatus(eError, "No API host set");
            enterBackoff();
            break;
        }
        // stop first: a prior attempt may have left a stale half-open socket
        wc->stop();
        wc->setTimeout(WRITE_TIMEOUT_MS);
        if (wc->connect(host_c.c_str(), port_c)) {
            ILOG_INFO("WLANClient: connected to %s:%d", host_c.c_str(), port_c);
            // probe a silently dead peer: connected() alone never notices a vanished
            // server or a dropped association, so the link would look up forever
            int on = 1;
            wc->setSocketOption(SO_KEEPALIVE, (char *)&on, sizeof(on));
            int idle = KEEPALIVE_IDLE_S;
            int intvl = KEEPALIVE_INTERVAL_S;
            int cnt = KEEPALIVE_COUNT;
            wc->setSocketOption(IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
            wc->setSocketOption(IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
            wc->setSocketOption(IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
            m_consecutiveFails = 0;
            m_linkUp = true;
            setConnectionStatus(eConnected, "Connected!");
            m_state = eLinkUp;
            ILOG_DEBUG("wc->connected() -> ", wc->connected());
        } else {
            ILOG_WARN("WLANClient: tcp connect to %s:%d failed", host_c.c_str(), port_c);
            setConnectionStatus(eError, "TCP connect failed");
            enterBackoff();
        }
        break;

    case eLinkUp:
        if (!m_want) {
            teardownLink(false);
        } else if (!wc->connected()) {
            ILOG_WARN("WLANClient: link lost");
            teardownLink(true);
        } else {
            m_linkUp = true;
        }
        break;

    case eLinkBackoff:
        if (!m_want) {
            m_state = eLinkIdle;
            setConnectionStatus(eDisconnected, "Disconnected!");
        } else if ((int32_t)(millis() - m_retryAt) >= 0) {
            // backoff elapsed: retry the endpoint on the station link if it is still up, and
            // only re-associate after an actual dropout
            m_state = (WiFi.status() == WL_CONNECTED) ? eLinkApUp : eLinkIdle;
        }
        break;
    }
#endif
}

// --- IConfigurableParams ---

const std::vector<ParamSpec> &WLANClient::paramSpec(void) const
{
    static const std::vector<ParamSpec> specs = {
        // stage 0 joins the AP, stage 1 reaches the PhoneAPI endpoint on that network
        {"wifi.ssid", "Network", ParamType::text, true, "", 0},
        {"wifi.psk", "Password", ParamType::secret, false, "", 0},
        {"wifi.host", "API host", ParamType::text, true, "", 1},
        {"wifi.port", "API port", ParamType::integer, false, "4403", 1},
    };
    return specs;
}

bool WLANClient::setParams(const NVL &params)
{
    std::lock_guard<std::mutex> lock(m_paramMutex);
    for (const auto &p : params) {
        if (p.first != "wifi.port" || p.second.empty())
            continue;
        char *end = nullptr;
        long port = strtol(p.second.c_str(), &end, 10);
        if (*end != '\0' || port < 1 || port > 65535)
            return false;
    }

    for (const auto &p : params) {
        if (p.first == "wifi.ssid") {
            ssid = p.second;
        } else if (p.first == "wifi.psk") {
            psk = p.second;
        } else if (p.first == "wifi.host") {
            host = p.second;
        } else if (p.first == "wifi.port") {
            long port = strtol(p.second.c_str(), nullptr, 10);
            if (port > 0 && port <= 65535)
                serverPort = (uint16_t)port;
        }
    }
    return !ssid.empty();
}

NVL WLANClient::getParams(void) const
{
    std::lock_guard<std::mutex> lock(m_paramMutex);
    return {{"wifi.ssid", ssid}, {"wifi.psk", psk}, {"wifi.host", host}, {"wifi.port", std::to_string(serverPort)}};
}

bool WLANClient::isAvailable(const char **reason)
{
#if defined(ARCH_ESP32)
    return true;
#else
    if (reason)
        *reason = "no WiFi radio on this platform";
    return false;
#endif
}

uint8_t WLANClient::stageCount(void)
{
    // joining the AP and reaching the endpoint cannot be done in one step: the endpoint is
    // only reachable - and only discoverable - once the station link is up
    return 2;
}

uint8_t WLANClient::stage(void) const
{
    return m_stage;
}

void WLANClient::advanceStage(void)
{
    m_stage = (uint8_t)(m_stage + 1);
}

const char *WLANClient::stageActionLabel(void)
{
    return (m_stage == 0) ? "Join network" : nullptr;
}

bool WLANClient::scanSupported(void)
{
#if defined(ARCH_ESP32)
    // stage 0 lists the access points around us, stage 1 can only sweep the joined network -
    // and not while the sweep would probe the endpoint the link is using
    return (m_stage == 0) ? true : (!m_linkUp && m_apUp.load() && WiFi.status() == WL_CONNECTED);
#else
    return false;
#endif
}

const char *WLANClient::scanReason(void)
{
    if (scanSupported())
        return nullptr;
#if defined(ARCH_ESP32)
    return m_linkUp ? "already connected" : "network not joined";
#else
    return "no WiFi radio on this platform";
#endif
}

bool WLANClient::startScan(void)
{
#if defined(ARCH_ESP32)
    // the job drives the WiFi driver and lwIP sockets, so it wants more than the default
    bool started = scan.start(
        [this](std::vector<ScanResult> &results, const std::atomic<bool> &cancel) { scanJob(results, cancel); }, 12288);
    if (started)
        HeapProbe::probe("scan start");
    return started;
#else
    return false;
#endif
}

bool WLANClient::scanRunning(void)
{
    return scan.running();
}

std::vector<ScanResult> WLANClient::scanResults(void)
{
    return scan.takeResults();
}

void WLANClient::cancelScan(void)
{
    scan.cancel();
}

void WLANClient::scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
    // what can be discovered depends on the stage: access points first, endpoints after joining
    if (m_stage == 0)
        networkScan(results, cancel);
    else
        endpointScan(results, cancel);
    HeapProbe::probe("scan end");
}

void WLANClient::networkScan(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
#if defined(ARCH_ESP32)
    WiFi.mode(WIFI_STA);
    // one blocking pass: scanNetworks() itself cannot be interrupted mid-flight
    int found = WiFi.scanNetworks(false, false);
    if (found < 0) {
        ILOG_WARN("WLANClient::scan: failed (%d)", found);
        WiFi.scanDelete();
        return;
    }

    std::vector<std::pair<int, int>> ranked; // rssi, index
    ranked.reserve(found);
    for (int i = 0; i < found; i++) {
        ranked.push_back({WiFi.RSSI(i), i});
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const std::pair<int, int> &a, const std::pair<int, int> &b) { return a.first > b.first; });

    std::vector<std::string> seen;
    for (const auto &entry : ranked) {
        if (cancel)
            break;
        String name = WiFi.SSID(entry.second);
        if (name.length() == 0)
            continue;
        // Dedupe by SSID, keeping the strongest AP per name: the endpoint is selected by
        // SSID alone (see params below), so listing the same SSID per BSSID would add
        // entries that connect identically.
        bool duplicate = false;
        for (const auto &s : seen) {
            if (s == name.c_str()) {
                duplicate = true;
                break;
            }
        }
        if (duplicate)
            continue;
        seen.push_back(name.c_str());

        char label[96];
        snprintf(label, sizeof(label), "%s (%d dBm, %s)", name.c_str(), entry.first,
                 WiFi.encryptionType(entry.second) == WIFI_AUTH_OPEN ? "open" : "secured");

        ScanResult result;
        result.label = label;
        result.params.push_back({"wifi.ssid", name.c_str()});
        results.push_back(std::move(result));
    }
    WiFi.scanDelete();
    ILOG_INFO("WLANClient::scan: %d networks", (int)results.size());
#else
    (void)results;
    (void)cancel;
#endif
}

#if defined(ARCH_ESP32)
namespace
{
// lwIP only allows the raw ARP calls from the tcpip thread or with the core mutex held:
// etharp_request() pushes a frame straight through the netif and etharp_find_addr() walks
// the shared ARP table, and both assert ("Required to lock TCPIP core functionality!") from
// any other context. The scan runs on its own worker, so the accesses below take the core
// lock - the same pattern Arduino's NetworkManager uses. The lock is never held across a
// socket call, which would stall the whole stack behind a connect timeout.
class LwipCoreLock
{
  public:
    LwipCoreLock(void) : m_locked(false)
    {
#if defined(CONFIG_LWIP_TCPIP_CORE_LOCKING)
        if (!sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER)) {
            LOCK_TCPIP_CORE();
            m_locked = true;
        }
#endif
    }
    ~LwipCoreLock(void)
    {
#if defined(CONFIG_LWIP_TCPIP_CORE_LOCKING)
        if (m_locked) {
            UNLOCK_TCPIP_CORE();
        }
#endif
    }
    LwipCoreLock(const LwipCoreLock &) = delete;
    LwipCoreLock &operator=(const LwipCoreLock &) = delete;

  private:
    bool m_locked;
};
} // namespace
#endif

void WLANClient::endpointScan(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
#if defined(ARCH_ESP32)
    uint16_t port_c;
    std::string host_c;
    uint32_t ownEndpoint = 0;
    {
        std::lock_guard<std::mutex> lock(m_paramMutex);
        port_c = serverPort;
        host_c = host;
    }
    // our own live endpoint: a second connection to it would evict the session that is in
    // use, so the sweep leaves that address alone
    ip4_addr_t parsed;
    if (!host_c.empty() && ip4addr_aton(host_c.c_str(), &parsed))
        ownEndpoint = ip4_addr_get_u32(&parsed);

    esp_netif_t *handle = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    struct netif *nif = handle ? static_cast<struct netif *>(esp_netif_get_netif_impl(handle)) : nullptr;
    esp_netif_ip_info_t info;
    if (!nif || esp_netif_get_ip_info(handle, &info) != ESP_OK) {
        ILOG_WARN("WLANClient::scan: station netif not available");
        return;
    }

    uint32_t first = 0;
    uint32_t last = 0;
    if (!NetScan::hostRange(ntohl(info.ip.addr), ntohl(info.netmask.addr), first, last)) {
        ILOG_WARN("WLANClient::scan: no usable host range");
        return;
    }
    ILOG_INFO("WLANClient::scan: sweeping %" PRIu32 " hosts for port %u", (uint32_t)(last - first + 1), (unsigned)port_c);

    // Batched ARP requests with the replies read back out of the lwIP ARP table (same
    // technique as the ESP32-NetworkScanner project): far quicker than a TCP connect per
    // address, and it also sees hosts whose port is closed. Only the hosts that answer are
    // then probed on the API port, so the scan is bounded by the number of live devices.
    uint32_t arpHits = 0;
    uint32_t noRoom = 0;
    for (uint32_t group = first; group <= last && !cancel; group += ARP_BATCH) {
        if (m_linkUp) {
            // the user connected while the sweep was running: there is nothing to look for
            // anymore, and the ARP traffic has no business on a netif that is carrying a
            // session (the API host serves one client at a time)
            ILOG_INFO("WLANClient::scan: endpoint connected, stopping sweep");
            break;
        }
        uint32_t groupEnd = group + ARP_BATCH;
        if (groupEnd > last + 1)
            groupEnd = last + 1;
        size_t wanted = (size_t)(groupEnd - group);

        // Unanswered lookups keep their table entry as pending, and the table only holds
        // ARP_TABLE_SIZE addresses: without clearing it first the sweep runs out of slots
        // after the first groups and etharp_request() stops sending anything. The addresses
        // found in a group are recorded right away, so its entries can go.
        {
            LwipCoreLock coreLock;
            etharp_cleanup_netif(nif);
        }

        uint32_t answered[ARP_BATCH];
        bool seen[ARP_BATCH] = {false};
        size_t answeredCount = 0;
        size_t resolvedCount = 0; // includes our own address, which is never probed

        for (int pass = 0; pass < 2 && resolvedCount < wanted && !cancel; pass++) {
            uint32_t requested = 0;
            {
                LwipCoreLock coreLock;
                for (size_t i = 0; i < wanted; i++) {
                    if (seen[i])
                        continue;
                    ip4_addr_t target;
                    target.addr = htonl(group + (uint32_t)i);
                    if (etharp_request(nif, &target) != ERR_OK)
                        noRoom++;
                    requested++;
                }
            }
            if (requested == 0)
                break;

            // Poll instead of sleeping once: with modem sleep off a reply lands within a few
            // milliseconds, so the window is only paid for the hosts that are away.
            uint32_t limit = (pass == 0) ? ARP_FIRST_WAIT_MS : ARP_RETRY_WAIT_MS;
            for (uint32_t waited = 0, quiet = 0; waited < limit && resolvedCount < wanted && !cancel;
                 waited += ARP_POLL_MS, quiet += ARP_POLL_MS) {
                vTaskDelay(pdMS_TO_TICKS(ARP_POLL_MS));
                LwipCoreLock coreLock;
                for (size_t i = 0; i < wanted; i++) {
                    if (seen[i])
                        continue;
                    uint32_t address = group + (uint32_t)i;
                    if (address == ntohl(info.ip.addr) || address == ownEndpoint) {
                        seen[i] = true; // ourselves, or the endpoint we are talking to
                        resolvedCount++;
                        continue;
                    }
                    ip4_addr_t probeAddr;
                    probeAddr.addr = htonl(address);
                    struct eth_addr *ethRet = nullptr;
                    const ip4_addr_t *ipRet = nullptr;
                    if (etharp_find_addr(nif, &probeAddr, &ethRet, &ipRet) == -1)
                        continue;
                    seen[i] = true;
                    answered[answeredCount++] = address;
                    resolvedCount++;
                    quiet = 0;
                }
                if (quiet >= ARP_QUIET_MS)
                    break;
            }
        }

        for (size_t i = 0; i < answeredCount && !cancel; i++) {
            uint32_t address = answered[i];
            arpHits++;
            char ip[16];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", (unsigned)((address >> 24) & 0xff), (unsigned)((address >> 16) & 0xff),
                     (unsigned)((address >> 8) & 0xff), (unsigned)(address & 0xff));
            ILOG_DEBUG("WLANClient::scan: arp reply from %s", ip);

            // No reachability probe here on purpose: the TCP PhoneAPI serves a single client,
            // so opening and closing the API port to "confirm" the host leaves the endpoint
            // busy with our own dead session, and the connect that follows a moment later is
            // then dropped after a second or two. The ARP reply is the evidence; a wrong pick
            // fails as "TCP connect failed" in the panel.
            char label[64];
            snprintf(label, sizeof(label), "%s (port %u)", ip, (unsigned)port_c);
            ScanResult result;
            result.label = label;
            result.params.push_back({"wifi.host", ip});
            result.params.push_back({"wifi.port", std::to_string(port_c)});
            results.push_back(std::move(result));
        }
    }

    // whatever the stack still has learned, for the case where a sweep finds nothing: this
    // tells whether ARP worked at all and which neighbours it saw on its own
    {
        LwipCoreLock coreLock;
        for (size_t i = 0; i < ARP_TABLE_SIZE; i++) {
            ip4_addr_t *addr = nullptr;
            struct netif *entryNetif = nullptr;
            struct eth_addr *eth = nullptr;
            if (etharp_get_entry(i, &addr, &entryNetif, &eth) == 0)
                continue;
            ILOG_DEBUG("WLANClient::scan: arp[%u] " IPSTR " %02x:%02x:%02x:%02x:%02x:%02x", (unsigned)i, IP2STR(addr),
                       (unsigned)eth->addr[0], (unsigned)eth->addr[1], (unsigned)eth->addr[2], (unsigned)eth->addr[3],
                       (unsigned)eth->addr[4], (unsigned)eth->addr[5]);
        }
    }
    ILOG_INFO("WLANClient::scan: %" PRIu32 " live hosts, %d offered on port %u (%" PRIu32 " requests without ARP slot)", arpHits,
              (int)results.size(), (unsigned)port_c, noRoom);
#else
    (void)results;
    (void)cancel;
#endif
}

#endif