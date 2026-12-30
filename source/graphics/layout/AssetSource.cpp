#include "graphics/layout/AssetSource.h"
#include <algorithm>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool assetPathEndsWith(const char *s, const char *suffix)
{
    size_t ls = strlen(s), lf = strlen(suffix);
    return ls >= lf && strcmp(s + ls - lf, suffix) == 0;
}

char *FileAssets::loadFile(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return nullptr;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = len >= 0 ? static_cast<char *>(malloc((size_t)len + 1)) : nullptr;
    if (buf && fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        buf = nullptr;
    }
    fclose(f);
    if (!buf)
        return nullptr;
    buf[len] = '\0';
    if (size)
        *size = (size_t)len;
    return buf;
}

const char *FileAssets::read(const char *path, size_t *size)
{
    for (const Entry &e : cache) {
        if (e.path == path) {
            if (size)
                *size = e.size;
            return e.data;
        }
    }
    size_t len = 0;
    char *data = loadFile((root + "/" + path).c_str(), &len);
    if (!data)
        return nullptr;
    cache.push_back({path, data, len});
    if (size)
        *size = len;
    return data;
}

void FileAssets::list(const char *dir, const char *suffix, const std::function<void(const char *path)> &fn)
{
    DIR *d = opendir((root + "/" + dir).c_str());
    if (!d)
        return;
    std::vector<std::string> names;
    while (struct dirent *e = readdir(d)) {
        if (assetPathEndsWith(e->d_name, suffix))
            names.push_back(std::string(dir) + "/" + e->d_name);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names)
        fn(n.c_str());
}
