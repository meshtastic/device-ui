#pragma once

#include <string>

class IStorage;

namespace KeyBackup
{
// Saves the existing key-backup YAML and closes the file before returning.
// Success requires a complete write and no supported synchronization failure.
// Unsupported synchronization preserves write-only backend compatibility.
bool save(IStorage &storage, const char *deviceId, const std::string &privateKeyBase64, const std::string &publicKeyBase64);
} // namespace KeyBackup
