#if defined(ARCH_PORTDUINO) || defined(STANDALONE_UI)

#include "comms/ScanWorker.h"
#include "Arduino.h"
#include "util/ILog.h"

ScanWorker::~ScanWorker()
{
    cancel();
    waitForEnd();
}

void ScanWorker::entry(void *arg)
{
    static_cast<ScanWorker *>(arg)->run();
}

void ScanWorker::run(void)
{
    std::vector<ScanResult> results;
    if (m_job) {
        m_job(results, m_cancel);
    }
    if (m_cancel) {
        results.clear();
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_results = std::move(results);
    }
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    // TEMP DIAGNOSTIC: how much of the job stack was never touched
    ILOG_INFO("ScanWorker: done, stack high-water %u of %u bytes free",
              (unsigned)(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)), (unsigned)m_stackSize);
    m_taskHandle = nullptr;
#endif
    m_running = false;
    m_exited = true;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    vTaskDelete(nullptr);
#endif
}

bool ScanWorker::start(Job job, uint32_t stackSize)
{
    if (m_running.load()) {
        ILOG_WARN("ScanWorker::start() already running");
        return false;
    }
    // a finished task may not have left yet: never run two jobs at once
    if (!m_exited.load())
        waitForEnd();
#ifdef ARCH_PORTDUINO
    if (m_thread.joinable()) {
        m_thread.join();
    }
#endif
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_results.clear();
    }
    m_job = std::move(job);
    m_stackSize = stackSize;
    m_cancel = false;
    m_exited = false;
    m_running = true;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    if (xTaskCreateUniversal(entry, "scan", stackSize, this, 1, &m_taskHandle, 0) != pdPASS) {
        ILOG_ERROR("ScanWorker: task creation failed");
        m_taskHandle = nullptr;
        m_running = false;
        m_exited = true;
        return false;
    }
#elif defined(ARCH_PORTDUINO)
    try {
        m_thread = std::thread(entry, this);
    } catch (const std::exception &e) {
        ILOG_ERROR("ScanWorker: thread creation failed: %s", e.what());
        m_running = false;
        m_exited = true;
        return false;
    }
#else
    ILOG_ERROR("ScanWorker: no threading support on this platform");
    m_running = false;
    m_exited = true;
    return false;
#endif
    return true;
}

std::vector<ScanResult> ScanWorker::takeResults(void)
{
    std::vector<ScanResult> results;
    std::lock_guard<std::mutex> lock(m_mutex);
    results.swap(m_results);
    return results;
}

void ScanWorker::waitForEnd(void)
{
    while (!m_exited.load()) {
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
        vTaskDelay(10 / portTICK_PERIOD_MS);
#else
        std::this_thread::yield();
#endif
    }
#ifdef ARCH_PORTDUINO
    if (m_thread.joinable()) {
        m_thread.join();
    }
#endif
}

#endif