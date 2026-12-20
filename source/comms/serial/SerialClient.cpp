#include "comms/SerialClient.h"
#include "comms/MeshEnvelope.h"
#include "util/ILog.h"
#include <time.h>
#if defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "driver/uart.h"
#include "esp_sleep.h"
#include <assert.h>
#endif

#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#else
#include <thread>
#endif

#ifndef SLEEP_TIME_IDLE
#define SLEEP_TIME_IDLE 50 // ms
#endif
#ifndef SLEEP_TIME_ACTIVE
#define SLEEP_TIME_ACTIVE 2 // ms
#endif
#ifndef SEND_BURST
#define SEND_BURST 8 // max packets per task_loop iteration
#endif

SerialClient *SerialClient::instance = nullptr;

SerialClient::SerialClient(const char *name)
    : pb_size(0), notifyConnectionStatus(nullptr), connectionStatus(eDisconnected), clientStatus(eDisconnected),
      connectionInfo(nullptr), shutdown(false), taskExited(true),
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
      taskHandle(nullptr),
#endif
      threadName(name)
{
    buffer = new uint8_t[PB_BUFSIZE + MT_HEADER_SIZE];
    if (instance != nullptr && instance != this) {
        // shared state (status, queues) assumes a single live transport
        ILOG_WARN("SerialClient: replacing previous client instance");
    }
    instance = this;
}

void SerialClient::init(void)
{
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    // init() has several call sites (view setup, connect screen worker), and one live
    // transport may only have a single pump: a second task_loop would drive the link state
    // machine in parallel and re-issue associations
    if (taskHandle != nullptr && !taskExited) {
        ILOG_TRACE("SerialClient::init() %s task already running", threadName);
        return;
    }
    ILOG_TRACE("SerialClient::init() creating %s task", threadName);
    taskExited = false;
    if (xTaskCreateUniversal(task_loop, threadName, 8192, this, 1, &taskHandle, 0) != pdPASS) {
        taskHandle = nullptr;
        taskExited = true;
    }
#elif defined(ARCH_PORTDUINO)
    if (taskThread.joinable()) {
        ILOG_TRACE("SerialClient::init() %s thread already running", threadName);
        return;
    }
    ILOG_TRACE("SerialClient::init() creating %s thread", threadName);
    taskThread = std::thread([this] {
#ifdef __APPLE__
        pthread_setname_np(this->threadName);
#else
        pthread_setname_np(pthread_self(), this->threadName);
#endif
        task_loop(this);
    });
#else
    // no task/pump support compiled in: the queues are never drained
    ILOG_WARN("SerialClient::init() no task_loop available on this platform, packets will not be pumped");
#endif
}

/**
 * @brief Do light sleep, wake on pin GPIO (touch IRQ or button press)
 *
 * @param pin
 * @return true - wake reason was due to (button) pin GPIO
 * @return false - other reason (received serial data)
 */
bool SerialClient::sleep(int16_t pin)
{
#ifdef ARCH_ESP32
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);

#if defined(WAKE_ON_SERIAL) && defined(USE_SERIAL0)
    // TODO: check: - can only work if using the refclock, which is limited to about 9600 bps
    // failures are logged, not asserted: aborting the UI is worse than waking on button only
    if (uart_set_wakeup_threshold(UART_NUM_0, 3) != ESP_OK)
        ILOG_ERROR("uart_set_wakeup_threshold(UART_NUM_0) failed");
    if (esp_sleep_enable_uart_wakeup(UART_NUM_0) != ESP_OK)
        ILOG_ERROR("esp_sleep_enable_uart_wakeup(UART_NUM_0) failed");
#elif defined(WAKE_ON_SERIAL) && defined(USE_SERIAL1)
    if (uart_set_wakeup_threshold(UART_NUM_1, 3) != ESP_OK)
        ILOG_ERROR("uart_set_wakeup_threshold(UART_NUM_1) failed");
    if (esp_sleep_enable_uart_wakeup(UART_NUM_1) != ESP_OK)
        ILOG_ERROR("esp_sleep_enable_uart_wakeup(UART_NUM_1) failed");
#else
    // serial2 is unsupported for wakeup
    // TODO: set flag for possible re-syncronisation with device
#endif

#ifdef BUTTON_PIN
    pin = (gpio_num_t)BUTTON_PIN;
#if defined(BUTTON_NEED_PULLUP)
    gpio_pullup_en((gpio_num_t)pin);
#endif
    gpio_intr_disable((gpio_num_t)pin);
    gpio_wakeup_enable((gpio_num_t)pin, GPIO_INTR_LOW_LEVEL);
#else
    gpio_wakeup_enable((gpio_num_t)pin, GPIO_INTR_LOW_LEVEL);
