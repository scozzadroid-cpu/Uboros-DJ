#include "util/threadpriority.h"

#include <algorithm>
#include <atomic>

#ifdef __linux__
#include <sched.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>
#endif

#include "util/logger.h"

namespace mixxx {

namespace {

const Logger kLogger("ThreadPriority");

#ifdef __linux__
// ioprio_set(2) has no libc wrapper. IOPRIO_WHO_PROCESS with who == 0 is the
// calling thread, the same as for setpriority(PRIO_PROCESS, 0, ...).
constexpr int kIoprioWhoProcess = 1;
constexpr int kIoprioClassShift = 13;
constexpr int kIoprioClassBestEffort = 2;
constexpr int kIoprioBestEffortLowest = 7;

std::atomic<bool> s_loggedSuccess{false};
std::atomic<bool> s_loggedFailure{false};

// One integer from a sysfs file, -1 if it cannot be read
long readSysfsNumber(const char* path) {
    std::FILE* pFile = std::fopen(path, "r");
    if (!pFile) {
        return -1;
    }
    long value = -1;
    if (std::fscanf(pFile, "%ld", &value) != 1) {
        value = -1;
    }
    std::fclose(pFile);
    return value;
}

// The value of `fileName` of every core (-1 entries are not allowed: an empty
// vector is returned if any core cannot be read)
std::vector<long> readPerCoreValues(int coreCount, const char* fileName) {
    std::vector<long> values;
    values.reserve(static_cast<size_t>(coreCount));
    for (int core = 0; core < coreCount; ++core) {
        char path[96];
        std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/%s", core, fileName);
        const long value = readSysfsNumber(path);
        if (value <= 0) {
            return {};
        }
        values.push_back(value);
    }
    return values;
}

// The cores with the lowest capacity, computed once. Empty if unknown or if
// the CPU is not heterogeneous.
const std::vector<int>& littleCores() {
    static const std::vector<int> cores = [] {
        std::vector<int> result;
        const long configured = sysconf(_SC_NPROCESSORS_CONF);
        if (configured <= 1 || configured > CPU_SETSIZE) {
            return result;
        }
        const int coreCount = static_cast<int>(configured);
        // cpu_capacity (scheduler capacity, 1024 = biggest); the maximum
        // frequency is a worse but usually available stand-in
        std::vector<long> values = readPerCoreValues(coreCount, "cpu_capacity");
        if (values.empty()) {
            values = readPerCoreValues(coreCount, "cpufreq/cpuinfo_max_freq");
        }
        if (values.empty()) {
            return result;
        }
        long lowest = values[0];
        long highest = values[0];
        for (const long value : values) {
            lowest = std::min(lowest, value);
            highest = std::max(highest, value);
        }
        if (lowest == highest) {
            return result; // all cores alike: nothing to choose
        }
        for (int core = 0; core < coreCount; ++core) {
            if (values[static_cast<size_t>(core)] == lowest) {
                result.push_back(core);
            }
        }
        return result;
    }();
    return cores;
}

std::atomic<bool> s_loggedPin{false};
#endif

} // namespace

bool demoteCurrentThreadToBackground(int nice, const char* threadName) {
#ifdef __linux__
    // The policy first: sched_setscheduler() keeps the current nice value,
    // which is then lowered independently of whether SCHED_BATCH took.
    sched_param param{};
    param.sched_priority = 0; // SCHED_BATCH has no static priorities
    int batchErr = 0;
    if (sched_setscheduler(0, SCHED_BATCH, &param) != 0) {
        batchErr = errno;
    }
    int niceErr = 0;
    if (setpriority(PRIO_PROCESS, 0, nice) != 0) {
        niceErr = errno;
    }
    constexpr int ioprio = (kIoprioClassBestEffort << kIoprioClassShift) |
            kIoprioBestEffortLowest;
    int ioErr = 0;
    if (syscall(SYS_ioprio_set, kIoprioWhoProcess, 0, ioprio) != 0) {
        ioErr = errno;
    }

    const bool ok = batchErr == 0 || niceErr == 0;
    if (batchErr == 0 && niceErr == 0 && ioErr == 0) {
        if (!s_loggedSuccess.exchange(true, std::memory_order_relaxed)) {
            kLogger.info() << "Background thread" << threadName
                           << "scheduled with SCHED_BATCH, nice" << nice
                           << ", I/O best-effort" << kIoprioBestEffortLowest;
        }
    } else if (!s_loggedFailure.exchange(true, std::memory_order_relaxed)) {
        kLogger.warning() << "Background thread" << threadName
                          << "only partially demoted:"
                          << "SCHED_BATCH"
                          << (batchErr ? std::strerror(batchErr) : "ok")
                          << "| nice" << nice
                          << (niceErr ? std::strerror(niceErr) : "ok")
                          << "| ioprio"
                          << (ioErr ? std::strerror(ioErr) : "ok");
    }
    return ok;
#else
    (void)nice;
    (void)threadName;
    return false;
#endif
}

int pinCurrentThreadToLittleCores(const char* threadName) {
#ifdef __linux__
    const std::vector<int>& cores = littleCores();
    if (cores.empty()) {
        if (!s_loggedPin.exchange(true, std::memory_order_relaxed)) {
            kLogger.info() << "Thread" << threadName
                           << "keeps all CPU cores: little cores unknown or none";
        }
        return 0;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    for (const int core : cores) {
        CPU_SET(core, &set);
    }
    // 0 = the calling thread
    if (sched_setaffinity(0, sizeof(set), &set) != 0) {
        const int err = errno;
        if (!s_loggedPin.exchange(true, std::memory_order_relaxed)) {
            kLogger.warning() << "Thread" << threadName
                              << "could not be confined to the little cores:"
                              << std::strerror(err);
        }
        return 0;
    }
    if (!s_loggedPin.exchange(true, std::memory_order_relaxed)) {
        kLogger.info() << "Thread" << threadName << "confined to"
                       << cores.size() << "little core(s), first core"
                       << cores.front();
    }
    return static_cast<int>(cores.size());
#else
    (void)threadName;
    return 0;
#endif
}

} // namespace mixxx
