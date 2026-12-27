
#include "input/I2CKeyboardInputDriver.h"
#include "indev/lv_indev_private.h"
#include "input/DiacriticRotation.h"
#include "input/policy/DefaultInputPolicyFactory.h"
#include "input/policy/InputContextState.h"
#include "input/policy/InputPipeline.h"
#include "input/policy/InputSourceRegistry.h"
#include "input/policy/UICommandDispatcher.h"
#include "util/ILog.h"
#include <Arduino.h>
#include <Wire.h>

// for use with input policy processing
static std::shared_ptr<input_policy::InputPipeline> matrixPipeline;
static std::shared_ptr<input_policy::IInputContextProvider> contextProvider;
static std::shared_ptr<input_policy::IUICommandDispatcher> commandDispatcher;

I2CKeyboardInputDriver::KeyboardList I2CKeyboardInputDriver::i2cKeyboardList;

I2CKeyboardInputDriver::I2CKeyboardInputDriver(void) {}

void I2CKeyboardInputDriver::init(void)
{
    keyboard = lv_indev_create();
    lv_indev_set_type(keyboard, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(keyboard, keyboard_read);

    if (!inputGroup) {
        inputGroup = lv_group_create();
        lv_group_set_default(inputGroup);
    }
    lv_indev_set_group(keyboard, inputGroup);
}

bool I2CKeyboardInputDriver::registerI2CKeyboard(I2CKeyboardInputDriver *driver, std::string name, uint8_t address)
{
    auto keyboardDef = std::unique_ptr<KeyboardDefinition>(new KeyboardDefinition{driver, name, address});
    i2cKeyboardList.push_back(std::move(keyboardDef));
    ILOG_INFO("Registered I2C keyboard: %s at address 0x%02X", name.c_str(), address);
    return true;
}

void I2CKeyboardInputDriver::keyboard_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    // Read from all registered keyboards
    for (auto &keyboardDef : i2cKeyboardList) {
        keyboardDef->driver->readKeyboard(keyboardDef->address, indev, data);
        if (data->state == LV_INDEV_STATE_PRESSED) {
            // If any keyboard reports a key press, we stop reading further
            return;
        }
    }
}

// ---------- TDeckKeyboardInputDriver Implementation ----------

TDeckKeyboardInputDriver::TDeckKeyboardInputDriver(uint8_t address)
{
    registerI2CKeyboard(this, "T-Deck Keyboard", address);
}

/******************************************************************
    LV_KEY_NEXT: Focus on the next object
    LV_KEY_PREV: Focus on the previous object
    LV_KEY_ENTER: Triggers LV_EVENT_PRESSED, LV_EVENT_CLICKED, or LV_EVENT_LONG_PRESSED etc. events
    LV_KEY_UP: Increase value or move upwards
    LV_KEY_DOWN: Decrease value or move downwards
    LV_KEY_RIGHT: Increase value or move to the right
    LV_KEY_LEFT: Decrease value or move to the left
    LV_KEY_ESC: Close or exit (E.g. close a Drop down list)
    LV_KEY_DEL: Delete (E.g. a character on the right in a Text area)
    LV_KEY_BACKSPACE: Delete a character on the left (E.g. in a Text area)
    LV_KEY_HOME: Go to the beginning/top (E.g. in a Text area)
    LV_KEY_END: Go to the end (E.g. in a Text area)

    LV_KEY_UP        = 17,  // 0x11
    LV_KEY_DOWN      = 18,  // 0x12
    LV_KEY_RIGHT     = 19,  // 0x13
    LV_KEY_LEFT      = 20,  // 0x14
    LV_KEY_ESC       = 27,  // 0x1B
    LV_KEY_DEL       = 127, // 0x7F
    LV_KEY_BACKSPACE = 8,   // 0x08
    LV_KEY_ENTER     = 10,  // 0x0A, '\n'
    LV_KEY_NEXT      = 9,   // 0x09, '\t'
    LV_KEY_PREV      = 11,  // 0x0B, '
    LV_KEY_HOME      = 2,   // 0x02, STX
    LV_KEY_END       = 3,   // 0x03, ETX
*******************************************************************/

void TDeckKeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    uint32_t keyValue = 0;
    uint8_t bytes = Wire.requestFrom(address, (uint8_t)1);
    if (Wire.available() > 0 && bytes > 0) {
        keyValue = Wire.read();
        // ignore empty reads and keycode 224(E0, shift-0 on T-Deck) which causes internal issues
        if (keyValue != 0x00 && keyValue != 0xE0) {
            data->state = LV_INDEV_STATE_PRESSED;
            ILOG_DEBUG("key press value: %d", (int)keyValue);

            switch (keyValue) {
            case 0x0D:
                keyValue = LV_KEY_ENTER;
                break;
            case 0x04: // SHIFT-$
                keyValue = LV_KEY_CUSTOM_DIACRITIC;
                break;
            default:
                break;
            }
        } else {
            data->state = LV_INDEV_STATE_RELEASED;
        }
    }
    data->key = (uint32_t)keyValue;
}

// ---------- TCA8418 Register Definitions ----------
#define TCA8418_REG_CFG 0x01
#define TCA8418_REG_INT_STAT 0x02
#define TCA8418_REG_KEY_LCK_EC 0x03
#define TCA8418_REG_KEY_EVENT_A 0x04
#define TCA8418_REG_KP_GPIO_1 0x1D
#define TCA8418_REG_KP_GPIO_2 0x1E
#define TCA8418_REG_KP_GPIO_3 0x1F
#define TCA8418_REG_GPIO_DIR_1 0x23
#define TCA8418_REG_GPIO_DIR_2 0x24
#define TCA8418_REG_GPIO_DIR_3 0x25
#define TCA8418_REG_GPI_EM_1 0x20
#define TCA8418_REG_GPI_EM_2 0x21
#define TCA8418_REG_GPI_EM_3 0x22
#define TCA8418_REG_GPIO_INT_LVL_1 0x26
#define TCA8418_REG_GPIO_INT_LVL_2 0x27
#define TCA8418_REG_GPIO_INT_LVL_3 0x28
#define TCA8418_REG_GPIO_INT_EN_1 0x1A
#define TCA8418_REG_GPIO_INT_EN_2 0x1B
#define TCA8418_REG_GPIO_INT_EN_3 0x1C
#define TCA8418_REG_DEBOUNCE_DIS_1 0x29
#define TCA8418_REG_DEBOUNCE_DIS_2 0x2A
#define TCA8418_REG_DEBOUNCE_DIS_3 0x2B

// Helper to write a register
static void tca8418WriteReg(uint8_t address, uint8_t reg, uint8_t value)
{
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(value);
    Wire.endTransmission();
}

// Helper to read a register
static uint8_t tca8418ReadReg(uint8_t address, uint8_t reg)
{
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.endTransmission();
    Wire.requestFrom(address, (uint8_t)1);
    if (Wire.available()) {
        return Wire.read();
    }
    return 0;
}

// ---------- TCA8418KeyboardInputDriver Implementation ----------

static uint8_t tca8418Address = 0x34;

TCA8418KeyboardInputDriver::TCA8418KeyboardInputDriver(uint8_t address)
{
    tca8418Address = address;
    registerI2CKeyboard(this, "TCA8418 Keyboard", address);
}

void TCA8418KeyboardInputDriver::init(void)
{
    I2CKeyboardInputDriver::init();

    // Initialize TCA8418 - set up keyboard matrix
    ILOG_DEBUG("TCA8418 init at address 0x%02X", tca8418Address);

    // Set all GPIO pins to input
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_DIR_1, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_DIR_2, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_DIR_3, 0x00);

    // Add all pins to key events
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPI_EM_1, 0xFF);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPI_EM_2, 0xFF);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPI_EM_3, 0xFF);

    // Set all pins to falling edge interrupts
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_LVL_1, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_LVL_2, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_LVL_3, 0x00);

    // Enable interrupts for all pins
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_EN_1, 0xFF);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_EN_2, 0xFF);
    tca8418WriteReg(tca8418Address, TCA8418_REG_GPIO_INT_EN_3, 0xFF);

    // Enable debounce
    tca8418WriteReg(tca8418Address, TCA8418_REG_DEBOUNCE_DIS_1, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_DEBOUNCE_DIS_2, 0x00);
    tca8418WriteReg(tca8418Address, TCA8418_REG_DEBOUNCE_DIS_3, 0x00);

    // Flush any pending key events
    while (tca8418ReadReg(tca8418Address, TCA8418_REG_KEY_EVENT_A) != 0) {
        // Keep reading until FIFO is empty
    }

    // Clear interrupt status
    tca8418WriteReg(tca8418Address, TCA8418_REG_INT_STAT, 0x03);

    // Enable key event interrupt (critical for key FIFO to work)
    uint8_t cfg = tca8418ReadReg(tca8418Address, TCA8418_REG_CFG);
    cfg |= 0x01; // KE_IEN - Key events interrupt enable
    tca8418WriteReg(tca8418Address, TCA8418_REG_CFG, cfg);

    ILOG_INFO("TCA8418 keyboard initialized (CFG=0x%02X)", cfg);
}

