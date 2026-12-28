#include "storage/KeyBackup.h"
#include "storage/IStorage.h"
#include "util/ILog.h"

namespace KeyBackup
{
bool save(IStorage &storage, const char *deviceId, const std::string &privateKeyBase64, const std::string &publicKeyBase64)
{
    if (!storage.mkdir("/keys"))
        ILOG_WARN("mkdir /keys failed");

    const std::string fullPath = std::string("/keys/") + deviceId + ".yml";
    auto file = storage.open(fullPath.c_str(), OpenMode::Write);
    if (!file)
        return false;

    const std::string content = "config:\n  security:\n      privateKey: base64:" + privateKeyBase64 +
                                "\n      publicKey: base64:" + publicKeyBase64 + "\n";
    if (!file->print(content.c_str()))
        return false;

    const auto result = file->sync();
    return result == IFile::SyncResult::Synced || result == IFile::SyncResult::Unsupported;
}
} // namespace KeyBackup
