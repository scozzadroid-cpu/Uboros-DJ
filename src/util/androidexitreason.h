#pragma once

#ifdef __ANDROID__
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace mixxx {

/// How the previous run of the app ended (ApplicationExitInfo.REASON_* of Android),
/// or -1 when it is not known: first start, no record, not Android. Read once.
inline int previousExitReason() {
#ifdef __ANDROID__
    static const int s_reason = []() {
        QJniEnvironment env;
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) {
            return -1;
        }
        QJniObject service = activity.callObjectMethod("getSystemService",
                "(Ljava/lang/String;)Ljava/lang/Object;",
                QJniObject::fromString(QStringLiteral("activity")).object<jstring>());
        int reason = -1;
        if (service.isValid()) {
            // The running process is not in the history yet: entry 0 is the last one
            // that died.
            QJniObject list = service.callObjectMethod("getHistoricalProcessExitReasons",
                    "(Ljava/lang/String;II)Ljava/util/List;",
                    activity.callObjectMethod<jstring>("getPackageName").object<jstring>(),
                    0,
                    1);
            if (list.isValid() && !list.callMethod<jboolean>("isEmpty")) {
                QJniObject info = list.callObjectMethod("get", "(I)Ljava/lang/Object;", 0);
                if (info.isValid()) {
                    reason = info.callMethod<jint>("getReason");
                }
            }
        }
        if (env.checkAndClearExceptions()) {
            return -1;
        }
        return reason;
    }();
    return s_reason;
#else
    return -1;
#endif
}

/// The previous run crashed: 4 CRASH, 5 CRASH_NATIVE, 6 ANR
inline bool previousRunCrashed() {
    const int reason = previousExitReason();
    return reason == 4 || reason == 5 || reason == 6;
}

} // namespace mixxx