void TCA8418KeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = 0;

    // Read key count from KEY_LCK_EC register (bits 0-3)
    Wire.beginTransmission(address);
    Wire.write(TCA8418_REG_KEY_LCK_EC);
    Wire.endTransmission();
    Wire.requestFrom(address, (uint8_t)1);
    if (Wire.available()) {
        uint8_t keyCount = Wire.read() & 0x0F;
        if (keyCount > 0) {
            // Read key event from FIFO
            Wire.beginTransmission(address);
            Wire.write(TCA8418_REG_KEY_EVENT_A);
            Wire.endTransmission();
            Wire.requestFrom(address, (uint8_t)1);
            if (Wire.available()) {
                uint8_t keyEvent = Wire.read();
                uint8_t keyCode = keyEvent & 0x7F;
                bool pressed = (keyEvent & 0x80) != 0;

                if (pressed && keyCode > 0) {
                    data->state = LV_INDEV_STATE_PRESSED;
                    data->key = keyCode; // Will be mapped by subclass
                    ILOG_DEBUG("TCA8418 key event: code=%d pressed=%d", keyCode, pressed);
                }
            }
        }
    }
}

// ---------- TLoraPagerKeyboardInputDriver Implementation ----------

// T-Pager keyboard layout: 4 rows x 10 columns = 31 keys
// Key mapping from TCA8418 key codes to characters [normal, shift, sym]
static const char TLoraPagerKeyMap[31][3] = {
    {'q', 'Q', '1'},    // Key 1
    {'w', 'W', '2'},    // Key 2
    {'e', 'E', '3'},    // Key 3
    {'r', 'R', '4'},    // Key 4
    {'t', 'T', '5'},    // Key 5
    {'y', 'Y', '6'},    // Key 6
    {'u', 'U', '7'},    // Key 7
    {'i', 'I', '8'},    // Key 8
    {'o', 'O', '9'},    // Key 9
    {'p', 'P', '0'},    // Key 10
    {'a', 'A', '*'},    // Key 11
    {'s', 'S', '/'},    // Key 12
    {'d', 'D', '+'},    // Key 13
    {'f', 'F', '-'},    // Key 14
    {'g', 'G', '='},    // Key 15
    {'h', 'H', ':'},    // Key 16
    {'j', 'J', '\''},   // Key 17
    {'k', 'K', '"'},    // Key 18
    {'l', 'L', '@'},    // Key 19
    {0x0D, 0x09, 0x0A}, // Key 20: Enter, Tab (shift), Enter (sym)
    {0, 0, 0},          // Key 21: Sym modifier (no output)
    {'z', 'Z', '_'},    // Key 22
    {'x', 'X', '$'},    // Key 23
    {'c', 'C', ';'},    // Key 24
    {'v', 'V', '?'},    // Key 25
    {'b', 'B', '!'},    // Key 26
    {'n', 'N', ','},    // Key 27
    {'m', 'M', '.'},    // Key 28
    {0, 0, 0},          // Key 29: Shift modifier (no output)
    {0x08, 0x08, 0x1B}, // Key 30: Backspace, Backspace (shift), ESC (sym)
    {' ', ' ', ' '}     // Key 31: Space
};

// Modifier key indices (0-based)
static const uint8_t MODIFIER_SYM_KEY = 20;   // Key 21
static const uint8_t MODIFIER_SHIFT_KEY = 28; // Key 29

