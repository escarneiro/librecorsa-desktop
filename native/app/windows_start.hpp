// windows_start: what a program with windows needs on Windows and nowhere else

#pragma once

#include <QString>

namespace lcd {

/// Writes to the terminal that started the program, if one did, and has the system wake threads to the millisecond: by
/// default they sleep 15.6 ms at a time, and the physics and the wheel's forces have 2 ms steps
void startOnWindows();
/// Shows why the program can't start, where no terminal does
void showProblem(const QString& why);

} // namespace lcd
