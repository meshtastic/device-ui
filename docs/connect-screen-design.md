# Connect Screen Design

## Purpose

After the boot logo the UI has no transport to talk to. The connect screen is the picker that
fills that gap: the user chooses one of WiFi, Bluetooth, UART, USB or Network, edits the few
parameters that transport needs, optionally scans for endpoints, and gets a **connected** client.
From that moment the normal flow (config request, `setupUIConfig()`, `init_screens()`) continues
as if the app had supplied the client on startup.

Before this design the picker was five hard-wired `ui_event_connect_*` handlers inside
`TFTView_320x240`, each doing `new SomeClient()` with a fixed `/dev/ttyACM0` or `localhost` and
no way to enter credentials. That code only existed as commented-out lines, so on a fresh device
the user could not reach a radio at all.

## Key Constraints

- **No LVGL off the UI thread.** Scanning and pre-connecting run in a worker; the worker writes
  into plain data structures and the view applies them from `task_handler()`.
- **One client per process.** `SerialClient::instance` is process-global, so a pending client is
  always destroyed before another one is created.
- **Exclusive radio access on ESP32.** BLE GAP discovery and `WiFi.scanNetworks()` must have
  finished (or been cancelled) before `connect()` re-initialises the stack.
- **Only the connected client is handed over.** A failed connect deletes the pending client and
  keeps the panel open, so the user can fix parameters, rescan or pick another connector.
- **The connect screen dies with the handover.** The boot screen is loaded _before_ the connect
  screen objects are deleted (`ConnectSink::requestConnectingScreen()`), showing
  `Connecting to <endpoint>` in the label that normally holds the firmware version - the config
  download of the handed-over client takes several seconds and used to be a black screen.
  `setupUIConfig()` restores the version. It is loaded with `lv_screen_load()` rather than the
  generated `loadScreen()`: the generated version starts a 200 ms animation that keeps a pointer
  to the outgoing screen alive.
- **The view must not learn connector types.** Everything goes through `ConnectorFactory` and the
  descriptor returned by `paramSpec()`.
- **No member named `client` in the view hierarchy** - `MeshtasticView::eRole::client` shadows it
  inside member functions. The view tracks the transport via `DeviceGUI::hasClient()`.

## High-Level Architecture

```
TFTView_320x240 ──owns──► ConnectScreen ──uses──► ConnectorFactory ──creates──► IClientBase
      ▲   (ConnectSink)        │                                                 │
      │                        ├──► ConnParamsStore (persistentFS)               │ is-a
      │                        └──► ScanWorker (scan / pre-connect)              ▼
      └──────── onClientReady(connected client) ──────► ViewController::attachClient()
```

`ConnectScreen` mirrors the `VirtualNodeList` pattern: plain class, static LVGL callbacks with
`this` as user data, no LVGL state in the view.

## Source Placement

| Path                                                                                 | Role                                                                                      |
| ------------------------------------------------------------------------------------ | ----------------------------------------------------------------------------------------- |
| `include/comms/IConfigurableParams.h`                                                | `NVL`, `ParamType`, `ParamSpec`, `ScanResult`, `IConfigurableParams`                      |
| `include/comms/ScanWorker.h`, `source/comms/ScanWorker.cpp`                          | one-shot worker (`xTaskCreateUniversal` / `std::thread`) with cancel and move-out results |
| `include/comms/NetScan.h`, `source/comms/NetScan.cpp`                                | nmap output parsing and subnet derivation, socket free so it is unit testable             |
| `include/comms/ConnectorFactory.h`, `source/comms/ConnectorFactory.cpp`              | kind table, availability matrix, creation                                                 |
| `include/util/ConnParamsStore.h`, `source/util/ConnParamsStore.cpp`                  | `/conn_params.ini` persistence                                                            |
| `include/graphics/view/TFT/ConnectScreen.h`, `source/graphics/TFT/ConnectScreen.cpp` | picker wiring, parameter panel, scan/pre-connect orchestration                            |

