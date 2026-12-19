#pragma once

#include "comms/IConfigurableParams.h"

#include <string>

namespace fs
{
class FS;
}

/**
 * @brief Persistent connector parameters (/conn_params.ini).
 *
 * One `[kind]` section per connector, `key=value` lines below it. Written
 * through the shared `persistentFS` reference, so the same code runs on native
 * (PortduinoFS) and ESP32 (LittleFS) without a new platform abstraction.
 *
 * Flash is plaintext: keys reported by isSecretKey() are only written when the
 * panel's "Remember" checkbox is set.
 */
class ConnParamsStore
{
  public:
    static constexpr const char *PATH = "/conn_params.ini";

    // stored values for a connector, empty if nothing was saved
    static NVL load(const std::string &kind);

    // replaces the section for a connector; secrets are dropped unless remember is set
    static bool save(const std::string &kind, const NVL &values, const std::vector<ParamSpec> &specs, bool remember);

    // remove a connector's section (back to defaults)
    static void erase(const std::string &kind);

    static bool isSecretKey(const char *key);

    // test hook: write/read a specific file instead of persistentFS
    static NVL load(const std::string &kind, fs::FS &fs);
    static bool save(const std::string &kind, const NVL &values, const std::vector<ParamSpec> &specs, bool remember, fs::FS &fs);

  private:
    struct Section {
        std::string name;
        NVL entries;
    };

    static bool readAll(std::string &content, fs::FS &fs);
    static bool writeAll(const std::string &content, fs::FS &fs);
    static std::vector<Section> parse(const std::string &content);
    static std::string format(const std::vector<Section> &sections);
};
