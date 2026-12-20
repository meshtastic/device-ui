#pragma once

#include "comms/IConfigurableParams.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <vector>

#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#ifdef ARCH_PORTDUINO
#include <thread>
#endif

/**
 * @brief One-shot worker used by transport clients for endpoint discovery.
 *
 * The job runs off the UI thread and must never touch LVGL. Results are written
 * into a mutex guarded vector and moved out from the UI thread only.
 */
class ScanWorker
{
  public:
    using Job = std::function<void(std::vector<ScanResult> &results, const std::atomic<bool> &cancel)>;

    ScanWorker() = default;
    ~ScanWorker();

    bool start(Job job, uint32_t stackSize = 8192);
    bool running(void) const { return m_running; }
    void cancel(void) { m_cancel = true; }
    std::vector<ScanResult> takeResults(void);
    // block until the job has left; also joins the thread on portduino
    void waitForEnd(void);

  private:
    static void entry(void *arg);
    void run(void);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_exited{true};
    uint32_t m_stackSize = 0; // TEMP DIAGNOSTIC: requested job stack size
    Job m_job;
    std::mutex m_mutex;
    std::vector<ScanResult> m_results;
#if defined(HAS_FREE_RTOS) || defined(ARCH_ESP32) || defined(ARDUINO_ARCH_ESP32)
    TaskHandle_t m_taskHandle = nullptr;
#endif
#ifdef ARCH_PORTDUINO
    std::thread m_thread;
#endif
};
