#include "app/content_paths.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace lcd {

QString builtInFile(const QString& relative) {
    const QString installed =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral(LCD_DATA_FROM_BIN "/") + relative);
    if (QFileInfo::exists(installed))
        return QDir::cleanPath(installed);
    return QStringLiteral(LCD_SOURCE_CONTENT "/") + relative;
}

QString builtInRecording() {
    const QString file = QStringLiteral(LCD_SOURCE_RECORDING);
    return QFileInfo::exists(file) ? file : QString();
}

} // namespace lcd
