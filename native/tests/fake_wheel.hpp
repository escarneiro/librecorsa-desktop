#pragma once

// A wheel that isn't there, made with Linux's uinput: it takes the forces sent to it and writes them down.

#include <fcntl.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

class FakeWheel {
public:
    struct Event {
        enum Kind { Force, Play, Stop, Erase } kind;
        std::chrono::steady_clock::time_point at;
        /// Of Force: + to the left as Linux has it, for 0x4000, and its length
        int level = 0;
        int direction = 0;
        int milliseconds = 0;
    };

    FakeWheel(const char* name, int vendor, int product) : fd_(open("/dev/uinput", O_RDWR | O_NONBLOCK)) {
        if (fd_ < 0)
            return;
        ioctl(fd_, UI_SET_EVBIT, EV_KEY);
        ioctl(fd_, UI_SET_KEYBIT, BTN_TRIGGER);
        ioctl(fd_, UI_SET_KEYBIT, BTN_THUMB);
        ioctl(fd_, UI_SET_EVBIT, EV_ABS);
        // The G29's axes, in its order
        for (const int axis : {ABS_X, ABS_Y, ABS_Z, ABS_RZ}) {
            uinput_abs_setup setup{};
            setup.code = static_cast<__u16>(axis);
            setup.absinfo.maximum = axis == ABS_X ? 65535 : 255;
            setup.absinfo.value = axis == ABS_X ? 32768 : 255;
            ioctl(fd_, UI_ABS_SETUP, &setup);
        }
        ioctl(fd_, UI_SET_EVBIT, EV_FF);
        ioctl(fd_, UI_SET_FFBIT, FF_CONSTANT);
        ioctl(fd_, UI_SET_FFBIT, FF_GAIN);
        uinput_setup setup{};
        std::snprintf(setup.name, sizeof setup.name, "%s", name);
        setup.id = {BUS_USB, static_cast<__u16>(vendor), static_cast<__u16>(product), 1};
        setup.ff_effects_max = 16;
        ioctl(fd_, UI_DEV_SETUP, &setup);
        if (ioctl(fd_, UI_DEV_CREATE) != 0) {
            close(fd_);
            fd_ = -1;
            return;
        }
        thread_ = std::thread([this] { listen(); });
    }
    ~FakeWheel() { unplug(); }
    FakeWheel(const FakeWheel&) = delete;
    FakeWheel& operator=(const FakeWheel&) = delete;

    /// Whether this computer lets us make one
    bool made() const { return fd_ >= 0; }
    void unplug() {
        if (fd_ < 0)
            return;
        ioctl(fd_, UI_DEV_DESTROY);
        done_ = true;
        thread_.join();
        close(fd_);
        fd_ = -1;
    }
    /// @param position 0 full left to 65535 full right
    void turn(int position) {
        input_event events[2]{};
        events[0].type = EV_ABS;
        events[0].code = ABS_X;
        events[0].value = position;
        events[1].type = EV_SYN;
        [[maybe_unused]] const ssize_t n = write(fd_, events, sizeof events);
    }
    std::vector<Event> events() const {
        const std::scoped_lock lock(mutex_);
        return events_;
    }

private:
    void note(Event event) {
        event.at = std::chrono::steady_clock::now();
        const std::scoped_lock lock(mutex_);
        events_.push_back(event);
    }
    void listen() {
        while (!done_) {
            pollfd waiting{fd_, POLLIN, 0};
            poll(&waiting, 1, 20);
            input_event event{};
            while (read(fd_, &event, sizeof event) == sizeof event) {
                if (event.type == EV_UINPUT && event.code == UI_FF_UPLOAD) {
                    uinput_ff_upload upload{};
                    upload.request_id = static_cast<__u32>(event.value);
                    ioctl(fd_, UI_BEGIN_FF_UPLOAD, &upload);
                    note({Event::Force,
                          {},
                          upload.effect.u.constant.level,
                          upload.effect.direction,
                          upload.effect.replay.length});
                    ioctl(fd_, UI_END_FF_UPLOAD, &upload);
                } else if (event.type == EV_UINPUT && event.code == UI_FF_ERASE) {
                    uinput_ff_erase erase{};
                    erase.request_id = static_cast<__u32>(event.value);
                    ioctl(fd_, UI_BEGIN_FF_ERASE, &erase);
                    note({Event::Erase, {}});
                    ioctl(fd_, UI_END_FF_ERASE, &erase);
                } else if (event.type == EV_FF && event.code != FF_GAIN) {
                    note({event.value > 0 ? Event::Play : Event::Stop, {}});
                }
            }
        }
    }

    int fd_;
    std::atomic<bool> done_ = false;
    mutable std::mutex mutex_;
    std::vector<Event> events_;
    std::thread thread_;
};
