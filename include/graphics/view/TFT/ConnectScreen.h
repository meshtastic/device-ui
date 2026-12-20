#pragma once

#include "comms/ConnectorFactory.h"
#include "comms/IConfigurableParams.h"
#include "comms/ScanWorker.h"
#include "lvgl.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

class IClientBase;

/**
 * @brief What the host view has to provide for the connect screen.
 *
 * Kept deliberately small so the widget does not need to know about TFTView:
 * the view only has to load another screen and take ownership of a client that
 * is already connected.
 */
class ConnectSink
{
  public:
    virtual ~ConnectSink() = default;
    // ownership of the connected client moves to the sink
    virtual void onClientReady(IClientBase *client) = 0;
    // must be called before the connect screen object is deleted: show progress while the
    // config of the new client is loaded, naming the endpoint that was just reached
    virtual void requestConnectingScreen(const char *target) = 0;
};

/**
 * @brief Connection picker plus descriptor driven parameter panel.
 *
 * attach() wires the five generated buttons of the connect screen and greys out
 * the connectors that are not compiled in. open(kind) creates a client through
 * ConnectorFactory, builds a panel from its paramSpec() and lets the user scan
 * for endpoints. OK pre-connects in a worker thread; only a connected client is
 * handed to the sink, and the connect screen is then destroyed for good.
 *
 * A connector whose stageCount() is greater than one is walked through its stages:
 * only the current stage's parameters are shown, OK brings that stage up, and the
 * panel then rebuilds itself for the next stage and scans again - WLAN joins the
 * access point first and only afterwards can the endpoint on that network be
 * discovered and reached. The back button steps one stage back.
 *
 * All LVGL work happens on the UI thread: tick() polls the client's scan worker
 * and the connect worker and applies their results. The workers never touch
 * LVGL. Like the picker it replaces, the panel is driven by touch only - the
 * generated connect screen has no input group, so no group is managed here.
 */
class ConnectScreen
{
  public:
    explicit ConnectScreen(ConnectSink &sink);
    ~ConnectScreen();

    ConnectScreen(const ConnectScreen &) = delete;
    ConnectScreen &operator=(const ConnectScreen &) = delete;

    // wire the generated picker buttons of objects.connect_screen
    void attach(void);
    void open(const std::string &kind);
    // drop the parameter panel, keep the picker
    void close(void);
    // UI thread poll; after a successful handover handedOver() is true
    void tick(void);
    bool handedOver(void) const { return handoverDone; }
    bool busy(void) const { return connecting; }

  private:
    struct Field {
        ParamSpec spec{};
        lv_obj_t *area = nullptr;     // textarea for text/secret/integer
        lv_obj_t *dropdown = nullptr; // widget for list
        std::string listValue;        // value behind the selected dropdown option
    };

    // stable user_data for the generated picker buttons
    struct PickerTag {
        ConnectScreen *self = nullptr;
        const ConnectorFactory::Info *info = nullptr;
    };

    static void pickerCallback(lv_event_t *e);
    static void endpointCallback(lv_event_t *e);
    static void scanCallback(lv_event_t *e);
    static void okCallback(lv_event_t *e);
    static void cancelButtonCallback(lv_event_t *e);
    static void connectCancelCallback(lv_event_t *e);
    static void focusCallback(lv_event_t *e);
    static void keyboardCallback(lv_event_t *e);

    void buildRow(lv_obj_t *parent, const ParamSpec &spec, const std::string &value, bool asEndpoint);
    // (re)build the parameter rows of the current stage
    void buildForm(void);
    void startStageScan(void);
    void updateScanButton(void);
    void updateActionLabel(void);
    void previousStage(void);
    void collectParams(NVL &values) const;
    void applyEndpoint(size_t index);
    void setEndpointOptions(const std::vector<ScanResult> &results);
    // key and current value of the parameter the endpoint chooser represents
    bool endpointSelection(std::string &key, std::string &value) const;
    // stored values of the finished stages, overwritten by what is on screen now
    NVL mergedValues(void) const;
    // endpoint shown on the boot screen while its config is loaded
    std::string connectTargetText(void) const;
    void setStatus(const char *text, bool isError);
    void setFormEnabled(bool enabled);
    void destroyPanel(void);
    void destroyPending(void);
    void finishConnect(void);
    void showKeyboardFor(lv_obj_t *textarea);
    void hideKeyboard(void);
    void detachPointers(void);

    ConnectSink &sink;
    std::string kind;
    const char *kindLabel = "";

    lv_obj_t *panel = nullptr;
    lv_obj_t *titleArea = nullptr;
    lv_obj_t *endpoint = nullptr;
    lv_obj_t *endpointLabel = nullptr;
    lv_obj_t *scanButton = nullptr;
    lv_obj_t *status = nullptr;
    lv_obj_t *content = nullptr;
    lv_obj_t *remember = nullptr;
    lv_obj_t *buttons = nullptr;
    lv_obj_t *okButton = nullptr;
    lv_obj_t *okLabel = nullptr;
    lv_obj_t *cancelButton = nullptr;
    lv_obj_t *keyboard = nullptr;
    lv_obj_t *connectPanel = nullptr;
    lv_obj_t *connectLabel = nullptr;
    lv_obj_t *hint = nullptr;

    std::array<PickerTag, 5> pickerTags;
    std::vector<Field> fields;
    int endpointField = -1; // field index served by the endpoint dropdown
    std::vector<ScanResult> results;
    std::unique_ptr<IClientBase> pending;
    // values entered so far: a staged connector only shows the current stage's parameters
    NVL values;
    uint8_t stage = 0;
    uint8_t stageTotal = 1;
    ScanWorker connectJob;
    bool connecting = false;
    bool scanning = false;
    bool cancelRequested = false;
    bool handoverDone = false;
};