// Modifier state (sticky toggles)
static uint8_t modifierState = 0; // 0=normal, 1=shift, 2=sym

TLoraPagerKeyboardInputDriver::TLoraPagerKeyboardInputDriver(uint8_t address) : TCA8418KeyboardInputDriver(address)
{
    // Don't register here - parent TCA8418KeyboardInputDriver already registers
}

void TLoraPagerKeyboardInputDriver::init(void)
{
    TCA8418KeyboardInputDriver::init();

    // Set up T-Pager keyboard matrix: 4 rows x 10 columns
    // Rows 0-3 (bits 0-3 in KP_GPIO_1)
    tca8418WriteReg(tca8418Address, TCA8418_REG_KP_GPIO_1, 0x0F);
    // Columns 0-7 (bits 0-7 in KP_GPIO_2)
    tca8418WriteReg(tca8418Address, TCA8418_REG_KP_GPIO_2, 0xFF);
    // Columns 8-9 (bits 0-1 in KP_GPIO_3)
    tca8418WriteReg(tca8418Address, TCA8418_REG_KP_GPIO_3, 0x03);

    ILOG_INFO("TLoraPagerKeyboardInputDriver initialized (4x10 matrix)");
}

void TLoraPagerKeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = 0;

    // read key count from KEY_LCK_EC register (bits 0-3)
    Wire.beginTransmission(address);
    Wire.write(TCA8418_REG_KEY_LCK_EC);
    Wire.endTransmission();
    Wire.requestFrom(address, (uint8_t)1);
    if (Wire.available()) {
        uint8_t keyCount = Wire.read() & 0x0F;

        if (keyCount > 0) {
            // read key event from FIFO
            // ILOG_DEBUG("keycount: %d", keyCount);
            Wire.beginTransmission(address);
            Wire.write(TCA8418_REG_KEY_EVENT_A);
            Wire.endTransmission();
            Wire.requestFrom(address, (uint8_t)1);
            if (Wire.available()) {
                uint8_t keyEvent = Wire.read();
                uint8_t keyCode = keyEvent & 0x7F;
                bool pressed = (keyEvent & 0x80) != 0;
                // ILOG_DEBUG("keyCount: %d, keyEvent: %02x, keyCode: %02x, pressed:%d", (int)keyCount, (int)keyEvent,
                // (int)keyCode, (int)pressed);

                if (pressed && keyCode > 0 && keyCode <= 31) {
                    uint8_t keyIndex = keyCode - 1;

                    // check for modifier keys
                    if (keyIndex == MODIFIER_SHIFT_KEY) {
                        // toggle shift modifier
                        modifierState = (modifierState == 1) ? 0 : 1;
                        // ILOG_DEBUG("T-Pager: Shift toggled, modifierState=%d", modifierState);
                        return;
                    }
                    if (keyIndex == MODIFIER_SYM_KEY) {
                        // toggle sym modifier
                        modifierState = (modifierState == 2) ? 0 : 2;
                        // ILOG_DEBUG("T-Pager: Sym toggled, modifierState=%d altHeld=%d", modifierState, modifierState == 2);
                        return;
                    }

                    // get character based on modifier state
                    char keyChar = TLoraPagerKeyMap[keyIndex][modifierState];

                    if (keyChar != 0) {
                        data->state = LV_INDEV_STATE_PRESSED;

                        // map special keys to LVGL key codes
                        switch (keyChar) {
                        case 0x0A: // Enter
                        case 0x0D: // Enter
                            if (modifierState == 2)
                                data->key = LV_KEY_ENTER;
                            else
                                data->key = 0x0D;
                            break;
                        case 0x09: // Tab
                            data->key = LV_KEY_NEXT;
                            break;
                        case 0x08: // Backspace
                            if (modifierState == 2)
                                data->key = LV_KEY_ESC;
                            else
                                data->key = LV_KEY_BACKSPACE;
                            break;
                        case 0x1B: // ESC
                            data->key = LV_KEY_ESC;
                            break;
                        default:
                            data->key = (uint32_t)keyChar;
                            break;
                        }
                        // ILOG_DEBUG("T-Pager key: code=%d mod=%d char='%c' lvkey=%d", keyCode, modifierState, keyChar,
                        // data->key);

                        // clear modifier after a regular key press (one-shot behavior)
                        modifierState = 0;
                    }
                }
            }
        }
    }
}

