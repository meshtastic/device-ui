#pragma once

#include "Client.h"
#include "comms/ScanWorker.h"
#include "comms/SerialClient.h"
#include <atomic>
#include <mutex>
#include <string>
#include <time.h>

#ifndef SERVER_PORT
#define SERVER_PORT 4403
#endif

/**
 * @brief PhoneAPI over TCP:4403 on an ESP32 WiFi station link.
 *
 * The client associates as a station with the configured ssid/psk and speaks the
 * stream framing over a single TCP socket. Because the endpoint only becomes
 * reachable once the station link is up, connecting is two-stage (stageCount()):
 * stage 0 joins the access point, stage 1 opens the socket to host:port. connect()
 * blocks until the current stage is up, so a caller on a worker thread cannot
 * mistake the request for a connection. Between the stages the endpoint can be
 * discovered with an ARP sweep of the joined network (see scanResults()). On platforms without a radio the
 * transport stays unavailable (isAvailable() reports the reason).
 *
 * All radio and socket work runs on the SerialClient task_loop thread via task_pump():
 * connect()/disconnect() only set a "want" request, so a failed association or TCP
 * attempt never blocks the UI thread and the socket is never touched from two threads.
 * A reconnect state machine with backoff brings the link back after a silent drop.
 */
class WLANClient : public SerialClient
{
  public:
    WLANClient(void);
    void init(void) override;
    bool connect(void) override;
    bool disconnect(void) override;
    bool isConnected(void) override;
    bool send(meshtastic_ToRadio &&to) override;
    meshtastic_FromRadio receive(void) override;
    bool sleep(int16_t pin) override;
    virtual ~WLANClient(void);

    // --- IConfigurableParams ---
    const std::vector<ParamSpec> &paramSpec(void) const override;
    bool setParams(const NVL &params) override;
    NVL getParams(void) const override;
    bool isAvailable(const char **reason) override;
    uint8_t stageCount(void) override;
    uint8_t stage(void) const override;
    void advanceStage(void) override;
    const char *stageActionLabel(void) override;
    bool scanSupported(void) override;
    const char *scanReason(void) override;
    bool startScan(void) override;
    bool scanRunning(void) override;
    std::vector<ScanResult> scanResults(void) override;
    void cancelScan(void) override;

  protected:
    // low-level send method to write the encoded buffer to WLAN
    bool send(const uint8_t *buf, size_t len) override;

    // low-level receive method, periodically being called via thread
    size_t receive(uint8_t *buf, size_t space_left) override;

    // link state machine, driven on the task_loop thread
    void task_pump(void) override;

    void scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel);
    // stage 0: the access points around us
    void networkScan(std::vector<ScanResult> &results, const std::atomic<bool> &cancel);
    // stage 1: hosts on the joined network answering on the API port
    void endpointScan(std::vector<ScanResult> &results, const std::atomic<bool> &cancel);

    // steps run only on the task_loop thread
    enum LinkState { eLinkIdle, eLinkAssociate, eLinkApUp, eLinkTcp, eLinkUp, eLinkBackoff };
    // blocks until task_pump brought the current stage up, so connect() cannot report
    // success for a request that has not run yet
    bool waitStage(void);
    void enterBackoff(void);
    void teardownLink(bool wanted);

    ScanWorker scan;

    std::string ssid;
    std::string psk;
    std::string host;
    uint16_t serverPort = SERVER_PORT;
    Client *client = nullptr;

    // requested connection (set by UI thread, consumed by task_loop thread)
    std::atomic<bool> m_want;
    // connect stage: 0 = join the AP, 1 = reach the endpoint (advanced by the connect screen)
    std::atomic<uint8_t> m_stage;
    // station is associated, endpoint not reached yet
    std::atomic<bool> m_apUp;
    // set while entering light sleep so task_pump stops touching the radio
    std::atomic<bool> m_sleeping;
    // set by task_pump once it has observed m_sleeping, so sleep() may tear the link
    // down without racing a socket/radio call in flight
    std::atomic<bool> m_pumpParked;
    // actual link state, only mutated by the task_loop thread
    std::atomic<bool> m_linkUp;
    // link state machine: written by the task thread, nudged by connect()/sleep()
    std::atomic<LinkState> m_state;
    std::atomic<uint32_t> m_retryAt;
    uint32_t m_assocDeadline;
    uint8_t m_consecutiveFails;

    // guards ssid/psk/host/serverPort against the task_loop reader
    mutable std::mutex m_paramMutex;
};
