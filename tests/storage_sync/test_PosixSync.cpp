// Exercise the production stdio backend: accepted writes can fail at fflush or fsync.
// A later successful backend result must not erase a failed synchronization on the same handle.
#include "storage/PosixStorage.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <doctest/doctest.h>
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <type_traits>

static_assert(!std::is_convertible_v<IFile::SyncResult, bool>);

namespace
{
struct TempDir {
    TempDir()
    {
        std::string pathTemplate = (std::filesystem::temp_directory_path() / "device-ui-sync-XXXXXX").string();
        const char *created = mkdtemp(pathTemplate.data());
        REQUIRE(created != nullptr);
        path = created;
    }
    ~TempDir() { std::filesystem::remove_all(path); }
    std::string path;
};

class LegacyFile : public IFile
{
  public:
    int32_t read(void *, uint32_t) override { return 0; }
    int32_t write(const void *, uint32_t len) override { return len; }
    bool seek(uint64_t) override { return true; }
    uint64_t size(void) override { return 0; }
};

#ifdef STORAGE_SYNC_WRAP_FSYNC
std::atomic<int> fsyncCalls{0};
std::atomic<int> nextFsyncError{0};
std::function<void(int)> fsyncBarrier;

struct FsyncHook {
    FsyncHook()
    {
        fsyncCalls = 0;
        nextFsyncError = 0;
        fsyncBarrier = {};
    }
    ~FsyncHook()
    {
        nextFsyncError = 0;
        fsyncBarrier = {};
    }
};
#endif
} // namespace

#ifdef STORAGE_SYNC_WRAP_FSYNC
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd)
{
    const int call = ++fsyncCalls;
    const int error = nextFsyncError.exchange(0);
    if (fsyncBarrier)
        fsyncBarrier(call);
    if (error) {
        errno = error;
        return -1;
    }
    return __real_fsync(fd);
}
#endif

TEST_CASE("IFile synchronization is unsupported unless implemented")
{
    LegacyFile file;
    CHECK(file.write("x", 1) == 1);
    CHECK(file.sync() == IFile::SyncResult::Unsupported);
}

TEST_CASE("PosixStorage sync leaves the file open and flushes its contents")
{
    TempDir tmp;
    PosixStorage storage(tmp.path.c_str());
    auto out = storage.open("/data", OpenMode::Write);
    REQUIRE(out);
#ifdef STORAGE_SYNC_WRAP_FSYNC
    FsyncHook hook;
#endif
    REQUIRE(out->write("first", 5) == 5);
    REQUIRE(out->sync() == IFile::SyncResult::Synced);
#ifdef STORAGE_SYNC_WRAP_FSYNC
    CHECK(fsyncCalls == 1);
#endif
    {
        auto in = storage.open("/data", OpenMode::Read);
        REQUIRE(in);
        char data[5];
        REQUIRE(in->read(data, sizeof(data)) == 5);
        CHECK(std::string(data, sizeof(data)) == "first");
    }
    REQUIRE(out->write(" second", 7) == 7);
    REQUIRE(out->sync() == IFile::SyncResult::Synced);
    auto in = storage.open("/data", OpenMode::Read);
    REQUIRE(in);
    char data[12];
    REQUIRE(in->read(data, sizeof(data)) == 12);
    CHECK(std::string(data, sizeof(data)) == "first second");
}

#ifdef __linux__
TEST_CASE("PosixStorage retains a real delayed ENOSPC failure")
{
    PosixStorage storage("/dev");
    auto file = storage.open("/full", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write("buffered bytes", 14) == 14);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(file->sync() == IFile::SyncResult::Failed);
}
#endif

#ifdef STORAGE_SYNC_WRAP_FSYNC
TEST_CASE("PosixStorage retains a failed fsync after stdio flush succeeds")
{
    TempDir tmp;
    PosixStorage storage(tmp.path.c_str());
    FsyncHook hook;
    auto file = storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write("payload", 7) == 7);
    nextFsyncError = EIO;
    CHECK(file->sync() == IFile::SyncResult::Failed);
    REQUIRE(fsyncCalls == 1);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(fsyncCalls == 1);
    REQUIRE(file->write("more", 4) == 4);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(fsyncCalls == 1);

    file.reset();
    auto replacement = storage.open("/data", OpenMode::Write);
    REQUIRE(replacement);
    REQUIRE(replacement->write("replacement", 11) == 11);
    CHECK(replacement->sync() == IFile::SyncResult::Synced);
    CHECK(fsyncCalls == 2);
}

TEST_CASE("PosixStorage concurrent sync cannot overwrite a failed barrier")
{
    using namespace std::chrono_literals;
    TempDir tmp;
    PosixStorage storage(tmp.path.c_str());
    FsyncHook hook;
    auto file = storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write("payload", 7) == 7);

    std::promise<void> firstEntered, secondEntered, secondStarted, releaseFirst, releaseSecond;
    auto firstEnteredFuture = firstEntered.get_future();
    auto secondEnteredFuture = secondEntered.get_future();
    auto secondStartedFuture = secondStarted.get_future();
    auto firstRelease = releaseFirst.get_future();
    auto secondRelease = releaseSecond.get_future();
    std::atomic<bool> timedOut{false};
    fsyncBarrier = [&](int call) {
        if (call == 1) {
            firstEntered.set_value();
            if (firstRelease.wait_for(5s) != std::future_status::ready)
                timedOut = true;
        } else if (call == 2) {
            secondEntered.set_value();
            if (secondRelease.wait_for(5s) != std::future_status::ready)
                timedOut = true;
        }
    };

    nextFsyncError = EIO;
    auto first = std::async(std::launch::async, [&] { return file->sync(); });
    CHECK(firstEnteredFuture.wait_for(2s) == std::future_status::ready);
    auto second = std::async(std::launch::async, [&] {
        secondStarted.set_value();
        return file->sync();
    });
    CHECK(secondStartedFuture.wait_for(2s) == std::future_status::ready);
    // An unserialized second call reaches fsync while the first is still pending.
    const bool overlapped = secondEnteredFuture.wait_for(100ms) == std::future_status::ready;
    releaseFirst.set_value();
    const auto firstResult = first.get();
    // If the calls overlapped, let the successful result follow the failed one.
    releaseSecond.set_value();
    const auto secondResult = second.get();

    CHECK_FALSE(timedOut);
    CHECK_FALSE(overlapped);
    CHECK(firstResult == IFile::SyncResult::Failed);
    CHECK(secondResult == IFile::SyncResult::Failed);
    CHECK(fsyncCalls == 1);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(fsyncCalls == 1);
}
#endif