// ---------- TDeckProKeyboardInputDriver Implementation ----------

TDeckProKeyboardInputDriver::TDeckProKeyboardInputDriver(uint8_t address) : TCA8418KeyboardInputDriver(address)
{
    registerI2CKeyboard(this, "T-Deck Pro Keyboard", address);
}

void TDeckProKeyboardInputDriver::init(void)
{
    // additional initialization for TLora-Pager if needed
    TCA8418KeyboardInputDriver::init();
}

void TDeckProKeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    // TODO
    char keyValue = 0;
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = (uint32_t)keyValue;
}

// ---------- BBQ10KeyboardInputDriver Implementation ----------

BBQ10KeyboardInputDriver::BBQ10KeyboardInputDriver(uint8_t address)
{
    registerI2CKeyboard(this, "BBQ10 Keyboard", address);
}

void BBQ10KeyboardInputDriver::init(void)
{
    I2CKeyboardInputDriver::init();
    // additional initialization for BBQ10 if needed
}

void BBQ10KeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    char keyValue = 0;
    uint8_t bytes = Wire.requestFrom(address, (uint8_t)1);
    if (Wire.available() > 0 && bytes > 0) {
        keyValue = Wire.read();
        // ignore empty reads and keycode 224(E0, shift-0 on T-Deck) which causes internal issues
        if (keyValue != (char)0x00 && keyValue != (char)0xE0) {
            data->state = LV_INDEV_STATE_PRESSED;
            ILOG_DEBUG("key press value: %d", (int)keyValue);

            switch (keyValue) {
            case 0x0D:
                keyValue = LV_KEY_ENTER;
                break;
            default:
                break;
            }
        } else {
            data->state = LV_INDEV_STATE_RELEASED;
        }
    }
    data->key = (uint32_t)keyValue;
}

// ---------- CardKBInputDriver Implementation ----------

CardKBInputDriver::CardKBInputDriver(uint8_t address, TwoWire &wire_) : wire(wire_)
{
    registerI2CKeyboard(this, "Card Keyboard", address);
}

void CardKBInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    uint32_t keyValue = 0;
    const uint8_t bytes = wire.requestFrom(address, (uint8_t)1);
    if (wire.available() > 0 && bytes > 0) {
        keyValue = wire.read();
        // ignore empty reads and keycode 224 which causes internal issues
        if (keyValue != 0x00 && keyValue != 0xE0) {
            data->state = LV_INDEV_STATE_PRESSED;
            ILOG_DEBUG("key press value: %d", (int)keyValue);

            switch (keyValue) {
            case 0x0D:
                keyValue = LV_KEY_ENTER;
                break;
            case 0xB4:
                keyValue = LV_KEY_LEFT;
                break;
            case 0xB5:
                keyValue = LV_KEY_UP;
                break;
            case 0xB6:
                keyValue = LV_KEY_DOWN;
                break;
            case 0xB7:
                keyValue = LV_KEY_RIGHT;
                break;
            case 0x99: // Fn+UP
                keyValue = LV_KEY_HOME;
                break;
            case 0xA4: // Fn+DOWN
                keyValue = LV_KEY_END;
                break;
            case 0x8B: // Fn+BS
                keyValue = LV_KEY_DEL;
                break;
            case 0x8C: // Fn+TAB
                keyValue = LV_KEY_PREV;
                break;
            case 0xA3: // Fn+ENTER
                // simulate a long press on Fn+ENTER (see indev_keypad_proc() in indev.c)
                indev->wait_until_release = 0;
                indev->pr_timestamp = lv_tick_get() - indev->long_press_time - 1;
                indev->long_pr_sent = 0;
                indev->keypad.last_state = LV_INDEV_STATE_PRESSED;
                indev->keypad.last_key = LV_KEY_ENTER;
                keyValue = LV_KEY_ENTER;
                break;
            default:
                break;
            }
        } else {
            data->state = LV_INDEV_STATE_RELEASED;
        }
    }
    data->key = (uint32_t)keyValue;
}

// ---------- MPR121KeyboardInputDriver Implementation ----------

