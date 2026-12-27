#include "app/windows_start.hpp"

// First, as the others need it
#include <windows.h>

#include <timeapi.h>

#include <cstdio>

namespace lcd {

void startOnWindows() {
    timeBeginPeriod(1);
    // Output that goes to a file or another program stays there
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS) != 0) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
        SetConsoleOutputCP(CP_UTF8);
    }
}

void showProblem(const QString& why) {
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN && GetConsoleWindow() == nullptr)
        MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(why.utf16()), L"LibreCorsa Desktop", MB_OK | MB_ICONERROR);
}

} // namespace lcd