## Core Data Model

```cpp
using NVL = std::vector<std::pair<std::string, std::string>>;
enum class ParamType { text, secret, list, integer, boolean };

struct ParamSpec {
    const char *key;        // stable wire name, e.g. "wifi.ssid"
    const char *label;      // shown in the panel
    ParamType type;
    bool required;
    const char *defaultValue;
    uint8_t stage;          // which connect stage asks for it (default 0)
};

struct ScanResult {         // one candidate endpoint
    std::string label;      // dropdown text, e.g. "CabinNet -47 dBm secured"
    NVL params;             // values to fill into the panel
};
```

`IConfigurableParams` has non-pure defaults (`paramSpec()` empty, `setParams()` false, scanning
unsupported, `stageCount()` 1), so existing `IClientBase` implementations keep compiling unchanged.

A connector whose `stageCount()` is greater than one is walked through its stages. `stage()`
reports where the client is, `advanceStage()` moves on after a stage succeeded, and
`stageActionLabel()` names the action of the current stage (`nullptr` means plain "Connect").
Every `ParamSpec` says which stage needs it, so the panel only shows the parameters that can be
answered at that point.

## Parameter Vocabulary

| kind   | key          | type    | required | default     | meaning                                                                          |
| ------ | ------------ | ------- | -------- | ----------- | -------------------------------------------------------------------------------- |
| `wifi` | `wifi.ssid`  | text    | yes      |             | stage 1: access point name, filled by scan                                       |
| `wifi` | `wifi.psk`   | secret  | no       |             | stage 1: WPA key, password field                                                 |
| `wifi` | `wifi.host`  | text    | yes      |             | stage 2: PhoneAPI host, filled by the endpoint scan                              |
| `wifi` | `wifi.port`  | integer | no       | `4403`      | stage 2: PhoneAPI TCP port                                                       |
| `bt`   | `bt.name`    | list    | no       |             | BLE name, empty means first `Meshtastic_*`                                       |
| `bt`   | `bt.passkey` | integer | no       | `123456`    | numeric pairing code                                                             |
| `uart` | `uart.port`  | list    | yes      | `0`         | ESP32 peripheral index                                                           |
| `uart` | `uart.baud`  | list    | no       | `115200`    | baud rate                                                                        |
| `uart` | `uart.rx`    | list    | no       | `SERIAL_RX` | GPIO of the connector's RX line, from `SERIAL_GPIO_LIST`                         |
| `uart` | `uart.tx`    | list    | no       | `SERIAL_TX` | GPIO of the connector's TX line, from `SERIAL_GPIO_LIST`                         |
| `usb`  | `usb.tty`    | list    | yes      |             | device node found by the scan                                                    |
| `net`  | `net.host`   | text    | yes      | `localhost` | TCP API host                                                                     |
| `net`  | `net.port`   | integer | no       | `4403`      | TCP API port                                                                     |
| `net`  | `net.subnet` | text    | no       | automatic   | local IPv4 subnet when blank; CIDR, dotted mask or bare IPv4 (`/24`) to override |

The panel is built from `paramSpec()`, so a connector can add a parameter without touching the
view. A `list` spec that matches a scan result _is_ the endpoint dropdown; if a scan returns
parameters for other fields (`wifi.ssid`, `net.host`) they are filled in as well - but only for the
entry the user selects. A scan that finishes over an already filled form must not overwrite it:
`setEndpointOptions()` first asks `endpointSelection()` for the value the chooser stands for
(the list value, else `*.host`, `*.name`, `*.address`, `*.mac`, `*.ssid`), selects the result that
carries that value, and if the scan did not find it, inserts the entered endpoint as its own first
entry (label `192.168.178.85 (port 4403)`, parameters from `mergedValues()`). A remembered SSID or
API host therefore survives a scan of a busy network and stays selectable.