MPR121KeyboardInputDriver::MPR121KeyboardInputDriver(uint8_t address)
{
    registerI2CKeyboard(this, "MPR121 Keyboard", address);
}

void MPR121KeyboardInputDriver::init(void)
{
    I2CKeyboardInputDriver::init();
    // Additional initialization for MPR121 if needed
}

void MPR121KeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    char keyValue = 0;
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = (uint32_t)keyValue;
}

// ---------- TM9KeyboardInputDriver Implementation ----------

const input_policy::InputCapabilities TM9Capabilities = {
    true,  // hasArrowKeys
    false, // hasTabKey
    true,  // hasHomeKey
    true,  // hasEndKey
    true,  // hasPgUpPgDownKeys
    true,  // hasCancelKey
    true,  // hasEnterKey
    true,  // hasModifiers
    false, // supportsLongPress - TM9 firmware reports long presses as distinct key codes (0x87, 0xA3)
    false, // supportsRepeat
    true   // supportsTextEntry
};

TM9KeyboardInputDriver::TM9KeyboardInputDriver(uint8_t address, TwoWire &wire_) : wire(wire_)
{
    registerI2CKeyboard(this, "TM9 Keyboard", address);
}

void TM9KeyboardInputDriver::init(void)
{
    I2CKeyboardInputDriver::init();

    if (!contextProvider) {
        contextProvider = std::shared_ptr<input_policy::IInputContextProvider>(&input_policy::InputContextState::instance(),
                                                                               [](input_policy::IInputContextProvider *) {});
    }

    if (!commandDispatcher) {
        commandDispatcher = std::shared_ptr<input_policy::IUICommandDispatcher>(&input_policy::UICommandDispatcher::instance(),
                                                                                [](input_policy::IUICommandDispatcher *) {});
    }

    if (!matrixPipeline) {
        input_policy::InputSourceRegistry registry;
        input_policy::DefaultInputPolicyFactory factory;
        auto result = factory.build(registry, contextProvider, commandDispatcher);

        matrixPipeline =
            std::make_shared<input_policy::InputPipeline>(result.bindingResolver, contextProvider, commandDispatcher);
        matrixPipeline->setPolicyChain(std::move(result.chain));
    }
}

