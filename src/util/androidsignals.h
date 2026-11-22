#pragma once

#ifdef __ANDROID__

#include <QStringList>
#include <cstddef>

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
/// Whatever stays open on the drive after that would still get the app killed
/// with SIGKILL, whoever holds it (a leak, a thread that is blocked on the
/// vanished drive): a thread of its own lists the open files and mappings of
/// the removable volumes into signals.log at the SIGINT, and cuts off the
/// ones that remain 1 s and 2 s after it and at the SIGTERM (and a bit
/// later again): each file descriptor is replaced by one of /dev/null (dup3
/// onto the same number, so its owner keeps a valid descriptor and reads end
/// of file), each mapping by an anonymous one of the same range (zeros), and
/// a working directory on the drive is moved to "/". Every line is also
/// written out of the log buffer at once from the first signal on.
///
/// Every signal is written with its sender (pid, uid, /proc/<pid>/cmdline
/// when readable) to files/signals.log, which survives the process: logcat is
/// overwritten within minutes.
void install();

/// Read end of a pipe that receives one byte for each signal of interest:
/// 'i' = SIGINT sent by another process (release the players), 't' = SIGTERM
/// of vold that was ignored, 'l' = new lines in signals.log (forced release).
/// -1 if install() was not called or the pipe failed.
int sigintPipeReadFd();

/// The id of the removable volume the path is on (the pointer into `path`,
/// the length in *pLength): "4AC1-4E1A" for /storage/4AC1-4E1A/..., also for
/// /mnt/media_rw/<id>/..., /mnt/user/<n>/<id>/..., /mnt/pass_through/<n>/<id>/...
/// Returns nullptr for the internal storage (emulated, self, primary) and any
/// other path. Only reads, no allocation: usable from a signal handler.
const char* removableVolumeId(const char* path, size_t* pLength);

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
