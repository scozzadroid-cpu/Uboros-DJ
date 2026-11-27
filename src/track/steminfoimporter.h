#pragma once

#include <QMimeType>

#include "track/steminfo.h"

namespace mixxx {

/// Importer class for StemInfo objects that contains metadata about the stems of a track.
class StemInfoImporter {
  public:
    static QList<StemInfo> importStemInfos(
            const QString& filePath);

    /// The gain, in dB, the stems of the file were lowered by to keep their peaks
    /// below full scale: manifest key "uboros": {"gain_db": -3.7}. Playing the
    /// stems back at -gain_db restores the level of the original track (whose
    /// replaygain and cues the deck keeps using). 0 when the file has no such
    /// key or its value is not between -24 and 0 dB.
    static double importGainDb(
            const QString& filePath);

    static bool maybeStemFile(
            const QString& aFileName, QMimeType mimeType = QMimeType());

    static bool hasStemAtom(
            const QString& aFileName);
};

} // namespace mixxx
