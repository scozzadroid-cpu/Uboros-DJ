#include "util/androidsignals.h"

#ifdef __ANDROID__

#include <android/log.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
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

namespace mixxx {
namespace androidsignals {

namespace {

constexpr const char* kLogTag = "mixxx-signal";
// A SIGTERM from root this long after a SIGINT from another process is
// ignored: vold is waiting for the files on the removed drive to be closed.
constexpr int64_t kIgnoreTermAfterSigintNs = 20LL * 1000 * 1000 * 1000;
// files/signals.log is moved to signals.log.1 above this size
constexpr off_t kMaxLogSize = 128 * 1024;

int s_logFd = -1;
int s_pipe[2] = {-1, -1};
std::atomic<int64_t> s_ignoreTermUntilNs{0};
char s_logPath[256] = {};
qint64 s_logReadOffset = 0;

int64_t monotonicNs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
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

void sigintHandler(int, siginfo_t* pInfo, void*) {
    const int savedErrno = errno;
    LineBuffer line;
    line.add(realtimeMs());
    line.add(" SIGINT");
    addSender(&line, pInfo);
    if (sentByOtherProcess(pInfo)) {
        if (pInfo->si_uid == 0) {
            // vold (root): a drive with open files of ours is going away
            s_ignoreTermUntilNs.store(monotonicNs() + kIgnoreTermAfterSigintNs);
        }
        if (s_pipe[1] >= 0) {
            const char byte = 'i';
            ssize_t ignored = write(s_pipe[1], &byte, 1);
            (void)ignored;
        }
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
