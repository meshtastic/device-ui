#include "storage/IStorage.h"
#include "storage/KeyBackup.h"
#include <doctest/doctest.h>
#include <optional>
#include <string>
#include <vector>

namespace
{
constexpr char expectedBackup[] = "config:\n  security:\n      privateKey: base64:AQID\n      publicKey: base64:BAUG\n";

struct ScriptedStorage : IStorage {
    class File : public IFile
    {
      public:
        explicit File(ScriptedStorage &storage) : storage(storage) { storage.openFiles++; }
        ~File() override
        {
            storage.calls.push_back("close");
            storage.openFiles--;
        }

        int32_t read(void *, uint32_t) override { return -1; }
        int32_t write(const void *buf, uint32_t len) override
        {
            storage.calls.push_back("write");
            storage.requestedContent.assign(static_cast<const char *>(buf), len);
            return storage.writeResult.value_or(static_cast<int32_t>(len));
        }
        bool seek(uint64_t) override { return false; }
        uint64_t size(void) override { return 0; }
        SyncResult sync(void) override
        {
            storage.calls.push_back("sync");
            return storage.syncResult;
        }

      private:
        ScriptedStorage &storage;
    };

    Status mount(void) override { return Status::Ok; }
    bool info(StorageInfo &) override { return false; }
    std::unique_ptr<IFile> open(const char *path, OpenMode mode) override
    {
        calls.push_back("open");
        openedPath = path;
        openedMode = mode;
        return openSucceeds ? std::make_unique<File>(*this) : nullptr;
    }
    bool exists(const char *) override { return false; }
    bool mkdir(const char *path) override
    {
        calls.push_back("mkdir");
        directory = path;
        return mkdirSucceeds;
    }
    bool remove(const char *) override
    {
        calls.push_back("remove");
        removeCalls++;
        return true;
    }
    bool list(const char *, const std::function<void(const char *, bool)> &) override { return false; }

    bool mkdirSucceeds = true;
    bool openSucceeds = true;
    std::optional<int32_t> writeResult;
    IFile::SyncResult syncResult = IFile::SyncResult::Synced;
    std::string directory;
    std::string openedPath;
    OpenMode openedMode = OpenMode::Read;
    std::string requestedContent;
    std::vector<std::string> calls;
    int openFiles = 0;
    int removeCalls = 0;
};
} // namespace

TEST_CASE("KeyBackup writes the existing YAML format and synchronizes before returning")
{
    ScriptedStorage storage;

    CHECK(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.directory == "/keys");
    CHECK(storage.openedPath == "/keys/test-device.yml");
    CHECK(storage.openedMode == OpenMode::Write);
    CHECK(storage.requestedContent == expectedBackup);
    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open", "write", "sync", "close"});
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}

TEST_CASE("KeyBackup rejects a synchronization failure after a complete write")
{
    ScriptedStorage storage;
    storage.syncResult = IFile::SyncResult::Failed;

    CHECK_FALSE(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.requestedContent == expectedBackup);
    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open", "write", "sync", "close"});
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}

TEST_CASE("KeyBackup preserves complete writes when synchronization is unsupported")
{
    ScriptedStorage storage;
    storage.syncResult = IFile::SyncResult::Unsupported;

    CHECK(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open", "write", "sync", "close"});
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}

TEST_CASE("KeyBackup rejects incomplete writes without attempting synchronization")
{
    ScriptedStorage storage;
    SUBCASE("short positive write")
    {
        storage.writeResult = 12;
    }
    SUBCASE("zero bytes written")
    {
        storage.writeResult = 0;
    }
    SUBCASE("write error")
    {
        storage.writeResult = -1;
    }

    CHECK_FALSE(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open", "write", "close"});
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}

TEST_CASE("KeyBackup reports an open failure without writing or deleting the backup")
{
    ScriptedStorage storage;
    storage.openSucceeds = false;

    CHECK_FALSE(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open"});
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}

TEST_CASE("KeyBackup still attempts the save when directory creation reports failure")
{
    ScriptedStorage storage;
    storage.mkdirSucceeds = false;

    CHECK(KeyBackup::save(storage, "test-device", "AQID", "BAUG"));

    CHECK(storage.calls == std::vector<std::string>{"mkdir", "open", "write", "sync", "close"});
    CHECK(storage.requestedContent == expectedBackup);
    CHECK(storage.openFiles == 0);
    CHECK(storage.removeCalls == 0);
}
