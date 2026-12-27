#pragma once

#include <QString>

#include <string>

class QKeyEvent;

/// Keys by their place on the keyboard, named as the browser names them (KeyboardEvent.code): what the
/// bindings go by, so that the driving keys lie together on any layout
namespace lcd {

/// Empty for a key that has no name there
std::string keyCodeOf(const QKeyEvent& event);

/// What the key prints on this keyboard, in capitals: nothing where the event doesn't say, as with Ctrl held,
/// and for the keys of the number pad
QString printedOn(const QKeyEvent& event);

} // namespace lcd
