#pragma once

#ifdef __ANDROID__

#include <QStringList>

namespace mixxx {
namespace androidsignals {

/// Installs the SIGINT and SIGTERM handlers. Call first thing in main().
///
/// When a USB drive goes away (unplugged, or the USB hub drops), vold looks
/// for processes with files open on it and sends them SIGINT, then SIGTERM,
/// then SIGKILL until none is left (AOSP PublicVolume::doUnmount() ->
/// KillProcessesUsingPath()). The SIGINT is ignored and reported through
/// sigintPipeReadFd(), so that the files can be released (see
/// RemovableDriveGuard). A SIGTERM from root in the next 20 s is ignored as
/// well, to give the release time to finish before vold's next look;
/// any other SIGTERM keeps its default action.
///
/// Every signal is written with its sender (pid, uid, /proc/<pid>/cmdline
/// when readable) to files/signals.log, which survives the process: logcat is
/// overwritten within minutes.
void install();

/// Read end of a pipe that receives one byte for each SIGINT sent by another
/// process; -1 if install() was not called or the pipe failed.
int sigintPipeReadFd();

/// The lines of files/signals.log written since the last call (the previous
/// runs at start-up), with the times converted to local time.
QStringList takeNewLogLines();

/// Logs the last process exit reasons recorded by Android
/// (ActivityManager.getHistoricalProcessExitReasons) and the signals of the
/// previous runs. Call once the Mixxx log is set up.
void logPreviousExits();

} // namespace androidsignals
} // namespace mixxx

#endif // __ANDROID__
