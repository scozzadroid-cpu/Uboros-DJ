#pragma once

#ifdef __ANDROID__
#include <QJniObject>
#include <QtCore/qnativeinterface.h>
#endif

namespace mixxx {
namespace androidpower {

/// Whether work that can wait (stem pass at the best quality, saving stems)
/// should be held back: 0 no, 1 the phone is hot (thermal status moderate or
/// worse), 2 battery under 30 % and not charging, or battery saver on.
/// Always 0 on other systems. A binder call: not for the audio thread.
inline int backgroundBlock() {
#ifdef __ANDROID__
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    return static_cast<int>(QJniObject::callStaticMethod<jint>(
            "org/mixxx/PowerState",
            "backgroundBlock",
            "(Landroid/content/Context;)I",
            context.object<jobject>()));
#else
    return 0;
#endif
}

} // namespace androidpower
} // namespace mixxx
