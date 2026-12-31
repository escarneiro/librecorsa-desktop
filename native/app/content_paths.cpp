#include "app/content_paths.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace lcd {

QString builtInFile(const QString& relative) {
    const QString installed =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral(LCD_DATA_FROM_BIN "/") + relative);
    if (QFileInfo::exists(installed))
        return QDir::cleanPath(installed);
    return QStringLiteral(LCD_SOURCE_CONTENT "/") + relative;
}

namespace {

QString installedData() {
    return QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral(LCD_DATA_FROM_BIN)));
}

} // namespace

QString builtInFolder() {
    const QString installed = installedData();
    return QFileInfo::exists(installed) ? installed : QStringLiteral(LCD_SOURCE_CONTENT);
}

QString ownModFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mods";
}

QString ownMusicFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/music";
}

QString converterBundle() {
    for (const QString& folder : {installedData() + "/converter", QStringLiteral(LCD_BUILT_CONVERTER)})
        if (QFileInfo(folder + "/desktop.json").isFile())
            return folder;
    return {};
}

QString converterFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/converter";
}

QString shippedFolder() {
    const QString installed = installedData();
    if (QFileInfo::exists(installed))
        return QFileInfo(installed + "/shipped").isDir() ? installed + "/shipped" : QString();
    return QFileInfo(QStringLiteral(LCD_SOURCE_SHIPPED)).isDir() ? QStringLiteral(LCD_SOURCE_SHIPPED) : QString();
}

QString repositoryModFolder() {
    // An installed program never reads the build machine's folders
    if (!QFileInfo::exists(installedData()) && QFileInfo(QStringLiteral(LCD_SOURCE_MODS)).isDir())
        return QStringLiteral(LCD_SOURCE_MODS);
    return {};
}

QString builtInRecording() {
    const QString file = QStringLiteral(LCD_SOURCE_RECORDING);
    return QFileInfo::exists(file) ? file : QString();
}

} // namespace lcd
