#pragma once

#include <functional>
#include <stddef.h>
#include <string>
#include <vector>

/**
 * Read-only access to layout assets (XML, SVG). Returned data is NUL-terminated
 * and stays valid for the lifetime of the program, so it can be used as an image/SVG cache key.
 */
class AssetSource
{
  public:
    virtual ~AssetSource() = default;
    virtual const char *read(const char *path, size_t *size = nullptr) = 0;
    // every file directly below `dir` whose name ends with `suffix`, sorted by name
    virtual void list(const char *dir, const char *suffix, const std::function<void(const char *path)> &fn) = 0;
};

/**
 * Assets compiled into the firmware by tools/gen_ui_bundle.py (generated/ui_<view>/ui_bundle.c).
 */
class BundleAssets : public AssetSource
{
  public:
    const char *read(const char *path, size_t *size = nullptr) override;
    void list(const char *dir, const char *suffix, const std::function<void(const char *path)> &fn) override;
};

/**
 * Assets read from a directory with stdio (live preview, development). Files are loaded once and kept.
 */
class FileAssets : public AssetSource
{
  public:
    explicit FileAssets(const char *root) : root(root) {}
    const char *read(const char *path, size_t *size = nullptr) override;
    void list(const char *dir, const char *suffix, const std::function<void(const char *path)> &fn) override;

    // load an arbitrary file completely into memory (caller owns the buffer), nullptr if unreadable
    static char *loadFile(const char *path, size_t *size);

  private:
    struct Entry {
        std::string path;
        char *data;
        size_t size;
    };
    std::string root;
    std::vector<Entry> cache;
};
