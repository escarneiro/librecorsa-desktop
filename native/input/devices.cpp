#include "input/devices.hpp"

#include "input/wheel_driver.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <stdexcept>

namespace lcd {

namespace {

/// A wheel's rotation is read again after this many polls: about a second at 60 frames a second
constexpr unsigned kPollsPerRotation = 60;

/// Both ends of the range come out as exactly -1 and 1
double normalised(Sint16 v) {
    return v < 0 ? v / 32768.0 : v / 32767.0;
}

std::string gamepadButtonName(SDL_Gamepad* gamepad, SDL_GamepadButton button) {
    switch (SDL_GetGamepadButtonLabel(gamepad, button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return "Cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return "Circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
        return "Square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return "Triangle";
    default:
        break;
    }
    const char* name = SDL_GetGamepadStringForButton(button);
    return name != nullptr ? name : std::to_string(static_cast<int>(button));
}

} // namespace

InputDevices::Handle InputDevices::open(std::uint32_t id) {
    // SDL takes some wheels for gamepads too, their pedals for triggers: as they are, they can be calibrated
    if (SDL_IsGamepad(id) && SDL_GetJoystickTypeForID(id) != SDL_JOYSTICK_TYPE_WHEEL)
        return {SDL_OpenGamepad(id), nullptr};
    return {nullptr, SDL_OpenJoystick(id)};
}

void InputDevices::close(const Handle& handle) {
    if (handle.gamepad != nullptr)
        SDL_CloseGamepad(handle.gamepad);
    if (handle.joystick != nullptr)
        SDL_CloseJoystick(handle.joystick);
}

InputDevice InputDevices::describe(std::uint32_t id, const Handle& handle) {
    InputDevice device;
    device.id = id;
    device.gamepad = handle.gamepad != nullptr;
    SDL_Joystick* joystick = device.gamepad ? SDL_GetGamepadJoystick(handle.gamepad) : handle.joystick;
    const char* name = SDL_GetJoystickName(joystick);
    device.name = name != nullptr ? name : "Unnamed device";
    device.vendor = SDL_GetJoystickVendor(joystick);
    device.product = SDL_GetJoystickProduct(joystick);
    if (device.gamepad) {
        device.axes.resize(SDL_GAMEPAD_AXIS_COUNT);
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
            device.buttonNames.push_back(
                gamepadButtonName(handle.gamepad, static_cast<SDL_GamepadButton>(b)));
    } else {
        // -1 on failure
        device.axes.resize(static_cast<std::size_t>(std::max(0, SDL_GetNumJoystickAxes(joystick))));
        for (int b = 0; b < SDL_GetNumJoystickButtons(joystick); b++)
            device.buttonNames.push_back(std::to_string(b));
        device.hats.resize(static_cast<std::size_t>(std::max(0, SDL_GetNumJoystickHats(joystick))));
    }
    device.buttons.resize(device.buttonNames.size());
    return device;
}

void InputDevices::read(const Handle& handle, InputDevice& device) {
    for (std::size_t i = 0; i < device.axes.size(); i++) {
        const int which = static_cast<int>(i);
        const Sint16 raw = device.gamepad
                               ? SDL_GetGamepadAxis(handle.gamepad, static_cast<SDL_GamepadAxis>(which))
                               : SDL_GetJoystickAxis(handle.joystick, which);
        InputAxis& axis = device.axes[i];
        // The made-up value is the lowest. A device really resting there is believed once it moves.
        axis.heard = axis.heard || raw != SDL_JOYSTICK_AXIS_MIN;
        axis.value = normalised(raw);
    }
    for (std::size_t i = 0; i < device.buttons.size(); i++) {
        const int which = static_cast<int>(i);
        device.buttons[i] = device.gamepad
                                ? SDL_GetGamepadButton(handle.gamepad, static_cast<SDL_GamepadButton>(which))
                                : SDL_GetJoystickButton(handle.joystick, which);
    }
    for (std::size_t i = 0; i < device.hats.size(); i++)
        device.hats[i] = SDL_GetJoystickHat(handle.joystick, static_cast<int>(i));
}

InputDevices::InputDevices() {
    // SDL has no window, so it would take us to be in the background always
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Ctrl+C stays ours
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD))
        throw std::runtime_error(std::string("Can't look for wheels and gamepads: ") + SDL_GetError());
    // We ask for the state; nobody would empty the queue
    SDL_SetJoystickEventsEnabled(false);
    SDL_SetGamepadEventsEnabled(false);
}

InputDevices::~InputDevices() {
    for (const auto& [id, handle] : open_)
        close(handle);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

bool InputDevices::poll() {
    // Does what SDL_UpdateJoysticks does, and more
    SDL_UpdateGamepads();
    int count = 0;
    SDL_JoystickID* found = SDL_GetJoysticks(&count);
    const std::vector<SDL_JoystickID> present(found, found + (found != nullptr ? count : 0));
    SDL_free(found);

    bool changed = std::erase_if(devices_, [&](const InputDevice& d) {
                       if (std::ranges::find(present, d.id) != present.end())
                           return false;
                       close(open_.extract(d.id).mapped());
                       rotationFiles_.erase(d.id);
                       return true;
                   }) > 0;
    for (const SDL_JoystickID id : present) {
        if (open_.contains(id))
            continue;
        // May fail just after plugging in, before we are allowed to read it: tried again at the next poll
        const Handle handle = open(id);
        if (handle.gamepad == nullptr && handle.joystick == nullptr)
            continue;
        open_.emplace(id, handle);
        devices_.push_back(describe(id, handle));
        SDL_Joystick* joystick = handle.gamepad != nullptr ? SDL_GetGamepadJoystick(handle.gamepad) : handle.joystick;
        if (const char* path = SDL_GetJoystickPath(joystick); path != nullptr)
            if (auto file = rotationFile(path))
                rotationFiles_.emplace(id, std::move(*file));
        sinceRotations_ = kPollsPerRotation;
        changed = true;
    }
    // The player may change it in the driver's own tools meanwhile
    if (++sinceRotations_ >= kPollsPerRotation) {
        sinceRotations_ = 0;
        for (InputDevice& d : devices_)
            if (const auto file = rotationFiles_.find(d.id); file != rotationFiles_.end())
                d.rotation = readRotation(file->second);
    }
    for (InputDevice& d : devices_)
        read(open_.at(d.id), d);
    return changed;
}

} // namespace lcd
