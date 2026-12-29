#include "app/program_restart.hpp"

#include <QCoreApplication>
#include <QStringList>

#include <cstdio>
#include <vector>

#ifdef Q_OS_WIN
#include <QProcess>
#else
#include <unistd.h>
#endif

namespace lcd {

bool startProgramAgain([[maybe_unused]] std::vector<std::string> arguments) {
    std::fflush(nullptr);
#ifdef Q_OS_WIN
    return QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                   QCoreApplication::arguments().mid(1));
#else
    // In this one's place: an AppImage's files and a Flatpak's sandbox are there only as long as this process
    // is.
    std::vector<char*> list;
    for (std::string& argument : arguments)
        list.push_back(argument.data());
    list.push_back(nullptr);
    const QByteArray program = QCoreApplication::applicationFilePath().toLocal8Bit();
    execv(program.constData(), list.data());
    return false;
#endif
}

} // namespace lcd
