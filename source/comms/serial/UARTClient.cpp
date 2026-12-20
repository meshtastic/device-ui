#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "comms/UARTClient.h"
#include "Arduino.h"
#include "util/ILog.h"

#include <cctype>
#include <cstdlib>
#include <string>

#ifndef SERIAL_BAUD
#define SERIAL_BAUD 38400
#endif

// Free, externally accessible GPIOs of this board, e.g. -D SERIAL_GPIO_LIST="15, 16, 43, 44".
// A connector's pins cannot be probed, so every board environment names the ones a user may
// wire the radio to. Without it the connect screen offers no RX/TX choice at all.

// variadic: PlatformIO strips the quotes, so the list usually arrives as separate tokens
#define UART_STR_(...) #__VA_ARGS__
#define UART_STR(...) UART_STR_(__VA_ARGS__)

namespace
{
// "15, 16, 43" -> "15\n16\n43": newline separated options of the RX/TX dropdowns.
// Both spellings of the define are accepted, with or without the surrounding quotes.
std::string gpioOptions(void)
{
#ifdef SERIAL_GPIO_LIST
    const std::string received(UART_STR(SERIAL_GPIO_LIST));
#else
    const std::string received;
#endif
    std::string list;
    for (char c : received) {
        if (c != '"')
            list.push_back(c);
    }
    std::string options;
    size_t start = 0;
    while (start <= list.size()) {
        const size_t comma = list.find(',', start);
        const size_t last = (comma == std::string::npos) ? list.size() : comma;
        size_t from = start;
        size_t to = last;
        while (from < to && isspace(static_cast<unsigned char>(list[from])))
            from++;
        while (to > from && isspace(static_cast<unsigned char>(list[to - 1])))
            to--;
        const std::string pin = list.substr(from, to - from);
        bool numeric = !pin.empty();
        for (char c : pin) {
            if (!isdigit(static_cast<unsigned char>(c)))
                numeric = false;
        }
        if (numeric) {
            if (!options.empty())
                options.push_back('\n');
            options += pin;
        }
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    return options;
}

// the pins this environment was built for: the board's own choice, else Arduino's RX/TX
constexpr int defaultRx(void)
{
#if defined(SERIAL_RX)
    return SERIAL_RX;
#elif defined(RX)
    return RX;
#else
    return -1;
#endif
}

constexpr int defaultTx(void)
{
#if defined(SERIAL_TX)
    return SERIAL_TX;
#elif defined(TX)
    return TX;
#else
    return -1;
#endif
}

// "" keeps the compile-time selection, anything but a GPIO number is refused
bool parsePin(const std::string &text, int &pin)
{
    if (text.empty()) {
        pin = -1;
        return true;
    }
    for (char c : text) {
        if (!isdigit(static_cast<unsigned char>(c)))
            return false;
    }
    const long value = strtol(text.c_str(), nullptr, 10);
    if (value > 127)
        return false;
    pin = static_cast<int>(value);
    return true;
}
} // namespace

#define CONNECTION_TIMEOUT 60 // seconds
#define RX_BUFFER 1024
#define TIMEOUT 250 // ms

#define MAX_PACKET_SIZE 284

extern const uint8_t MT_MAGIC_0;

UARTClient::UARTClient(const char *name) : SerialClient(name), isActive(false), _serial(nullptr) {}

/**
 * @brief init serial interface
 *   Defaults:
 *   ESP32:    RX0=3,  TX0=1,  RX1=9,  TX1=10, RX2=16, TX2=17
 *   ESP32S2:  RX0=44, TX0=43, RX1=18, TX1=17
 *   ESP32C3:  RX0=20, TX0=21, RX1=18, TX1=19
 *   ESP32S3:  RX0=44, TX0=43, RX1=15, TX1=16, RX2=19, TX2=20
 *   A port chosen on the connect screen (uart.rx/uart.tx) overrides these pins after begin().
 */
void UARTClient::init(void)
{
#if SOC_UART_NUM > 2 && defined(USE_SERIAL2)
    ILOG_INFO("UARTClient::init SERIAL2 baud=%d", SERIAL_BAUD);
    _serial = &Serial2;
#elif SOC_UART_NUM > 1 && defined(USE_SERIAL1)
    ILOG_INFO("UARTClient::init SERIAL1 baud=%d", SERIAL_BAUD);
    _serial = &Serial1;
#elif defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
    _serial = &Serial0;
#elif !defined(ARCH_PORTDUINO)
    ILOG_INFO("UARTClient::init SERIAL1 baud=%d", SERIAL_BAUD);
    _serial = &Serial;
#else
    _serial = nullptr;
#endif

#if defined(ARCH_ESP32)
    if (uartPort >= 0) {
        switch (uartPort) {
#if SOC_UART_NUM > 2
        case 2:
            _serial = &Serial2;
            break;
#endif
#if SOC_UART_NUM > 1
        case 1:
            _serial = &Serial1;
            break;
#endif
        case 0:
            _serial = &Serial0;
            break;
        default:
            ILOG_WARN("UARTClient::init invalid port %d", uartPort);
            break;
        }
    }
    uint32_t baud = uartBaud ? uartBaud : SERIAL_BAUD;
    _serial->setTimeout(TIMEOUT);
    _serial->setRxBufferSize(RX_BUFFER);
    _serial->begin(baud);
#else
    // not supported
#endif
#if defined(ARCH_ESP32)
    // The connector pins are not detectable: the user picks them on the connect screen, and
    // only the board environment knows which ones are free (SERIAL_GPIO_LIST). Without a
    // choice the compile-time selection is kept, exactly as before.
    if (_serial) {
        const bool chosen = uartRx >= 0 || uartTx >= 0;
        const int rx = uartRx >= 0 ? uartRx : defaultRx();
        const int tx = uartTx >= 0 ? uartTx : defaultTx();
        bool apply = chosen;
#if defined(SERIAL_RX)
        apply = apply || uartPort < 0;
#endif
        if (apply && rx >= 0 && tx >= 0) {
            _serial->setPins(rx, tx);
            ILOG_INFO("UARTClient::setPins rx=%d, tx=%d %s", rx, tx, chosen ? "(selected)" : "(board default)");
        }
    }
#endif
    time(&lastReceived);
    SerialClient::init();
}

bool UARTClient::connect(void)
{
    if (_serial && clientStatus != eConnected) {
        ILOG_DEBUG("serial client connecting...");
        setConnectionStatus(eConnecting, "Connecting...");
        time_t timeout = millis();
        while (!*_serial) {
            if ((millis() - timeout) > 5) {
                setConnectionStatus(eError, "Connection failed!");
                ILOG_WARN("serial client connection failed!");
                return false;
            }
        }

        // skip some available bytes until we see magic header
        int skipped = 0;
        while (_serial->available()) {
            if (_serial->peek() != MT_MAGIC_0) {
                _serial->read();
                skipped++;
                delay(1);
            }
            isActive = true;
        }

        if (isActive) {
            setConnectionStatus(eConnected, "Connected!");
            ILOG_INFO("serial client connected! (skipped %d bytes)", skipped);
        } else {
            // pretend to be connected and start sending data
            clientStatus = eConnected;
        }
    }
    return clientStatus == eConnected;
}

bool UARTClient::disconnect(void)
{
    ILOG_DEBUG("serial client disconnecting...");
    isActive = false;
    setConnectionStatus(eDisconnected, "Disconnected");
    return SerialClient::disconnect();
}

bool UARTClient::isConnected(void)
{
    time_t now;
    time(&now);
    if (now - lastReceived > CONNECTION_TIMEOUT && isActive) {
        isActive = false;
        setConnectionStatus(eDisconnected, "Disconnected");
    }
    return *_serial && (clientStatus == eConnected || isActive);
}

meshtastic_FromRadio UARTClient::receive(void)
{
    return SerialClient::receive();
}

UARTClient::~UARTClient()
{
    if (_serial) {
        _serial->end();
    }
};

// --- protected part ---

// raw write to serial UART interface
bool UARTClient::send(const uint8_t *buf, size_t len)
{
    ILOG_TRACE("sending %d bytes to radio", len);
    size_t wrote = _serial->write(buf, len);
    if (wrote != len) {
        ILOG_ERROR("only %d bytes were sent this time", wrote);
    }
    return wrote == len;
}

// raw read from serial UART interface
size_t UARTClient::receive(uint8_t *buf, size_t space_left)
{
    size_t bytes_read = 0;
    // bound by space_left *before* writing: writing first puts a byte past the caller's
    // space when the assembly buffer is already full
    while (bytes_read < space_left && bytes_read < MAX_PACKET_SIZE) {
        if (!_serial->available()) {
            break;
        }
        int byte = _serial->read();
        if (byte < 0) {
            break;
        }
        buf[bytes_read++] = (uint8_t)byte;
    }
    if (bytes_read > 0) {
        ILOG_TRACE("received %d bytes from serial", bytes_read);
        time(&lastReceived);
        isActive = true;
    }
    return bytes_read;
}

// --- IConfigurableParams ---

const std::vector<ParamSpec> &UARTClient::paramSpec(void) const
{
    // stable storage for the descriptor's C strings
    static const std::string gpioList = gpioOptions();
    static const std::string rxDefault = defaultRx() >= 0 ? std::to_string(defaultRx()) : std::string();
    static const std::string txDefault = defaultTx() >= 0 ? std::to_string(defaultTx()) : std::string();
    static const std::vector<ParamSpec> specs = [] {
        std::vector<ParamSpec> rows = {
            {"uart.port", "Port", ParamType::list, false, ""},
            {"uart.baud", "Baudrate", ParamType::list, false, "38400"},
        };
        // only a board that lists its free GPIOs can offer the connector pins
        if (!gpioList.empty()) {
            rows.push_back({"uart.rx", "RX pin", ParamType::list, false, rxDefault.c_str(), 0, gpioList.c_str()});
            rows.push_back({"uart.tx", "TX pin", ParamType::list, false, txDefault.c_str(), 0, gpioList.c_str()});
        }
        return rows;
    }();
    return specs;
}

bool UARTClient::setParams(const NVL &params)
{
    bool valid = true;
    for (const auto &p : params) {
        if (p.first == "uart.port") {
            if (p.second.empty())
                uartPort = -1;
            else {
                char *end = nullptr;
                long port = strtol(p.second.c_str(), &end, 10);
#if defined(ARCH_ESP32)
                const long maxPort = SOC_UART_NUM - 1;
                if (*end != '\0' || port < 0 || port > maxPort)
                    valid = false;
                else
                    uartPort = (int)port;
#else
                if (*end != '\0' || port < 0)
                    valid = false;
                else
                    uartPort = (int)port;
#endif
            }
        } else if (p.first == "uart.baud") {
            uartBaud = (uint32_t)strtoul(p.second.c_str(), nullptr, 10);
        } else if (p.first == "uart.rx") {
            valid = parsePin(p.second, uartRx) && valid;
        } else if (p.first == "uart.tx") {
            valid = parsePin(p.second, uartTx) && valid;
        }
    }
    return valid;
}

NVL UARTClient::getParams(void) const
{
    return {{"uart.port", uartPort >= 0 ? std::to_string(uartPort) : ""},
            {"uart.baud", std::to_string(uartBaud ? uartBaud : SERIAL_BAUD)},
            {"uart.rx", uartRx >= 0 ? std::to_string(uartRx) : ""},
            {"uart.tx", uartTx >= 0 ? std::to_string(uartTx) : ""}};
}

bool UARTClient::isAvailable(const char **reason)
{
#if defined(ARCH_ESP32)
    return true;
#else
    if (reason)
        *reason = "no UART transport on this platform";
    return false;
#endif
}

bool UARTClient::scanSupported(void)
{
    return true;
}

bool UARTClient::startScan(void)
{
    return scan.start(scanJob);
}

bool UARTClient::scanRunning(void)
{
    return scan.running();
}

std::vector<ScanResult> UARTClient::scanResults(void)
{
    return scan.takeResults();
}

void UARTClient::cancelScan(void)
{
    scan.cancel();
}

void UARTClient::scanJob(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)
{
#if defined(ARCH_ESP32)
    for (int port = 0; port < SOC_UART_NUM; port++) {
        if (cancel)
            return;
        char label[16];
        snprintf(label, sizeof(label), "UART%d", port);
        ScanResult result;
        result.label = label;
        result.params.push_back({"uart.port", std::to_string(port)});
        results.push_back(std::move(result));
    }
#else
    (void)results;
    (void)cancel;
#endif
}

#endif