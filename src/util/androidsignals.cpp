#include "util/androidsignals.h"

#ifdef __ANDROID__

#include <android/log.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtDebug>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "util/logging.h"

namespace mixxx {
namespace androidsignals {

namespace {

constexpr const char* kLogTag = "mixxx-signal";
// A SIGTERM from root this long after a SIGINT from another process is
// ignored: vold is waiting for the files on the removed drive to be closed.
constexpr int64_t kIgnoreTermAfterSigintNs = 20LL * 1000 * 1000 * 1000;
// files/signals.log is moved to signals.log.1 above this size
constexpr off_t kMaxLogSize = 128 * 1024;
// After the SIGINT of vold: when the files still open on the removable
// volumes are replaced by /dev/null (see ForcedRelease below). vold sends
// SIGTERM 2 to 3 s after the SIGINT and SIGKILL as much later.
constexpr int64_t kForcedAfterSigintMs[] = {1000, 2000};
// After the SIGTERM of vold: at once, and again for the files opened in
// between (a thread that retries), until the SIGKILL that is due
constexpr int64_t kForcedAfterSigtermMs[] = {0, 400, 1500, 2800};
// Every log line is written out at once for this long after such a signal:
// the process can be killed any moment and the buffered lines would be lost
constexpr int kFlushEveryLineMillis = 120 * 1000;

int s_logFd = -1;
// Notifies the Qt main thread (RemovableDriveGuard): 'i' = SIGINT of
// another process (release the players), 't' = SIGTERM of vold ignored,
// 'l' = new lines in signals.log
int s_pipe[2] = {-1, -1};
// Wakes up the thread of the forced release: 'i' / 't' as above
int s_watchPipe[2] = {-1, -1};
std::atomic<int64_t> s_ignoreTermUntilNs{0};
char s_logPath[256] = {};
qint64 s_logReadOffset = 0;

int64_t monotonicNs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

int64_t monotonicMs() {
    return monotonicNs() / 1000000;
}

int64_t realtimeMs() {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000;
}

/// Builds one log line in a fixed buffer; only async-signal-safe calls.
class LineBuffer {
  public:
    void add(const char* pText) {
        while (*pText && m_length < sizeof(m_buffer) - 2) {
            m_buffer[m_length++] = *pText++;
        }
    }
    void add(int64_t value) {
        char digits[24];
        int count = 0;
        const bool negative = value < 0;
        uint64_t rest = negative ? static_cast<uint64_t>(-(value + 1)) + 1
                                 : static_cast<uint64_t>(value);
        do {
            digits[count++] = static_cast<char>('0' + rest % 10);
            rest /= 10;
        } while (rest && count < 23);
        if (negative) {
            digits[count++] = '-';
        }
        while (count > 0 && m_length < sizeof(m_buffer) - 2) {
            m_buffer[m_length++] = digits[--count];
        }
    }
    void addHex(uint64_t value) {
        char digits[16];
        int count = 0;
        do {
            digits[count++] = "0123456789abcdef"[value & 0xf];
            value >>= 4;
        } while (value && count < 16);
        while (count > 0 && m_length < sizeof(m_buffer) - 2) {
            m_buffer[m_length++] = digits[--count];
        }
    }
    /// Appends /proc/<pid>/cmdline (arguments separated by spaces), or
    /// "(not readable)": apps usually cannot see other processes in /proc.
    void addCmdline(pid_t pid) {
        LineBuffer path;
        path.add("/proc/");
        path.add(static_cast<int64_t>(pid));
        path.add("/cmdline");
        const int fd = open(path.terminated(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            add("(not readable)");
            return;
        }
        char cmdline[160];
        const ssize_t length = read(fd, cmdline, sizeof(cmdline) - 1);
        close(fd);
        if (length <= 0) {
            add("(empty)");
            return;
        }
        for (ssize_t i = 0; i < length; ++i) {
            if (cmdline[i] == '\0') {
                cmdline[i] = ' ';
            }
        }
        cmdline[length] = '\0';
        add(cmdline);
    }
    const char* terminated() {
        m_buffer[m_length] = '\0';
        return m_buffer;
    }
    void writeLine() {
        __android_log_write(ANDROID_LOG_ERROR, kLogTag, terminated());
        if (s_logFd >= 0) {
            m_buffer[m_length++] = '\n';
            ssize_t ignored = write(s_logFd, m_buffer, m_length);
            (void)ignored;
            --m_length;
        }
    }

  private:
    char m_buffer[512];
    size_t m_length = 0;
};

void addSender(LineBuffer* pLine, const siginfo_t* pInfo) {
    pLine->add(" from pid ");
    pLine->add(static_cast<int64_t>(pInfo ? pInfo->si_pid : -1));
    pLine->add(" uid ");
    pLine->add(static_cast<int64_t>(pInfo ? static_cast<int64_t>(pInfo->si_uid) : -1));
    pLine->add(" code ");
    pLine->add(static_cast<int64_t>(pInfo ? pInfo->si_code : -1));
    if (pInfo && pInfo->si_code <= 0 && pInfo->si_pid > 0) {
        pLine->add(" sender ");
        pLine->addCmdline(pInfo->si_pid);
    }
}

/// True for a signal sent with kill() by another process (not raise(), not
/// the kernel)
bool sentByOtherProcess(const siginfo_t* pInfo) {
    return pInfo && pInfo->si_code <= 0 && pInfo->si_pid > 0 &&
            pInfo->si_pid != getpid();
}

// ---------------------------------------------------------------------------
// Forced release of the files on removable volumes
//
// vold sends SIGKILL to a process that still has a file open on a drive it
// unmounts, after the SIGINT and the SIGTERM (see install()). Whatever stays
// open after the orderly release (RemovableDriveGuard) is cut off here: each
// file descriptor on the volume is replaced by a descriptor of /dev/null
// (dup3 onto the same number: it stays valid for its owner, which reads end
// of file instead of the drive and can close it as usual, so nothing is
// closed twice), each mapping of the volume by an anonymous mapping of the
// same address range (zeros instead of the data), and the working directory
// is moved to "/". This is all done with system calls and static buffers
// (no allocation, no locks), in a thread of its own: it does not depend on
// the Qt main thread, which can be busy or blocked on the vanished drive.
// ---------------------------------------------------------------------------

constexpr int kMaxFds = 512;
constexpr int kMaxMaps = 256;

struct MapRegion {
    uint64_t start;
    uint64_t end;
    int prot;
    char perms[5];
    char path[200];
};

alignas(8) char s_dirBuffer[4096];
char s_pathBuffer[1024];
char s_pathRecheck[1024];
char s_mapsChunk[8192];
char s_mapsLine[1280];
char s_recheckChunk[8192];
char s_recheckLine[1280];
int s_forcedFds[kMaxFds];
MapRegion s_forcedMaps[kMaxMaps];

bool segmentIs(const char* segment, size_t length, const char* literal) {
    return std::strlen(literal) == length && std::memcmp(segment, literal, length) == 0;
}

/// "/proc/self/fd/<fd>"
void fdLinkPath(int fd, char* pOut) {
    const char prefix[] = "/proc/self/fd/";
    std::memcpy(pOut, prefix, sizeof(prefix) - 1);
    char digits[12];
    int count = 0;
    do {
        digits[count++] = static_cast<char>('0' + fd % 10);
        fd /= 10;
    } while (fd && count < 11);
    char* p = pOut + sizeof(prefix) - 1;
    while (count > 0) {
        *p++ = digits[--count];
    }
    *p = '\0';
}

/// readlink() with the result terminated; the length, or -1
ssize_t readLinkTerminated(const char* path, char* pOut, size_t size) {
    const ssize_t length = readlink(path, pOut, size - 1);
    if (length < 0) {
        return -1;
    }
    pOut[length] = '\0';
    return length;
}

const char* accessModeName(int fd) {
    const int flags = fcntl(fd, F_GETFL);
    if (flags < 0) {
        return "?";
    }
    switch (flags & O_ACCMODE) {
    case O_RDONLY:
        return "read-only";
    case O_WRONLY:
        return "write-only";
    default:
        return "read-write";
    }
}

/// Parses hexadecimal digits at *pp and advances it; false without digit
bool parseHex(const char** pp, uint64_t* pValue) {
    const char* p = *pp;
    uint64_t value = 0;
    int digits = 0;
    for (;; ++p, ++digits) {
        const char c = *p;
        if (c >= '0' && c <= '9') {
            value = (value << 4) | static_cast<uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value = (value << 4) | static_cast<uint64_t>(c - 'a' + 10);
        } else {
            break;
        }
    }
    *pp = p;
    *pValue = value;
    return digits > 0;
}

/// One line of /proc/self/maps: "start-end perms offset dev inode   path"
bool parseMapsLine(const char* line, MapRegion* pRegion, const char** ppPath) {
    const char* p = line;
    if (!parseHex(&p, &pRegion->start) || *p != '-') {
        return false;
    }
    ++p;
    if (!parseHex(&p, &pRegion->end) || *p != ' ') {
        return false;
    }
    ++p;
    for (int i = 0; i < 4; ++i) {
        if (p[i] == '\0') {
            return false;
        }
        pRegion->perms[i] = p[i];
    }
    pRegion->perms[4] = '\0';
    pRegion->prot = (pRegion->perms[0] == 'r' ? PROT_READ : 0) |
            (pRegion->perms[1] == 'w' ? PROT_WRITE : 0);
    p += 4;
    for (int field = 0; field < 3; ++field) { // offset, device, inode
        while (*p == ' ') {
            ++p;
        }
        while (*p && *p != ' ') {
            ++p;
        }
    }
    while (*p == ' ') {
        ++p;
    }
    *ppPath = p;
    return true;
}

/// The region is still mapped from the same file, with the same bounds: the
/// list was read a moment ago and the decks' release may have unmapped it
/// meanwhile, its addresses taken by another mapping (heap, a decoder) that
/// MAP_FIXED would wipe out
bool stillMapped(const MapRegion& region) {
    const int mapsFd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (mapsFd < 0) {
        return false;
    }
    bool found = false;
    size_t lineLength = 0;
    for (;;) {
        const ssize_t bytes = read(mapsFd, s_recheckChunk, sizeof(s_recheckChunk));
        if (bytes <= 0 || found) {
            break;
        }
        for (ssize_t i = 0; i < bytes && !found; ++i) {
            const char c = s_recheckChunk[i];
            if (c != '\n') {
                if (lineLength < sizeof(s_recheckLine) - 1) {
                    s_recheckLine[lineLength++] = c;
                }
                continue;
            }
            s_recheckLine[lineLength] = '\0';
            lineLength = 0;
            MapRegion current;
            const char* path = nullptr;
            found = parseMapsLine(s_recheckLine, &current, &path) && path &&
                    current.start == region.start && current.end == region.end &&
                    std::strncmp(path, region.path, sizeof(region.path) - 1) == 0;
        }
    }
    close(mapsFd);
    return found;
}

struct ScanResult {
    int fds = 0;
    int maps = 0;
    bool cwd = false;
    int failures = 0;
    int total() const {
        return fds + maps + (cwd ? 1 : 0);
    }
};

/// Lists the files of this process on removable volumes (descriptors,
/// mappings, working directory) into signals.log; with `force` also releases
/// them as described above.
ScanResult scanRemovableFiles(bool force) {
    ScanResult result;
    const char* const verb = force ? "FORCED" : "OPEN";

    const int nullFd = force ? open("/dev/null", O_RDONLY | O_CLOEXEC) : -1;
    const int dirFd = open("/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int fdCount = 0;
    if (dirFd >= 0) {
        for (;;) {
            const long bytes = syscall(SYS_getdents64, dirFd, s_dirBuffer, sizeof(s_dirBuffer));
            if (bytes <= 0) {
                break;
            }
            for (long position = 0; position < bytes;) {
                const char* entry = s_dirBuffer + position;
                uint16_t recordLength;
                std::memcpy(&recordLength, entry + 16, sizeof(recordLength)); // d_reclen
                const char* name = entry + 19;                                // d_name
                position += recordLength > 0 ? recordLength : bytes;
                int fd = 0;
                bool numeric = *name != '\0';
                for (const char* c = name; *c; ++c) {
                    if (*c < '0' || *c > '9') {
                        numeric = false;
                        break;
                    }
                    fd = fd * 10 + (*c - '0');
                }
                if (!numeric || fd == dirFd || fd == nullFd || fdCount >= kMaxFds) {
                    continue;
                }
                char link[32];
                fdLinkPath(fd, link);
                if (readLinkTerminated(link, s_pathBuffer, sizeof(s_pathBuffer)) > 0 &&
                        removableVolumeId(s_pathBuffer, nullptr)) {
                    s_forcedFds[fdCount++] = fd;
                }
            }
        }
        close(dirFd);
    }
    for (int i = 0; i < fdCount; ++i) {
        const int fd = s_forcedFds[i];
        char link[32];
        fdLinkPath(fd, link);
        if (readLinkTerminated(link, s_pathBuffer, sizeof(s_pathBuffer)) <= 0 ||
                !removableVolumeId(s_pathBuffer, nullptr)) {
            continue; // closed in between
        }
        const char* mode = accessModeName(fd);
        bool done = !force;
        if (force) {
            // Check once more right before: the number must not have been
            // closed and reused for another file in the meantime
            if (readLinkTerminated(link, s_pathRecheck, sizeof(s_pathRecheck)) > 0 &&
                    std::strcmp(s_pathBuffer, s_pathRecheck) == 0 && nullFd >= 0) {
                const int closeOnExec = fcntl(fd, F_GETFD) > 0 ? O_CLOEXEC : 0;
                done = dup3(nullFd, fd, closeOnExec) == fd;
            }
            if (!done) {
                ++result.failures;
            }
        }
        ++result.fds;
        LineBuffer line;
        line.add(realtimeMs());
        line.add(force ? (done ? " FORCED fd " : " FORCE FAILED fd ") : " OPEN fd ");
        line.add(static_cast<int64_t>(fd));
        line.add(" ");
        line.add(mode);
        line.add(" ");
        line.add(s_pathBuffer);
        if (force && done) {
            line.add(" -> /dev/null");
        }
        line.writeLine();
    }
    if (nullFd >= 0) {
        close(nullFd);
    }

    // Mappings: first collect, then replace (the list changes while we do)
    int mapCount = 0;
    const int mapsFd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (mapsFd >= 0) {
        size_t lineLength = 0;
        for (;;) {
            const ssize_t bytes = read(mapsFd, s_mapsChunk, sizeof(s_mapsChunk));
            if (bytes <= 0) {
                break;
            }
            for (ssize_t i = 0; i < bytes; ++i) {
                const char c = s_mapsChunk[i];
                if (c != '\n') {
                    if (lineLength < sizeof(s_mapsLine) - 1) {
                        s_mapsLine[lineLength++] = c;
                    }
                    continue;
                }
                s_mapsLine[lineLength] = '\0';
                lineLength = 0;
                MapRegion region;
                const char* path = nullptr;
                if (parseMapsLine(s_mapsLine, &region, &path) && path &&
                        removableVolumeId(path, nullptr) && mapCount < kMaxMaps) {
                    std::strncpy(region.path, path, sizeof(region.path) - 1);
                    region.path[sizeof(region.path) - 1] = '\0';
                    s_forcedMaps[mapCount++] = region;
                }
            }
        }
        close(mapsFd);
    }
    for (int i = 0; i < mapCount; ++i) {
        const MapRegion& region = s_forcedMaps[i];
        bool done = !force;
        int error = 0;
        if (force && !stillMapped(region)) {
            // Released meanwhile: nothing to replace (and the addresses may
            // belong to something else now)
            continue;
        }
        if (force) {
            // Replace the mapping by zeros of the same size
            void* pMapped = mmap(reinterpret_cast<void*>(region.start),
                    static_cast<size_t>(region.end - region.start),
                    region.prot,
                    MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                    -1,
                    0);
            done = pMapped != MAP_FAILED;
            error = errno;
            if (!done) {
                ++result.failures;
            }
        }
        LineBuffer line;
        line.add(realtimeMs());
        line.add(force ? (done ? " FORCED map " : " FORCE FAILED map ") : " OPEN map ");
        line.addHex(region.start);
        line.add("-");
        line.addHex(region.end);
        line.add(" ");
        line.add(region.perms);
        line.add(" ");
        line.add(region.path);
        if (force && done) {
            line.add(" -> anonymous zeros");
        } else if (force) {
            line.add(" errno ");
            line.add(static_cast<int64_t>(error));
        }
        line.writeLine();
    }
    result.maps = mapCount;

    // Working directory
    if (readLinkTerminated("/proc/self/cwd", s_pathBuffer, sizeof(s_pathBuffer)) > 0 &&
            removableVolumeId(s_pathBuffer, nullptr)) {
        result.cwd = true;
        LineBuffer line;
        line.add(realtimeMs());
        line.add(" ");
        line.add(verb);
        line.add(" cwd ");
        line.add(s_pathBuffer);
        if (force) {
            if (chdir("/") == 0) {
                line.add(" -> /");
            } else {
                ++result.failures;
                line.add(" -> chdir failed");
            }
        }
        line.writeLine();
    }
    return result;
}

/// One pass of the thread below: lists or releases, and writes a summary
/// (always for the first pass of a signal, afterwards only if something was
/// found). Returns whether anything was written.
bool scanPass(const char* what, bool force, bool alwaysSummary) {
    const ScanResult result = scanRemovableFiles(force);
    if (result.total() == 0 && !alwaysSummary) {
        return false;
    }
    LineBuffer line;
    line.add(realtimeMs());
    line.add(" ");
    line.add(what);
    line.add(": ");
    line.add(static_cast<int64_t>(result.fds));
    line.add(" file descriptors, ");
    line.add(static_cast<int64_t>(result.maps));
    line.add(" mappings");
    line.add(result.cwd ? ", the working directory" : "");
    line.add(" on removable volumes");
    if (force && result.total() > 0) {
        line.add(result.failures == 0 ? " released" : " (some could not be released)");
    }
    line.writeLine();
    return true;
}

void notifyMainThread(char what) {
    if (s_pipe[1] >= 0) {
        ssize_t ignored = write(s_pipe[1], &what, 1);
        (void)ignored;
    }
}

void wakeForcedReleaseThread(char what) {
    if (s_watchPipe[1] >= 0) {
        ssize_t ignored = write(s_watchPipe[1], &what, 1);
        (void)ignored;
    }
}

struct ScheduledPass {
    int64_t atMs;
    const char* what;
    bool force;
    bool first;
};

void* forcedReleaseThread(void*) {
    prctl(PR_SET_NAME, "volrelease");
    // The signal handlers run on the other threads
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &blocked, nullptr);

    constexpr int kMaxPasses = 8;
    ScheduledPass passes[kMaxPasses];
    int passCount = 0;
    for (;;) {
        int timeoutMs = -1;
        if (passCount > 0) {
            const int64_t wait = passes[0].atMs - monotonicMs();
            timeoutMs = wait > 0 ? static_cast<int>(wait) : 0;
        }
        struct pollfd pfd = {s_watchPipe[0], POLLIN, 0};
        const int ready = poll(&pfd, 1, timeoutMs);
        if (ready < 0 && errno != EINTR) {
            break;
        }
        if (ready > 0 && (pfd.revents & POLLIN)) {
            char buffer[16];
            ssize_t count;
            char last = 0;
            while ((count = read(s_watchPipe[0], buffer, sizeof(buffer))) > 0) {
                last = buffer[count - 1];
            }
            const int64_t now = monotonicMs();
            if (last == 'i') {
                passCount = 0;
                passes[passCount++] = {now, "SIGINT from vold, files open now", false, true};
                for (int64_t after : kForcedAfterSigintMs) {
                    if (passCount < kMaxPasses) {
                        passes[passCount++] = {now + after, "forced release after the SIGINT", true, false};
                    }
                }
            } else if (last == 't') {
                passCount = 0;
                bool first = true;
                for (int64_t after : kForcedAfterSigtermMs) {
                    if (passCount < kMaxPasses) {
                        passes[passCount++] = {
                                now + after, "forced release at the SIGTERM", true, first};
                        first = false;
                    }
                }
            }
        }
        bool wrote = false;
        while (passCount > 0 && passes[0].atMs <= monotonicMs()) {
            const ScheduledPass pass = passes[0];
            for (int i = 1; i < passCount; ++i) {
                passes[i - 1] = passes[i];
            }
            --passCount;
            wrote = scanPass(pass.what, pass.force, pass.first) || wrote;
        }
        if (wrote) {
            if (s_logFd >= 0) {
                fsync(s_logFd);
            }
            // Same for the log of the app (the lines that are not written
            // out yet are lost with a SIGKILL); the main thread logs the new
            // lines of signals.log
            notifyMainThread('l');
            mixxx::Logging::flushLogFile(true, 300);
        }
    }
    return nullptr;
}

void sigintHandler(int, siginfo_t* pInfo, void*) {
    const int savedErrno = errno;
    LineBuffer line;
    line.add(realtimeMs());
    line.add(" SIGINT");
    addSender(&line, pInfo);
    if (sentByOtherProcess(pInfo)) {
        if (pInfo->si_uid == 0) {
            // vold (root): a drive with open files of ours is going away.
            // The log is written out line by line from now on, and the
            // thread of the forced release lists the open files and cuts
            // off the ones that stay open
            s_ignoreTermUntilNs.store(monotonicNs() + kIgnoreTermAfterSigintNs);
            mixxx::Logging::flushEveryLineFor(kFlushEveryLineMillis);
            wakeForcedReleaseThread('i');
        }
        notifyMainThread('i');
        line.add(" -> ignored, releasing the files on removable drives");
    } else {
        line.add(" -> ignored");
    }
    line.writeLine();
    errno = savedErrno;
}

void sigtermHandler(int, siginfo_t* pInfo, void*) {
    const int savedErrno = errno;
    LineBuffer line;
    line.add(realtimeMs());
    line.add(" SIGTERM");
    addSender(&line, pInfo);
    if (sentByOtherProcess(pInfo) && pInfo->si_uid == 0 &&
            monotonicNs() < s_ignoreTermUntilNs.load()) {
        line.add(" -> ignored, still releasing the files of the removed drive");
        line.writeLine();
        // Last chance before the SIGKILL: cut off whatever is still open
        mixxx::Logging::flushEveryLineFor(kFlushEveryLineMillis);
        wakeForcedReleaseThread('t');
        notifyMainThread('t');
        errno = savedErrno;
        return;
    }
    line.add(" -> terminating");
    line.writeLine();
    // Default action once the handler returns (SIGTERM is blocked until
    // then): the exit reason stays "SIGNALED 15".
    signal(SIGTERM, SIG_DFL);
    raise(SIGTERM);
    errno = savedErrno;
}

/// The package name is the process name (it differs per build: org.mixxx,
/// private, Play)
QByteArray packageName() {
    QByteArray package = QByteArrayLiteral("org.mixxx");
    const int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        char buffer[256] = {};
        const ssize_t length = read(fd, buffer, sizeof(buffer) - 1);
        close(fd);
        if (length > 0) {
            QByteArray process(buffer);
            process = process.split(':').value(0);
            if (!process.isEmpty()) {
                package = process;
            }
        }
    }
    return package;
}

QString exitReasonName(int reason) {
    // android.app.ApplicationExitInfo.REASON_*
    switch (reason) {
    case 1:
        return QStringLiteral("EXIT_SELF");
    case 2:
        return QStringLiteral("SIGNALED");
    case 3:
        return QStringLiteral("LOW_MEMORY");
    case 4:
        return QStringLiteral("CRASH");
    case 5:
        return QStringLiteral("CRASH_NATIVE");
    case 6:
        return QStringLiteral("ANR");
    case 7:
        return QStringLiteral("INITIALIZATION_FAILURE");
    case 8:
        return QStringLiteral("PERMISSION_CHANGE");
    case 9:
        return QStringLiteral("EXCESSIVE_RESOURCE_USAGE");
    case 10:
        return QStringLiteral("USER_REQUESTED");
    case 11:
        return QStringLiteral("USER_STOPPED");
    case 12:
        return QStringLiteral("DEPENDENCY_DIED");
    case 13:
        return QStringLiteral("OTHER");
    case 14:
        return QStringLiteral("FREEZER");
    case 15:
        return QStringLiteral("PACKAGE_STATE_CHANGE");
    case 16:
        return QStringLiteral("PACKAGE_UPDATED");
    default:
        return QStringLiteral("UNKNOWN");
    }
}

} // namespace

const char* removableVolumeId(const char* path, size_t* pLength) {
    if (!path || path[0] != '/') {
        return nullptr;
    }
    const char* segments[4];
    size_t lengths[4];
    int count = 0;
    const char* p = path;
    while (count < 4) {
        while (*p == '/') {
            ++p;
        }
        if (!*p) {
            break;
        }
        segments[count] = p;
        while (*p && *p != '/') {
            ++p;
        }
        lengths[count] = static_cast<size_t>(p - segments[count]);
        ++count;
    }
    int idIndex = -1;
    if (count >= 2 && segmentIs(segments[0], lengths[0], "storage")) {
        idIndex = 1;
    } else if (count >= 3 && segmentIs(segments[0], lengths[0], "mnt") &&
            segmentIs(segments[1], lengths[1], "media_rw")) {
        idIndex = 2;
    } else if (count >= 4 && segmentIs(segments[0], lengths[0], "mnt") &&
            (segmentIs(segments[1], lengths[1], "user") ||
                    segmentIs(segments[1], lengths[1], "pass_through") ||
                    segmentIs(segments[1], lengths[1], "androidwritable"))) {
        idIndex = 3;
    }
    if (idIndex < 0) {
        return nullptr;
    }
    const char* id = segments[idIndex];
    const size_t length = lengths[idIndex];
    if (segmentIs(id, length, "emulated") || segmentIs(id, length, "self") ||
            segmentIs(id, length, "primary")) {
        return nullptr;
    }
    if (pLength) {
        *pLength = length;
    }
    return id;
}

void install() {
    std::snprintf(s_logPath,
            sizeof(s_logPath),
            "/data/user/0/%s/files/signals.log",
            packageName().constData());
    struct stat st;
    if (stat(s_logPath, &st) == 0 && st.st_size > kMaxLogSize) {
        char oldPath[sizeof(s_logPath) + 4];
        std::snprintf(oldPath, sizeof(oldPath), "%s.1", s_logPath);
        rename(s_logPath, oldPath);
    }
    s_logFd = open(s_logPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (pipe2(s_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        s_pipe[0] = -1;
        s_pipe[1] = -1;
    }
    // One thread for the whole life of the process (install() running again
    // would leave two of them using the same buffers)
    if (s_watchPipe[0] >= 0) {
        // already started
    } else if (pipe2(s_watchPipe, O_NONBLOCK | O_CLOEXEC) == 0) {
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstacksize(&attributes, 128 * 1024);
        pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
        pthread_t thread;
        if (pthread_create(&thread, &attributes, forcedReleaseThread, nullptr) != 0) {
            __android_log_write(ANDROID_LOG_ERROR,
                    kLogTag,
                    "cannot start the thread of the forced release");
            close(s_watchPipe[0]);
            close(s_watchPipe[1]);
            s_watchPipe[0] = -1;
            s_watchPipe[1] = -1;
        }
        pthread_attr_destroy(&attributes);
    } else {
        s_watchPipe[0] = -1;
        s_watchPipe[1] = -1;
    }

    struct sigaction sa = {};
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = sigintHandler;
    sigaction(SIGINT, &sa, nullptr);
    sa.sa_sigaction = sigtermHandler;
    sigaction(SIGTERM, &sa, nullptr);
}

int sigintPipeReadFd() {
    return s_pipe[0];
}

QStringList takeNewLogLines() {
    QStringList lines;
    QFile file(QString::fromUtf8(s_logPath));
    if (s_logPath[0] == '\0' || !file.open(QIODevice::ReadOnly)) {
        return lines;
    }
    if (file.size() < s_logReadOffset) {
        s_logReadOffset = 0;
    }
    file.seek(s_logReadOffset);
    const QByteArray data = file.readAll();
    s_logReadOffset += data.size();
    const QList<QByteArray> rawLines = data.split('\n');
    for (const QByteArray& rawLine : rawLines) {
        if (rawLine.isEmpty()) {
            continue;
        }
        const int space = rawLine.indexOf(' ');
        bool ok = false;
        const qint64 ms = rawLine.left(space).toLongLong(&ok);
        if (space > 0 && ok) {
            lines.append(QDateTime::fromMSecsSinceEpoch(ms).toString(
                                 QStringLiteral("dd/MM HH:mm:ss.zzz")) +
                    QString::fromUtf8(rawLine.mid(space)));
        } else {
            lines.append(QString::fromUtf8(rawLine));
        }
    }
    return lines;
}

void logPreviousExits() {
    QStringList signalLines = takeNewLogLines();
    if (!signalLines.isEmpty()) {
        // The last ones are enough: the file keeps the rest
        constexpr int kMaxLines = 20;
        if (signalLines.size() > kMaxLines) {
            signalLines = signalLines.mid(signalLines.size() - kMaxLines);
        }
        qInfo() << "Signals received by earlier runs (files/signals.log):";
        for (const QString& line : std::as_const(signalLines)) {
            qInfo().noquote() << "  " << line;
        }
    }

    QJniEnvironment env;
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return;
    }
    QJniObject activityManager = context.callObjectMethod("getSystemService",
            "(Ljava/lang/String;)Ljava/lang/Object;",
            QJniObject::fromString(QStringLiteral("activity")).object<jstring>());
    if (!activityManager.isValid()) {
        env.checkAndClearExceptions();
        return;
    }
    // null package name = this app; all pids; the last 5 exits
    QJniObject exits = activityManager.callObjectMethod("getHistoricalProcessExitReasons",
            "(Ljava/lang/String;II)Ljava/util/List;",
            static_cast<jstring>(nullptr),
            jint(0),
            jint(5));
    if (env.checkAndClearExceptions() || !exits.isValid()) {
        return;
    }
    const jint count = exits.callMethod<jint>("size");
    qInfo() << "Last process exits recorded by Android:";
    for (jint i = 0; i < count; ++i) {
        QJniObject exitInfo = exits.callObjectMethod("get", "(I)Ljava/lang/Object;", i);
        if (!exitInfo.isValid()) {
            continue;
        }
        const jlong timestamp = exitInfo.callMethod<jlong>("getTimestamp");
        const jint reason = exitInfo.callMethod<jint>("getReason");
        const jint status = exitInfo.callMethod<jint>("getStatus");
        const jint pid = exitInfo.callMethod<jint>("getPid");
        const jint importance = exitInfo.callMethod<jint>("getImportance");
        const QString description =
                exitInfo.callObjectMethod("getDescription", "()Ljava/lang/String;")
                        .toString();
        qInfo().noquote() << "  "
                          << QDateTime::fromMSecsSinceEpoch(timestamp).toString(
                                     QStringLiteral("dd/MM HH:mm:ss.zzz"))
                          << "pid" << pid << "reason" << reason << exitReasonName(reason)
                          << "status" << status << "importance" << importance
                          << "description" << (description.isEmpty() ? "-" : description);
    }
    env.checkAndClearExceptions();
}

} // namespace androidsignals
} // namespace mixxx

#endif // __ANDROID__
