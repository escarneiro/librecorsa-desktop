#pragma once

#include <QString>

namespace lcd {

/// A file of the content that comes with the program, such as "tracks/test_pad/track_data.json": from the data
/// folder beside an installed program (`share/librecorsa-desktop/`), else from the repository it was built from.
/// The installed one wins, so a package never reads the build machine's folders. Needs the QGuiApplication.
QString builtInFile(const QString& relative);

/// The recorded lap the panel plays, made by the trace recorder and kept out of packages: empty when this
/// computer has none.
QString builtInRecording();

} // namespace lcd
