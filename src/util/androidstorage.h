#pragma once

#include <QString>

#ifdef __ANDROID__
#include <QJniObject>
#include <QtCore/qnativeinterface.h>
#endif

namespace mixxx {
namespace androidstorage {

/// True when the app has the "all files" permission in its manifest
/// (sideloaded builds). The Google Play build has not: it is limited to the
/// audio files of the shared storage and to the public Music, Documents and
/// Download folders.
inline bool declaresAllFilesAccess() {
#ifdef __ANDROID__
    static const bool declared = []() {
        QJniObject context = QNativeInterface::QAndroidApplication::context();
        return static_cast<bool>(QJniObject::callStaticMethod<jboolean>(
                "org/mixxx/StorageAccess",
                "declaresAllFilesAccess",
                "(Landroid/content/Context;)Z",
                context.object<jobject>()));
    }();
    return declared;
#else
    return true;
#endif
}

/// Folder where the drives imported from USB are copied, one folder per
/// volume label. With all files access it is a folder in the root of the
/// internal storage; without it Android only lets an app create folders in the
/// public ones, so it goes to Documents.
inline QString rekordboxImportRoot() {
    return declaresAllFilesAccess()
            ? QStringLiteral("/storage/emulated/0/RekordboxUSB")
            : QStringLiteral("/storage/emulated/0/Documents/UborosDJ/RekordboxUSB");
}

} // namespace androidstorage
} // namespace mixxx
