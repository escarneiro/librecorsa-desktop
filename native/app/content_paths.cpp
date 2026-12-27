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

QStringList modFolders() {
    QStringList out;
    const QString own = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mods";
    if (QFileInfo(own).isDir())
        out.append(own);
    // An installed program never reads the build machine's folders
    if (!QFileInfo::exists(installedData()) && QFileInfo(QStringLiteral(LCD_SOURCE_MODS)).isDir())
        out.append(QStringLiteral(LCD_SOURCE_MODS));
    return out;
}

QString builtInRecording() {
    const QString file = QStringLiteral(LCD_SOURCE_RECORDING);
    return QFileInfo::exists(file) ? file : QString();
}

} // namespace lcd
