#pragma once

#include "content/player_settings.hpp"
#include "input/driving.hpp"
#include "input/wheel.hpp"
#include "sim/car_data.hpp"
#include "sim/ffb_shaper.hpp"

/// The player's settings as the drive's own tunings: what each saved field becomes. Only the settings' types are
/// used here (no file is read), so this needs no link to `lcd_content`.

namespace lcd {

AssistTuning assistTuning(const AssistSliders& sliders);
PadTuning padTuning(const PadSettings& pad);
/// @param preset the aids' ("pro", "semi_pro", "assisted"): on pro the keys' pedals get no help
KeyTuning keyTuning(const KeyboardSettings& keys, const std::string& preset);
/// The wheel's rotation, dead zone, filter and brake curve
WheelTuning wheelTuning(const WheelSettings& wheel);
/// @param car whose own strength and minimum force, where it has them, come before the wheel's (`garageKey`)
FfbSettings ffbSettings(const WheelSettings& wheel, const std::string& car = {});

/// The wheel's settings for a base of this type where the player chose none: each field the file leaves at the
/// web's (direct drive) default takes the type's own, as the web's first-run wheel setup would set it
WheelSettings wheelForBase(const WheelSettings& wheel, const std::string& baseType);

/// The car's TC and ABS for the preset ("pro", "semi_pro", "assisted")
AidLevels aidLevels(const CarData& car, const std::string& preset);

} // namespace lcd
