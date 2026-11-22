#pragma once

#include <QFlags>

namespace mixxx {

enum class LogLevel {
    Critical = 0,
    Warning = 1,
    Info = 2,
    Debug = 3,
    Trace = 4, // DEPRECATED (not available in Qt, used for profiling etc.)
};

enum class LogFlag {
    None = 0,
    LogToFile = 1,
    DebugAssertBreak = 1 << 1,
};
Q_DECLARE_FLAGS(LogFlags, LogFlag);
Q_DECLARE_OPERATORS_FOR_FLAGS(LogFlags);

/// Default log level for (console) logs.
constexpr LogLevel kLogLevelDefault = LogLevel::Warning;
constexpr qint64 kLogMaxFileSizeDefault = 100'000'000; // 100 MB

/// Default log level for flushing the buffered log stream.
/// This is required to ensure that all buffered messages have
/// been written before Mixxx crashes.
constexpr LogLevel kLogFlushLevelDefault = LogLevel::Critical;

/// Utility class for accessing the logging settings that are
/// configured at startup.
class Logging {
  public:
    /// Limits from the user settings, for the next initialize(): the largest size of the log file in
    /// bytes (-1 = no limit, kLogLimitFromCommandLine = what --log-max-file-size says) and the
    /// number of older log files kept (mixxx.log.1 ...). Call before initialize().
    static constexpr qint64 kLogLimitFromCommandLine = -2;
    static void setConfiguredLimits(qint64 maxFileSizeBytes, int maxOldFiles);

    // These are not thread safe. Only call them on Mixxx startup and shutdown.
    static void initialize(
            const QString& logDirPath,
            LogLevel logLevel,
            LogLevel logFlushLevel,
            LogFlags flags);

    // Sets only the loglevel without the on-disk settings. Used by mixxx-test.
    static void setLogLevel(
            LogLevel logLevel) {
        s_logLevel = logLevel;
    }

    static void shutdown();

    /// Writes the buffered lines of the log file out to the operating system.
    /// With alsoSync they are also forced to the storage (fsync, Unix only).
    /// With a lock timeout (milliseconds) it gives up instead of waiting
    /// forever for a thread that holds the log (returns false then).
    static bool flushLogFile(bool alsoSync = false, int lockTimeoutMillis = -1);

    /// For the given time every line is written out at once (not only the
    /// ones of the flush level): used while something is going wrong (the
    /// process can be killed any moment and the buffered lines would be
    /// lost). Safe to call from a signal handler.
    static void flushEveryLineFor(int millis);

    static bool shouldFlush(
            LogLevel logFlushLevel) {
        // Log levels are ordered by severity, i.e. more
        // severe log levels have a lower ordinal
        return s_logFlushLevel >= logFlushLevel;
    }

    static bool enabled(
            LogLevel logLevel) {
        return s_logLevel >= logLevel;
    }

  private:
    // Almost constant, i.e. initialized once at startup and
    // then could safely be read from multiple threads.
    static LogLevel s_logLevel;
    static LogLevel s_logFlushLevel;

    Logging() = delete;
};

} // namespace mixxx
