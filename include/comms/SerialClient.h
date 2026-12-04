#pragma once

#include "Arduino.h"
#include "comms/IClientBase.h"
#include "comms/MeshEnvelope.h"
#include "util/SharedQueue.h"
#include <atomic>
#include <mutex>
#include <optional>
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "freertos/task.h"
#endif
#ifdef ARCH_PORTDUINO
#include <thread>
#endif

class SerialClient : public IClientBase
{
  public:
    SerialClient(const char *name = "serial");
    void init(void) override;
    bool sleep(int16_t pin) override;
    bool connect(void) override;
    bool disconnect(void) override;
    bool isConnected(void) override;
    bool isStandalone(void) override;
    bool send(meshtastic_ToRadio &&to) override;
    meshtastic_FromRadio receive(void) override;

    void task_handler(void) override;
    void setNotifyCallback(NotifyCallback notifyConnectionStatus) override;
    virtual ~SerialClient();

  protected:
    // low-level send method to write the encoded buffer to serial
    virtual bool send(const uint8_t *buf, size_t len);

    // low-level receive method, periodically being called via thread
    virtual size_t receive(uint8_t *buf, size_t space_left);

    // received a full packet from serial, process it
    virtual void handlePacketReceived(void);

    // received a full packet from serial, process it
    virtual void handleSendPacket(void);

    // per-iteration transport work done on the task_loop thread (e.g. a reconnect
    // state machine). Default no-op; derived classes that drive their link off the
    // UI thread override this so all radio/socket work stays on one thread.
    virtual void task_pump(void) {}

    // status handling, to be called by derived classes
    void setConnectionStatus(ConnectionStatus status, const char *info = nullptr);

    // thread handling stuff and data
    static void task_loop(void *);
    static SerialClient *instance;

    // local buffered data
    size_t pb_size;
    uint8_t *buffer;

    // callback for connection status
    NotifyCallback notifyConnectionStatus;
    // reported status
    ConnectionStatus connectionStatus;
    // status of client connection (set by derived class, read from the UI thread)
    std::atomic<ConnectionStatus> clientStatus;
    // status details (set by derived class)
    const char *connectionInfo;

    // announce client shutdown
    std::atomic<bool> shutdown;
    std::atomic<bool> taskExited;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    TaskHandle_t taskHandle;
#endif
    // instance thread name
    const char *threadName;
#ifdef ARCH_PORTDUINO
    std::thread taskThread;
#endif

    // receiver and sender queue
    SharedQueue queue;

    // packet whose low-level write failed; retried before the next queued packet so a
    // transport hiccup neither drops it nor reorders it behind newer packets
    std::optional<meshtastic_ToRadio> pendingTx;
};
