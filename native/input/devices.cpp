#include "input/devices.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <stdexcept>

namespace lcd {

namespace {

/// Both ends of the range come out as exactly -1 and 1
double normalised(Sint16 v) {
    return v < 0 ? v / 32768.0 : v / 32767.0;
}

void read(SDL_Joystick* joystick, InputDevice& device) {
    for (std::size_t i = 0; i < device.axes.size(); i++) {
        const Sint16 raw = SDL_GetJoystickAxis(joystick, static_cast<int>(i));
        InputAxis& axis = device.axes[i];
        // The made-up value is the lowest. A device really resting there is believed once it moves.
        axis.heard = axis.heard || raw != SDL_JOYSTICK_AXIS_MIN;
        axis.value = normalised(raw);
    }
    for (std::size_t i = 0; i < device.buttons.size(); i++)
        device.buttons[i] = SDL_GetJoystickButton(joystick, static_cast<int>(i));
}

InputDevice describe(SDL_JoystickID id, SDL_Joystick* joystick) {
    InputDevice device;
    device.id = id;
    const char* name = SDL_GetJoystickName(joystick);
    device.name = name != nullptr ? name : "Unnamed device";
    device.vendor = SDL_GetJoystickVendor(joystick);
    device.product = SDL_GetJoystickProduct(joystick);
    // -1 on failure
    device.axes.resize(static_cast<std::size_t>(std::max(0, SDL_GetNumJoystickAxes(joystick))));
    device.buttons.resize(static_cast<std::size_t>(std::max(0, SDL_GetNumJoystickButtons(joystick))));
    return device;
}

} // namespace

InputDevices::InputDevices() {
    // SDL has no window, so it would take us to be in the background always
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Ctrl+C stays ours
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_Init(SDL_INIT_JOYSTICK))
        throw std::runtime_error(std::string("Can't look for wheels and gamepads: ") + SDL_GetError());
    // We ask for the state; nobody would empty the queue
    SDL_SetJoystickEventsEnabled(false);
}

InputDevices::~InputDevices() {
    for (const auto& [id, joystick] : open_)
        SDL_CloseJoystick(joystick);
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

bool InputDevices::poll() {
    SDL_UpdateJoysticks();
    int count = 0;
    SDL_JoystickID* found = SDL_GetJoysticks(&count);
    const std::vector<SDL_JoystickID> present(found, found + (found != nullptr ? count : 0));
    SDL_free(found);

    bool changed = std::erase_if(devices_, [&](const InputDevice& d) {
                       if (std::ranges::find(present, d.id) != present.end())
                           return false;
                       SDL_CloseJoystick(open_.extract(d.id).mapped());
                       return true;
                   }) > 0;
    for (const SDL_JoystickID id : present) {
        if (open_.contains(id))
            continue;
        // May fail just after plugging in, before we are allowed to read it: tried again at the next poll
        SDL_Joystick* joystick = SDL_OpenJoystick(id);
        if (joystick == nullptr)
            continue;
        open_.emplace(id, joystick);
        devices_.push_back(describe(id, joystick));
        changed = true;
    }
    for (InputDevice& d : devices_)
        read(open_.at(d.id), d);
    return changed;
}

} // namespace lcd