#endif

    auto res = esp_sleep_enable_gpio_wakeup();
    if (res != ESP_OK) {
        ILOG_ERROR("esp_sleep_enable_gpio_wakeup result %d", res);
    }

    ILOG_INFO("going to sleep, wake up on GPIO%02d", pin);
    delay(5);
    res = esp_light_sleep_start();
    if (res != ESP_OK) {
        ILOG_ERROR("esp_light_sleep_start result %d", res);
    }

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ILOG_INFO("Exit light sleep cause: %d, gpio=%d", (int)cause, (int)digitalRead((uint8_t)pin));

#ifdef BUTTON_PIN
    gpio_wakeup_disable((gpio_num_t)pin);
#endif
#if defined(WAKE_ON_SERIAL)
#if defined(USE_SERIAL0)
    esp_sleep_disable_uart_wakeup(UART_NUM_0);
#elif defined(USE_SERIAL1)
    esp_sleep_disable_uart_wakeup(UART_NUM_1);
#endif
#endif

    return cause == ESP_SLEEP_WAKEUP_GPIO;
#else
    return false;
#endif
}

bool SerialClient::connect(void)
{
    clientStatus = eConnected;
    return clientStatus == eConnected;
}

bool SerialClient::disconnect(void)
{
    // a deliberate disconnect drops packets that never made it onto the wire
    pendingTx.reset();
    clientStatus = eDisconnected;
    return clientStatus == eDisconnected;
}

bool SerialClient::isConnected(void)
{
    return clientStatus == eConnected;
}

void SerialClient::setConnectionStatus(ConnectionStatus status, const char *info)
{
    ILOG_TRACE("SerialClient::setConnectionStatus() status=%d, info=%s", status, info);
    this->clientStatus = status;
    this->connectionInfo = info;
}

void SerialClient::setNotifyCallback(NotifyCallback notifyConnectionStatus)
{
    this->notifyConnectionStatus = notifyConnectionStatus;
}

bool SerialClient::isStandalone(void)
{
    return true;
}

bool SerialClient::send(meshtastic_ToRadio &&to)
{
    static uint32_t id = 1;
    ILOG_DEBUG("SerialClient::send() push packet %d to server", id);
    queue.clientSend(DataPacket<meshtastic_ToRadio>(id++, to));
    return false;
}

meshtastic_FromRadio SerialClient::receive(void)
{
    if (queue.serverQueueSize() != 0) {
        ILOG_TRACE("SerialClient::receive() got a packet from queue");
        auto p = queue.clientReceive();
        if (p) {
            return static_cast<DataPacket<meshtastic_FromRadio> *>(p->move().get())->getData();
        } else {
            ILOG_ERROR("SerialClient::receive() no packet in queue");
        }
    }
    return meshtastic_FromRadio();
}

void SerialClient::task_handler(void)
{
    // check for connection status change
    if (!notifyConnectionStatus) {
        return;
    }
    // Effective status the UI should see: a client still reporting eConnected whose
    // link is actually gone is treated as disconnected. The previous condition compared
    // against clientStatus directly, which never left eConnected on a silent TCP close,
    // so it re-fired notifyConnected every tick and never reported the drop.
    ConnectionStatus effective = clientStatus;
    const char *info = connectionInfo;
    if (effective == eConnected && !isConnected()) {
        if (clientStatus != eConnected) {
            effective = clientStatus;
            info = connectionInfo ? connectionInfo : "Disconnected";
        } else {
            effective = eDisconnected;
            info = "Connection lost";
        }
    }
    if (effective != connectionStatus) {
        connectionStatus = effective;
        notifyConnectionStatus(connectionStatus, info);
    }
}

SerialClient::~SerialClient()
{
    shutdown = true;
    // a destroyed client must never stay registered: only one client runs per process
    if (instance == this)
        instance = nullptr;
    bool stopped = true;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    if (taskHandle != nullptr) {
        // Bounded wait: a transport call that blocks without a timeout (e.g. a socket
        // write with no ACK) must not hang the UI thread forever. If the task does not
        // exit, we leak the buffer rather than free it under the still-running task.
        uint32_t waited = 0;
        while (!taskExited) {
            vTaskDelay(pdMS_TO_TICKS(10));
            waited += 10;
            if (waited >= 3000) {
                ILOG_ERROR("SerialClient task did not exit in 3s: leaking buffer to avoid use-after-free");
                stopped = false;
                break;
            }
        }
        taskHandle = nullptr;
    }
#endif
#ifdef ARCH_PORTDUINO
    if (taskThread.joinable()) {
        taskThread.join();
    }
#endif
    if (stopped) {
        delete[] buffer;
    }
};

// --- protected part ---

bool SerialClient::send(const uint8_t *buf, size_t len)
{
    ILOG_ERROR("SerialClient::send not implemented");
    return false;
}