A `list` can also carry a fixed option set through `ParamSpec::options` (newline separated). Such a
row belongs to the connector and is never filled by a scan: the panel skips it when choosing the
endpoint dropdown, and picking one of its entries writes exactly that field (`endpointCallback`
tells the dropdowns apart by their event target). `uart.rx`/`uart.tx` use this, because a
connector's GPIOs cannot be probed - only the board knows which ones are reachable from outside. A
board environment declares them with `-D SERIAL_GPIO_LIST="15,16,43,44"` (with or without quotes,
spaces tolerated); `UARTClient::init()` then applies the selection with `setPins()` after
`begin()`. Without the define neither row appears and the compile-time `SERIAL_RX`/`SERIAL_TX`
(else Arduino's `RX`/`TX`) stay in effect.

## Availability Matrix

| kind   | ESP32      | portduino  | reason when unavailable              |
| ------ | ---------- | ---------- | ------------------------------------ |
| `wifi` | yes        | greyed out | `no WiFi radio on this platform`     |
| `bt`   | yes        | greyed out | `no BLE stack on this platform`      |
| `uart` | yes        | greyed out | `no UART transport on this platform` |
| `usb`  | greyed out | yes        | `no /dev serial devices`             |
| `net`  | yes        | yes        |                                      |

`ConnectScreen::attach()` greys out unavailable buttons and shows the reason in the hint line when
one is pressed. `ConnectorFactory::create()` returns `nullptr` for anything the platform cannot
use, so an unavailable kind can never produce a client that would only fail later.

## Scanners

| kind   | ESP32                                                                                                                                                                                             | portduino                                                                                                                  |
| ------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------- |
| `wifi` | stage 1 `WiFi.scanNetworks(false, false)`, sorted by RSSI, deduped per SSID; stage 2 ARP sweep of the joined network, offered as live hosts (the API port is deliberately not probed - see below) | not supported                                                                                                              |
| `bt`   | chunked GAP discovery (`6 x 500 ms`), keeps `Meshtastic_*`, stack stopped afterwards                                                                                                              | not supported                                                                                                              |
| `uart` | built-in list `UART0..UART(SOC_UART_NUM-1)`                                                                                                                                                       | not supported                                                                                                              |
| `usb`  | not supported                                                                                                                                                                                     | `/dev/serial/by-id/*` (symlinks resolved), else `/dev/ttyACM*` + `/dev/ttyUSB*`                                            |
| `net`  | `/24` sweep of `net.port`, cancel checked per address                                                                                                                                             | `nmap -sT -p <port> --open` over the local subnet; without `nmap` `scanSupported()` is false and `scanReason()` reports it |

The WLAN stage-2 sweep sends batched ARP requests (6 at a time) and reads the replies back out of
the lwIP ARP table with `etharp_find_addr()` - the technique of the ESP32-NetworkScanner project.
`NetScan::hostRange()` derives the address range from the station IP and netmask and caps a sweep
at 1024 addresses, so a mistaken `/8` cannot run for hours.

Those hosts are offered as they are, and **the API port is never probed**. An earlier version
confirmed each candidate by opening and closing `wifi.port`, which is precisely the wrong thing to
do to a PhoneAPI endpoint: it serves a single client, so the board leaves its own dead session
behind and the connect that follows moments later is dropped after one or two seconds - which then
reads as a flaky link and drives reconnect storms. Measured against the live endpoint: while it is
occupied, a fresh external connection is closed about 1.1 s after being accepted and answers nothing.
A wrong pick now simply fails as `TCP connect failed` in the panel, which is harmless.

Both raw ARP calls touch the lwIP core, which asserts when a foreign thread uses them
(`assert failed: ethernet_output ... Required to lock TCPIP core functionality!`), so each access
runs inside a short-lived `LwipCoreLock` guard - the `LOCK_TCPIP_CORE()` pattern Arduino's
`NetworkManager` uses.

The table itself has to be paced: it only holds `ARP_TABLE_SIZE` (10) addresses, and a lookup that
is never answered keeps its slot as _pending_, so a plain sweep stops sending requests once the
table is full. Each group therefore starts by calling `etharp_cleanup_netif()` to return the slots to
lwIP, then polls the table for its replies (every 10 ms, ending 60 ms after the last one, capped at
250 ms) and asks the still-silent addresses a second time - a broadcast ARP request is
unacknowledged, so one lost frame used to hide a live host. `etharp_request()` returning anything
but `ERR_OK` is counted and reported in the summary line, and the table is dumped at debug level at
the end of the sweep.

Every scanner runs in the client's own `ScanWorker` and only fills `std::vector<ScanResult>`.
`scanRunning()` is polled from `ConnectScreen::tick()`; results are moved out with
`scanResults()` on the UI thread.

## UML Class Diagram

```mermaid
classDiagram
    class IConfigurableParams {
        <<interface>>
        +paramSpec() vector~ParamSpec~
        +setParams(NVL) bool
        +getParams() NVL
        +isAvailable(reason) bool
        +stageCount() uint8_t
        +stage() uint8_t
        +advanceStage() void
        +stageActionLabel() const char*
        +scanSupported() bool
        +scanReason() const char*
        +startScan() bool
        +startScanWithParams(NVL) bool
        +scanError() const char*
        +scanRunning() bool
        +scanResults() vector~ScanResult~
        +cancelScan() void
    }
    class IClientBase {
        <<interface>>
        +init() void
        +connect() bool
        +disconnect() bool
        +send() bool
        +receive() bool
        +task_handler() void
    }
    class WLANClient
    class BluetoothClient
    class UARTClient
    class LinuxSerialClient
    class EthClient
    class ScanWorker {
        +start(Job, stackSize) bool
        +running() bool
        +cancel() void
        +waitForEnd() void
        +takeResults() vector~ScanResult~
    }
    class ConnectorFactory {
        <<namespace>>
        +connectors() vector~Info~
        +find(kind) const Info*
        +isAvailable(kind, reason) bool
        +create(kind) IClientBase*
    }
    class ConnParamsStore {
        <<static>>
        +load(kind) NVL
        +save(kind, values, specs, remember) bool
        +erase(kind) void
        +isSecretKey(key) bool
    }
    class ConnectSink {
        <<interface>>
        +onClientReady(client) void
        +requestBlankScreen() void
    }
    class ConnectScreen {
        -pending unique_ptr~IClientBase~
        -connectJob ScanWorker
        +attach() void
        +open(kind) void
        +close() void
        +tick() void
        +handedOver() bool
    }
    class TFTView_320x240
    class ViewController {
        +init(gui, client) void
        +attachClient(client) void
    }

    IClientBase --|> IConfigurableParams
    WLANClient --|> IClientBase
    BluetoothClient --|> IClientBase
    UARTClient --|> IClientBase
    LinuxSerialClient --|> UARTClient
    EthClient --|> IClientBase
    IClientBase o-- ScanWorker : own scan
    ConnectorFactory ..> IClientBase : creates
    ConnectScreen o-- IClientBase : pending until handover
    ConnectScreen o-- ScanWorker : pre-connect
    ConnectScreen --> ConnectorFactory
    ConnectScreen --> ConnParamsStore : prefill and persist
    ConnectScreen --> ConnectSink : connected client
    TFTView_320x240 ..|> ConnectSink
    TFTView_320x240 o-- ConnectScreen
    TFTView_320x240 --> ViewController : attachClient after handover
```

## Sequence: open and scan

```mermaid
sequenceDiagram
    participant U as User
    participant V as TFTView_320x240
    participant CS as ConnectScreen
    participant C as pending client
    participant W as ScanWorker

    V->>CS: attach() (grey out unavailable kinds)
    U->>CS: tap connector
    CS->>C: ConnectorFactory::create(kind)
    CS->>CS: build rows from paramSpec(), prefill from ConnParamsStore
    CS->>C: startScanWithParams(current fields)
    C->>W: start(scanJob)
    W-->>W: discover endpoints (no LVGL)
    loop every task_handler()
        V->>CS: tick()
        CS->>C: scanRunning()?
        C-->>CS: false
        CS->>C: scanResults()
        CS->>CS: fill dropdown, enable Connect
    end
```

## Sequence: connect and hand over

```mermaid
sequenceDiagram
    participant U as User
    participant CS as ConnectScreen
    participant C as pending client
    participant W as connectJob
    participant V as TFTView_320x240
    participant VC as ViewController

    U->>CS: Connect
    CS->>CS: collect widget values, check required keys
    CS->>C: setParams(values)
    CS->>CS: ConnParamsStore::save(kind, values, specs, remember)
    CS->>W: start([target]{ target->init(); target->connect(); })
    CS->>U: modal "Connecting ..." with Cancel
    W->>C: init() / connect() (blocking, off the UI thread)
    alt connected
        V->>CS: tick()
        CS->>V: requestBlankScreen()
        CS->>CS: lv_obj_del(connect_screen)
        CS->>V: onClientReady(client.release())
        V->>V: setAttachedClient(client), state = eBootScreenDone
        V->>VC: attachClient(this, client) - view pointer, no connect()
        VC->>C: requestConfig() from runOnce()
    else failed or cancelled
        V->>CS: tick()
        CS->>C: pending.reset() (stops threads and radio)
        CS->>U: error line, panel stays open
    end
```

## Sequence: two-stage WLAN connect

```mermaid
sequenceDiagram
    participant U as User
    participant CS as ConnectScreen
    participant W as WLANClient
    participant AP as access point
    participant LAN as local network

    U->>CS: WiFi, stage 1 of 2
    CS->>W: startScan() -> networkScan()
    CS->>U: SSID dropdown (-47 dBm secured ...)
    U->>CS: pick SSID, type PSK, "Join network"
    CS->>W: setParams(), connect() blocks in stage 0
    W->>AP: WiFi.begin(), wait for WL_CONNECTED (15 s)
    alt station up
        W-->>CS: connect() true (m_apUp)
        CS->>W: advanceStage(), startScan() -> endpointScan()
        W->>LAN: batched etharp_request() per 6 addresses + etharp_cleanup_netif()
        W->>LAN: etharp_find_addr() -> live hosts offered as endpoints
        CS->>U: host dropdown "192.168.178.42:4403"
        U->>CS: pick host, "Connect"
        CS->>W: connect() blocks in stage 1 -> TCP to host:port
        W-->>CS: connect() true -> handover to the view
    else association failed
        W-->>CS: connect() false after one attempt (background retries stopped)
        CS->>U: error line, still on stage 1
    end
```

Back (`<`) on stage 2 drops the station link and returns to stage 1 with the values kept.

## Threading Rules

- Worker jobs may only touch the client and their `results` vector, never LVGL.
- `pending` is destroyed _after_ the connect worker has left: the destructor calls
  `connectJob.waitForEnd()` first, and member order (`connectJob` before `pending` is destroyed)
  guarantees the same for the implicit path.
- `open()`, `close()` and panel destruction are refused while `connecting` is true.
- A client whose scan is still running is cancelled before deletion; `ScanWorker::~ScanWorker`
  joins.

## Persistence

`/conn_params.ini` through the shared `persistentFS` reference (`PortduinoFS` on native,
`LittleFS` on ESP32) - no extra platform abstraction:

```ini
[wifi]
wifi.ssid=CabinNet
wifi.psk=s3cr3t
[net]
net.host=10.0.0.9
```

`save()` replaces exactly one section and keeps the others. Values are stored one per line with
everything after the first `=` as the value; CR/LF are stripped on write. Secrets
(`wifi.psk`, `bt.passkey`, or any `ParamType::secret`) are written only while the panel's
**Remember** box is ticked, and are dropped again when it is saved unticked. Flash is plaintext -
the checkbox text is the only warning, which is acceptable for a personal device.

## Implementation Phases

| phase | content                                                       | status                          |
| ----- | ------------------------------------------------------------- | ------------------------------- |
| P0    | interfaces, `hasClient()`, `attachClient()` groundwork        | done                            |
| P1    | `paramSpec()`/`setParams()`/`getParams()` in all five clients | done                            |
| P2    | `ScanWorker`, `NetScan`, five scanners, `ConnectorFactory`    | done                            |
| P3    | `ConnectScreen` class, descriptor panel, grey-out             | done                            |
| P4    | pre-connect modal, handover, teardown, `attachClient()`       | done                            |
| P5    | `ConnParamsStore`                                             | done                            |
| P6    | this document, hardware verification                          | document done, hardware pending |

## Validation

- `cmake -B build && cmake --build build && ctest --test-dir build` - covers
  `test_ConnParamsStore.cpp` (round-trip, secret handling, section isolation, erase),
  `test_NetScan.cpp` (nmap fixture, IPv4 parsing, subnet derivation),
  `test_ConnectorFactory.cpp` (order, matrix, create-follows-availability, parameter round-trips,
  USB scan termination).
- `pio run -e native-mui` in `standalone-ui` - the build that actually compiles
  `TFTView_320x240.cpp` and `ConnectScreen.cpp` with `HAS_TFT=1`. A green device-ui CMake build
  alone does **not** validate the connect screen.
- `pio run -e t-hmi-mui` - ESP32 target: WiFi STA + TCP client, BLE GAP scan, UART port list,
  lwIP sweep, `xTaskCreateUniversal` worker.
- Native run (X11): no env → picker with three enabled and two greyed connectors;
  `MUI_TTY=/dev/ttyACM0` → no picker (existing path unchanged).
- Hardware: BT scan+connect against a phone-less peer, WiFi scan plus STA/TCP connect to a node
  running the TCP API on 4403, UART to the on-board LoRa MCU, and a `/24` sweep from the T-HMI.

- The ESP32 stage-2 sweep polls the ARP table (10 ms steps, a group ends 60 ms after the last
  reply) and asks the silent addresses a second time before moving on: broadcast ARP requests are
  unacknowledged, so a single lost frame used to hide a live host - a bench run found 7 of the 9
  hosts `arp-scan -l` reported. It no longer confirms hosts by connecting to `wifi.port`; see the
  scanner section above for why that is harmful. The `errno: 104` console noise that used to come
  with a sweep of refused ports is gone with it.

### Reconnect must not drop the association

A dead API socket used to be repaired by re-joining the WiFi network: `teardownLink(true)` backed
off, the backoff restart went through `eLinkIdle`, and `eLinkIdle` called `WiFi.begin()`
unconditionally - which makes the driver leave and rejoin the AP (`STA currently connected.
Disconnecting...`, reason `ASSOC_LEAVE`) and costs 7-8 s. That is not merely slow, it is
self-perpetuating: leaving the AP does not close the TCP socket politely, so the API host keeps its
single PhoneAPI session occupied, and the new connection is dropped a second later - which starts
the next association. A bench run lost the link 1-3 s after every connect for ~90 s. The state
machine now checks `WiFi.status()` before touching the radio (`eLinkIdle` reuses an up station,
`eLinkBackoff` returns to `eLinkApUp` instead of `eLinkIdle`), `teardownLink()` keeps `m_apUp`
truthful after the clean `stop()`, and the endpoint sweep leaves the connected address alone and
stops when a link comes up, so the scan can no longer disturb a live session.

## Deviations And Caveats

- `wifi.host` is an extra parameter beyond the original vocabulary: the ESP32 WiFi connector is a
  TCP client, so it needs a target host.
- `bt.name` is a `list` (filled by the scan); an empty value still means "first `Meshtastic_*`".
- `uart.port` cannot be discovered, so the scan lists the peripherals the chip actually has
  (`SOC_UART_NUM`). This keeps the widget a `list` without inventing a new parameter type.
- The ESP32 `net` scan is a sequential `/24` sweep (200 ms per address, cancel checked per
  address). The planned ARP-table assist is not implemented, so a sweep takes longer than the
  native one. `net.subnet` and the manual host field always remain usable.
- The scan starts automatically when a form is opened for a connector whose scanner is available,
  and the Scan button re-runs it. A connector without a scanner shows the Scan button **disabled**
  with `scanReason()` in the status line - it used to be hidden, which left the `net` form on a host
  without `nmap` with a "Scan subnet" field and no visible way to scan. `nmap` is only needed on
  native; the ESP32 `net` scan is a plain TCP sweep.
- `WLANClient::connect()` blocks until the current stage is up instead of returning as soon as
  the request was queued. It used to return `true` right after setting the request flag, and the
  connect screen (correctly) treated that as a connection - it handed over a client that had not
  even finished associating. One press means one attempt: a failed stage clears the request so the
  reconnect state machine does not keep retrying behind the panel.
- `WLANClient::paramSpec()` tags `wifi.ssid`/`wifi.psk` with stage 0 and `wifi.host`/`wifi.port`
  with stage 1, and `wifi.host` is required: joining a router is not a connection to a node. The
  panel keeps the values of the earlier stages, because saving only what is on screen would drop
  the SSID and key on the second save.
- A failed stage-2 attempt drops the station link (clearing the connect request stops the radio),
  so retrying with another host re-joins first - `waitStage()` adds the association window to the
  socket timeout for that case, and `scanSupported()` checks `WiFi.status()` instead of trusting the
  "station up" flag.
- `WLANClient::task_pump()` stays in `eLinkApUp` while no API host is configured. It used to fall
  through to `eLinkTcp`, which failed on the empty host and backed off, and the backoff restart
  called `WiFi.begin()` again - so every few seconds the just-joined network was dropped and
  rejoined while the endpoint scan was still running (`STA currently connected. Disconnecting...`
  with `no API host configured` in between).
- `WLANClient::connect()` returns `true` straight away when the endpoint is already connected, so
  attaching a handed-over client does not restart the link.
- `SerialClient::init()` is a no-op while its `task_loop` runs. The connect worker calls `init()`
  before `connect()` and `MeshtasticView::init()` → `ViewController::init()` call it again at
  handover, which started a **second and third pump** on the same client: they raced through the
  link state machine, duplicated associations and connected the API socket twice.
- Leave **Scan subnet** blank for automatic discovery. Native uses the first up, non-loopback
  IPv4 interface with a usable netmask; ESP32 uses the connected WiFi station's address and mask.
  Opening the panel uses the displayed settings, and pressing **Scan** uses the current subnet and
  port without requiring a connection host. Clearing a saved override selects automatic again.
  If no local subnet can be determined the panel reports that, rather than `0 found`.
- On both platforms `192.168.178.47/24`, `192.168.178.47/255.255.255.0` and `192.168.178.47`
  select the network base `192.168.178.0` with prefix 24. A malformed prefix or non-contiguous
  mask is rejected. Native passes only the resulting numeric CIDR to `nmap`; use `/32` for a
  single native host. ESP32 retains its fixed sweep of offsets 1 through 253 from the network base
  regardless of prefix.
- `t-hmi-mui` defines neither `HAS_ETHERNET` nor `HAS_WIFI`, so the `net` connector uses
  `WiFiClient` there: the same TCP API over the station link.
- The panel does not manage LVGL input groups (touch only), matching the picker it replaced. A
  keyboard/encoder navigation pass over the connect screen is still open.
- `timer_event_connect_screen` is now a one-shot (`lv_timer_delete()` at entry). As it was written
  upstream the LVGL timer repeated every 3 s and the guard `if (!client)` always matched - `client`
  resolved to `MeshtasticView::eRole::client`, whose value is 0 - so each tick created a second
  connect screen and wired the buttons again.
- The keyboard is the last item of the panel's flex column, so opening it shrinks the scrollable
  parameter area instead of covering the Connect button.
- The keyboard is a panel-local `lv_keyboard`; the generated `objects.keyboard` belongs to the main
  screen, which does not exist yet while the connect screen is up.
- `cmake/Portduino.cmake` now compiles portduino's WiFi library: `EthClient` uses its
  `WiFiClient` socket on native, and the library was only on the include path before, so any
  executable that referenced `EthClient` failed to link.
- `SerialClient::~SerialClient()` now clears the global `instance`, which previously stayed
  dangling after a client was destroyed.
- `TFTView_160x80`, `TFTView_240x240` and `TFTView_480x222` have no connect screen. `ConnectScreen`
  is written view-agnostic (it only needs `ConnectSink` plus the five generated buttons) but is
  only wired into 320x240.

### Panel layout and colours

- The panel is sized `LV_PCT(95)` and centred, capped with `max_width 400` / `max_height 300` -
  exactly like the picker card `obj29` in `generated/ui_320x240/screens.c`. It used to be
  `320x240` at `0,0`, which sits in the top left corner of the `native-mui` window (LVGL sizes a
  screen to the display resolution, and that display is 480x480 while the generated UI is 320x240).
  The same reason made the "Connecting ..." overlay cover only 320x240 of the display; it is now a
  `LV_OBJ_FLAG_FLOATING` child of the panel, so it is ignored by the flex layout and deleted with it.
- `generated/ui_320x240/ui.c` calls `lv_theme_default_init(..., false /* dark */ ...)`, and the app's
  own `Themes::set()` only runs once the config has been received, so while the connect screen is up
  the _light_ LVGL theme is active: every widget that does not set its own colours comes out white
  with dark text and blue buttons. `ConnectScreen.cpp` therefore sets colours explicitly on every
  widget it creates (panel, rows, labels, textareas, dropdowns incl. `LV_PART_ITEMS`, checkbox
  indicator, buttons incl. pressed, keyboard main/items) from the palette of the generated picker:
  panel `0x303030`, field `0x202020`, button `0x606060`/border `0xe6e5b4`, accent `0x67ea94`,
  shadow `0xbbad16`, text `0xf0f0f0`.
- `open()` logs `connect panel: bg=... screen=WxH` once, which shows from the log whether the
  explicit colours resolve and how large the panel became on the running display.
- `ViewController::sendHeartbeat()` and `sendPing()` return early when no client is attached.
  `MeshtasticView::task_handler()` calls `sendHeartbeat()` every 20 s regardless of state, and both
  dereferenced `client` unconditionally - a null `client` used to be unreachable because the boot
  flow always connected before the timer fired, and the connect screen makes it reachable.
- The row label column is 92 px wide so `Serial device` is not clipped; labels use
  `LV_LABEL_LONG_CLIP`.
- `MeshtasticView::init()` now calls `controller->init(this, client)` even when `client` is null, and
  `ViewController::attachClient()` takes the view pointer. `ViewController::view` was only ever
  assigned in `init()`, which upstream always ran because a client existed at startup, but
  `runOnce()` dereferences `view` as soon as a client is connected - the connect screen can hand one
  over later, so the pointer has to be set independently. After the handover the state machine is
  unchanged: `eBootScreenDone` lets `requestConfig()` run, the node's `DeviceUIConfig` triggers
  `setupUIConfig()`/`init_screens()` (which also applies the dark theme), `configCompleted()` and
  `notifyMessagesRestored()` then reach `eRunning`.
- Open: the popup list of a dropdown is a separate object on the top layer, so its container
  background still comes from the active theme - only its rows (`LV_PART_ITEMS`) are styled here.
- Open: the native test binary still cannot reference the generated UI, because
  `file(GLOB_RECURSE sources source/* generated/* ...)` in `CMakeLists.txt` compiles both
  `generated/ui_320x240` and `generated/ui_240x320`, which yields duplicate definitions of
  `add_style_*`/`remove_style_*`. Narrowing the glob to `generated/${GENERATED_VIEW}/*` would allow a
  headless widget-level test of `ConnectScreen`.
