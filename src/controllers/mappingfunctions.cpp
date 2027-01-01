#include "controllers/mappingfunctions.h"

#include <QFile>
#include <QRegularExpression>

#include "controllers/legacycontrollermapping.h"

namespace mixxx {

namespace {

struct Function {
    const char* id;
    // Controls and classes of midi-components-0.0.js that do it
    const char* pattern;
};

constexpr Function kFunctions[] = {
        {"play", R"(\bplay\b|\bplay_indicator\b|\.PlayButton\b)"},
        {"cue", R"(\bcue_(default|gotoandplay|gotoandstop|cdj|simple|play|set)\b|\.CueButton\b)"},
        {"sync", R"(\bbeatsync|\bsync_(enabled|leader|master|mode|key)\b|\.SyncButton\b)"},
        {"tempo", R"(\brate\b|\brate_(perm|temp|set)|\brateRange\b)"},
        {"jog", R"(\bscratch(2|Tick|Enable)|\bjog\b|\bwheel\b|\.JogWheel)"},
        {"hotcues", R"(\bhotcue_|\.HotcueButton\b)"},
        {"loops", R"(\bbeatloop|\bloop_(in|out|enabled|halve|double|scale|toggle)\b|\breloop|\.LoopToggleButton\b)"},
        {"eq", R"(EqualizerRack|\bfilter(High|Mid|Low)\b)"},
        {"filter", R"(QuickEffectRack)"},
        {"volume", R"([">'](volume)["<'])"},
        {"crossfader", R"(\bcrossfader\b)"},
        {"headphones", R"(\bpfl\b)"},
        {"library",
                R"(\bLoadSelected|\[Library\]|\bSelect(NextTrack|PrevTrack|TrackKnob)\b|\bMove(Vertical|Up|Down)\b)"},
        {"effects", R"(EffectRack1|\bEffectUnit\b)"},
        // The EQ knobs become stem volumes with a button (DDJ-FLX4, DDJ-200)
        {"stemEq", R"(\beqToStems|\bsmartCfxHeld\b)"},
        {"stems", R"(CommonStems|_Stem\d|_Stem["'])"},
};

QString readText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

QString withoutComments(QString text) {
    static const QRegularExpression block(QStringLiteral(R"(/\*.*?\*/|<!--.*?-->)"),
            QRegularExpression::DotMatchesEverythingOption);
    // Not the "//" of an address
    static const QRegularExpression line(QStringLiteral(R"((?<!:)//[^\n]*)"));
    // The texts for the user name functions too
    static const QRegularExpression description(
            QStringLiteral(R"(<(info|description)>.*?</\1>)"),
            QRegularExpression::DotMatchesEverythingOption);
    return text.remove(block).remove(line).remove(description);
}

} // namespace

QStringList missingMappingFunctions(const QString& text) {
    QStringList missing;
    for (const Function& function : kFunctions) {
        const QRegularExpression pattern(QString::fromLatin1(function.pattern));
        if (!pattern.match(text).hasMatch()) {
            missing.append(QString::fromLatin1(function.id));
        }
    }
    return missing;
}

QStringList missingMappingFunctions(const LegacyControllerMapping& mapping) {
    QString text = withoutComments(readText(mapping.filePath()));
    if (text.isEmpty()) {
        // Not readable: nothing is known, so nothing is reported
        return {};
    }
    const auto scripts = mapping.getScriptFiles();
    for (const auto& script : scripts) {
        // The shared libraries contain every function, used or not
        if (script.name.startsWith(QLatin1String("midi-components")) ||
                script.name.startsWith(QLatin1String("lodash")) ||
                script.name.startsWith(QLatin1String("common-"))) {
            continue;
        }
        text += QLatin1Char('\n');
        text += withoutComments(readText(script.file.absoluteFilePath()));
    }
    return missingMappingFunctions(text);
}

} // namespace mixxx
