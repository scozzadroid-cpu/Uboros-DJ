#pragma once

#include <QStringList>

class LegacyControllerMapping;

namespace mixxx {

/// The functions of a DJ controller that the given mapping does not use, as
/// ids ("play", "stems"...) in a fixed order. Read from the text of the mapping
/// and of its own scripts: also for the mappings made or changed by the user.
QStringList missingMappingFunctions(const LegacyControllerMapping& mapping);

/// The same from the text (without comments), for the tests
QStringList missingMappingFunctions(const QString& text);

} // namespace mixxx
