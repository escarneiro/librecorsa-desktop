#pragma once

#include <QString>
#include <QStringList>

namespace lcd {

/// A file of the content that comes with the program, such as "tracks/test_pad/track_data.json": from the data
/// folder beside an installed program (`share/librecorsa-desktop/`), else from the repository it was built from.
/// The installed one wins, so a package never reads the build machine's folders. Needs the QGuiApplication.
QString builtInFile(const QString& relative);

/// The folder of the content that comes with the program, as builtInFile finds it
QString builtInFolder();

/// The player's own folder of mod packages, `mods` in the system's data folder for the program. It needn't
/// exist.
QString ownModFolder();

/// Where the game keeps what it downloaded from its content server, beside the usual mods folder. It needn't
/// exist.
QString downloadsFolder();

/// The player's own folder of music, beside it. It needn't exist.
QString ownMusicFolder();

/// The tools that convert other games' content, as they come with the program (native/converter); empty for a
/// program built without them
QString converterBundle();

/// Where they are set up, with what they run on: on this computer only, as it is hundreds of megabytes
QString converterFolder();

/// The cars and circuits sent with the program (native/packaging/content/pack.py makes them; the repository has none);
/// empty where there are none
QString shippedFolder();

/// The recorded lap the panel plays, made by the trace recorder and kept out of packages: empty when this
/// computer has none.
QString builtInRecording();

} // namespace lcd