void TM9KeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    // Always drain the hardware key register on every call to avoid missing rapid presses.
    // The TM9 keyboard stores one event-byte per press in register 0x01; a second press before
    // the next LVGL poll would overwrite it if we skipped the read while the queue is non-empty.
    wire.beginTransmission(address);
    wire.write(0x01);
    if (wire.endTransmission(false) == 0) {
        uint8_t bytes = wire.requestFrom(address, 1);
        if (wire.available() > 0 && bytes > 0) {
            uint32_t keyValue = wire.read();
            if (keyValue != 0x00) {
                lv_disp_trig_activity(NULL);
                bool isSyntheticLongPress = false;
                ILOG_DEBUG("key press value: 0x%02X", keyValue);

                switch (keyValue) {
                case 0x0D: // Enter
                    keyValue = LV_KEY_ENTER;
                    break;
                case 0x81: // Chat boxes
                    keyValue = 0x100;
                    break;
                case 0x82: // Home
                    keyValue = 0x101;
                    break;
                case 0x83: // Preset -> quick chat
                    keyValue = 0x102;
                    break;
                case 0x84: // location -> send ping
                    keyValue = 0x103;
                    break;
                case 0x85: // MAP
                    keyValue = 0x104;
                    break;
                case 0x86: // BACK
                    keyValue = LV_KEY_ESC;
                    break;
                case 0x87: // long-press location -> toggle GPS
                    keyValue = 0x105;
                    break;
                case 0x88:
                    keyValue = LV_KEY_CUSTOM_DIACRITIC;
                    break;
                case 0xB4: // Left
                    keyValue = LV_KEY_LEFT;
                    break;
                case 0xB5: // Up
                    keyValue = LV_KEY_UP;
                    break;
                case 0xB6: // Down
                    keyValue = LV_KEY_DOWN;
                    break;
                case 0xB7: // Right
                    keyValue = LV_KEY_RIGHT;
                    break;
                case 0x08: // Del
                    keyValue = LV_KEY_BACKSPACE;
                    break;
                case 0xA3: // LONG ENTER - firmware-reported long press
                    isSyntheticLongPress = true;
                    keyValue = LV_KEY_ENTER;
                    break;
                default:
                    break;
                }

                if (keyValue != 0) {
                    uint32_t outKey = keyValue;
                    bool enqueue = true;

                    if (matrixPipeline) {
                        input_policy::InputEvent event{};
                        event.sourceId = "TM9_keyboard";
                        event.rawKeyCode = keyValue;
                        event.resolvedKeyCode = keyValue;
                        event.pressKind =
                            isSyntheticLongPress ? input_policy::PressKind::LongPress : input_policy::PressKind::Press;
                        event.timestampMs = millis();

                        std::vector<input_policy::InputEvent> output;
                        bool forward = matrixPipeline->process(event, TM9Capabilities, output);
                        if (!forward || output.empty()) {
                            enqueue = false; // consumed as a UI command
                        } else {
                            const auto &outEvent = output.front();
                            outKey = outEvent.resolvedKeyCode != 0 ? outEvent.resolvedKeyCode : outEvent.rawKeyCode;
                            if (outKey == 0)
                                enqueue = false;
                        }
                    }

                    if (enqueue) {
                        pendingEvents.push({outKey, LV_INDEV_STATE_PRESSED, isSyntheticLongPress});
                        pendingEvents.push({outKey, LV_INDEV_STATE_RELEASED, false});
                    }
                }
            }
        }
    }

    // Drain the queue: deliver one event and ask LVGL to re-invoke immediately if
    // more remain. Both PRESSED and RELEASED complete within the same timer tick.
    if (!pendingEvents.empty()) {
        const auto &ev = pendingEvents.front();
        if (ev.isSyntheticLongPress && ev.state == LV_INDEV_STATE_PRESSED && indev != nullptr) {
            // Backdate pr_timestamp so LVGL fires LV_EVENT_LONG_PRESSED on this very cycle
            indev->wait_until_release = 0;
            indev->pr_timestamp = lv_tick_get() - indev->long_press_time - 1;
            indev->long_pr_sent = 0;
            indev->keypad.last_state = LV_INDEV_STATE_PRESSED;
            indev->keypad.last_key = LV_KEY_ENTER;
        }
        data->key = ev.key;
        data->state = ev.state;
        pendingEvents.pop();
        data->continue_reading = !pendingEvents.empty();
    } else {
        data->key = 0;
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

#ifdef HAS_STC8H_KB
// ---------- STC8HKeyboardInputDriver Implementation ----------

#define STC8_REG_ADDR_MATRIX_KEY 0x05

#ifndef KB_INT
#define KB_INT 12
#endif

#ifndef PIN_LED
#define PIN_LED 13
#endif

#ifndef KB_LED
#define KB_LED 46
#endif

volatile bool STC8HKeyboardInputDriver::keyEvent = false;

const input_policy::InputCapabilities matrixCapabilities = {
    true,  // hasArrowKeys
    false, // hasTabKey
    false, // hasHomeKey
    false, // hasEndKey
    false, // hasPgUpPgDownKeys
    false, // hasCancelKey
    true,  // hasEnterKey
    true,  // hasModifiers
    false, // supportsLongPress
    false, // supportsRepeat
    true   // supportsTextEntry
};

STC8HKeyboardInputDriver::STC8HKeyboardInputDriver(uint8_t address, TwoWire &wire_) : wire(wire_)
{
    registerI2CKeyboard(this, "STC8H Keyboard", address);
}

void STC8HKeyboardInputDriver::init(void)
{
    I2CKeyboardInputDriver::init();

    pinMode(KB_INT, INPUT);
    pinMode(KB_LED, OUTPUT);
    attachInterrupt(KB_INT, [] { keyEvent = true; }, FALLING);

    if (!contextProvider) {
        contextProvider = std::shared_ptr<input_policy::IInputContextProvider>(&input_policy::InputContextState::instance(),
                                                                               [](input_policy::IInputContextProvider *) {});
    }
    if (!commandDispatcher) {
        commandDispatcher = std::shared_ptr<input_policy::IUICommandDispatcher>(&input_policy::UICommandDispatcher::instance(),
                                                                                [](input_policy::IUICommandDispatcher *) {});
    }
    if (!matrixPipeline) {
        // Use factory to build pipeline with capability-driven policy composition
        input_policy::InputSourceRegistry registry;
        input_policy::DefaultInputPolicyFactory factory;
        auto result = factory.build(registry, contextProvider, commandDispatcher);

        matrixPipeline =
            std::make_shared<input_policy::InputPipeline>(result.bindingResolver, contextProvider, commandDispatcher);
        matrixPipeline->setPolicyChain(std::move(result.chain));
    }
}

uint8_t STC8HKeyboardInputDriver::readRegister(uint8_t address, uint8_t reg)
{
    wire.beginTransmission(address);
    wire.write(reg);
    if (wire.endTransmission(false) != 0)
        return 0xFF;
    if (wire.requestFrom(address, (uint8_t)1) != 1)
        return 0xFF;
    return wire.read();
}

void STC8HKeyboardInputDriver::readKeyboard(uint8_t address, lv_indev_t *indev, lv_indev_data_t *data)
{
    uint32_t keyValue = 0;
    if (keyEvent) {
        keyEvent = false;
        uint8_t bytes = readRegister(address, STC8_REG_ADDR_MATRIX_KEY);
        if (bytes != 0xFF) {
            keyValue = bytes;
            data->state = LV_INDEV_STATE_PRESSED;
            ILOG_DEBUG("key press value: %d", keyValue);
            switch (keyValue) {
            case 0x0D:
                keyValue = LV_KEY_ENTER;
                break;
            case 0x82: // home
                keyValue = 0x101;
                break;
            case 0x83: // time -> chat
                keyValue = 0x100;
                break;
            case 0x85: // location -> map
                keyValue = 0x102;
                break;
            case 0x88: // light, speaker, ... (= bug)
                keyValue = 0;
                data->state = LV_INDEV_STATE_RELEASED;
                digitalWrite(KB_LED, !digitalRead(KB_LED));
                break;
            case 0xb5: // Up
                keyValue = LV_KEY_UP;
                break;
            case 0xb4: // Left
                keyValue = LV_KEY_LEFT;
                break;
            case 0xb6: // Down
                keyValue = LV_KEY_DOWN;
                break;
            case 0xb7: // Right
                keyValue = LV_KEY_RIGHT;
                break;
            default:
                break;
            }
        } else {
            data->state = LV_INDEV_STATE_RELEASED;
        }
    }
    data->key = (uint32_t)keyValue;

    if (data->key != 0 && matrixPipeline) {
        input_policy::InputEvent event{};
        event.sourceId = "stc8";
        event.rawKeyCode = data->key;
        event.resolvedKeyCode = data->key;
        event.pressKind =
            (data->state == LV_INDEV_STATE_PRESSED) ? input_policy::PressKind::Press : input_policy::PressKind::Release;
        event.timestampMs = millis();

        ILOG_DEBUG("[KeyMatrix] Raw event: key=0x%x state=%s", data->key,
                   data->state == LV_INDEV_STATE_PRESSED ? "PRESSED" : "RELEASED");

        std::vector<input_policy::InputEvent> output;
        bool forward = matrixPipeline->process(event, matrixCapabilities, output);
        if (!forward || output.empty()) {
            ILOG_DEBUG("[KeyMatrix] Pipeline consumed event, not forwarding");
            data->key = 0;
            data->state = LV_INDEV_STATE_RELEASED;
            return;
        }

        const auto &outEvent = output.front();
        uint32_t outKey = outEvent.resolvedKeyCode != 0 ? outEvent.resolvedKeyCode : outEvent.rawKeyCode;
        if (outKey == 0) {
            ILOG_DEBUG("[KeyMatrix] No output key from pipeline");
            data->key = 0;
            data->state = LV_INDEV_STATE_RELEASED;
            return;
        }

        ILOG_DEBUG("[KeyMatrix] Pipeline output: key=0x%x state=%s (remapped from 0x%x)", outKey,
                   outEvent.pressKind == input_policy::PressKind::Press ? "PRESSED" : "RELEASED", data->key);
        data->state = (outEvent.pressKind == input_policy::PressKind::Release) ? LV_INDEV_STATE_RELEASED : LV_INDEV_STATE_PRESSED;
        data->key = outKey;
    }
}
#endif