size_t SerialClient::receive(uint8_t *buf, size_t space_left)
{
    ILOG_ERROR("SerialClient::receive not implemented");
    return 0;
}

/**
 * @brief put received bytes into envelope and send to client queue
 *
 */
void SerialClient::handlePacketReceived(void)
{
    ILOG_TRACE("SerialClient::handlePacketReceived pb_size=%d", pb_size);

    MeshEnvelope envelope(buffer, pb_size);
    meshtastic_FromRadio fromRadio = envelope.decode();
    if (fromRadio.which_payload_variant != 0) {
        queue.serverSend(DataPacket<meshtastic_FromRadio>(fromRadio.id, fromRadio));
        ILOG_TRACE("server queue size=%d", queue.serverQueueSize());
    }
}

void SerialClient::handleSendPacket(void)
{
    // A packet whose write failed is retried first, so a transport hiccup neither drops
    // it nor reorders it behind newer packets.
    if (pendingTx) {
        MeshEnvelope envelope;
        const std::vector<uint8_t> &pb_buf = envelope.encode(*pendingTx);
        if (pb_buf.size() > 0 && send(&pb_buf[0], pb_buf.size())) {
            pendingTx.reset();
        }
        return;
    }

    auto p = queue.serverReceive();
    if (p) {
        meshtastic_ToRadio toRadio = static_cast<DataPacket<meshtastic_ToRadio> *>(p->move().get())->getData();
        //    meshtastic_ToRadio toRadio{std::move(static_cast<DataPacket<meshtastic_ToRadio> *>(p.get())->getData())};
        MeshEnvelope envelope;
        const std::vector<uint8_t> &pb_buf = envelope.encode(toRadio);
        if (pb_buf.size() > 0) {
            if (!send(&pb_buf[0], pb_buf.size())) {
                // Low-level write failed (socket closed / partial write). Keep it as the
                // one pending packet for a retry once the link recovers.
                ILOG_WARN("SerialClient::handleSendPacket() send failed, deferring packet %d", p->getPacketId());
                pendingTx = toRadio;
            }
        }
    } else {
        ILOG_ERROR("SerialClient::handleSendPacket() no packet in queue!");
    }
}

/**
 * @brief Sending and receiving packets to/from packet queue
 *
 */
void SerialClient::task_loop(void *arg)
{
    auto *client = static_cast<SerialClient *>(arg);
    delay(1000);
    ILOG_TRACE("SerialClient::task_loop running");
    while (!client->shutdown) {
        int sleep_time = SLEEP_TIME_IDLE;

        // let the transport drive its own link work (reconnect state machine, keepalive)
        client->task_pump();

        // once no longer connected, drop any half-received frame: the framing stream is
        // broken by a reconnect, so stale bytes must not be prepended to the next session
        if (client->clientStatus != eConnected && client->pb_size != 0) {
            client->pb_size = 0;
        }
        const size_t receiveCapacity = PB_BUFSIZE + MT_HEADER_SIZE;
        size_t space_left = (client->pb_size < receiveCapacity) ? (receiveCapacity - client->pb_size) : 0;
        if (client->clientStatus == eConnected && space_left > 0) {
            size_t bytes_read = client->receive(&client->buffer[client->pb_size], space_left);
            if (bytes_read > 0) {
                client->pb_size += bytes_read;
                size_t payload_len;
                bool valid = false;
                bool anyValid = false;
                do {
                    valid = MeshEnvelope::validate(client->buffer, client->pb_size, payload_len);
                    if (valid) {
                        anyValid = true;
                        client->handlePacketReceived();
                        MeshEnvelope::invalidate(client->buffer, client->pb_size, payload_len);
                    }
                } while (valid && client->pb_size > 0);
                if (!anyValid && client->pb_size >= receiveCapacity) {
                    // Buffer full without a decodable frame: the stream is garbage or a
                    // frame bigger than the API can emit. Drop it so room frees up again,
                    // otherwise the pump would never read from the transport again.
                    ILOG_WARN("SerialClient: dropping %d un-framed bytes", (int)client->pb_size);
                    client->pb_size = 0;
                }
                sleep_time = SLEEP_TIME_ACTIVE;
            }
        }
        if (client->clientStatus == eConnected) {
            // send queued packets (or retry the deferred one). A bounded burst keeps a
            // burst of packets from trickling out at one frame per loop tick.
            for (int i = 0; i < SEND_BURST; i++) {
                if (!client->pendingTx && client->queue.clientQueueSize() == 0) {
                    break;
                }
                client->handleSendPacket();
                if (client->pendingTx) {
                    break; // transport cannot take more data right now
                }
            }
        }
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
        vTaskDelay((TickType_t)sleep_time); // yield, do not remove
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(sleep_time));
#endif
    }
    client->taskExited = true;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    vTaskDelete(nullptr);
#endif
}
