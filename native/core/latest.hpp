#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace lcd {

/// Hands the newest value from one thread to one other. Neither ever waits for the other, however slow that
/// is, and the reader never sees half of a value. What it doesn't read in time is lost: only the newest
/// counts.
template <class T> class Latest {
public:
    // ---- Only the writing thread

    /// To fill in, then `publish`. It holds some older value.
    T& next() { return values_[writing_]; }
    void publish() {
        const std::uint8_t was =
            waiting_.exchange(static_cast<std::uint8_t>(writing_ | kNew), std::memory_order_acq_rel);
        writing_ = was & kPlace;
    }

    // ---- Only the reading thread

    /// The newest. Stays as it is until the next call. Before the first `publish`: `T{}`
    const T& read() {
        if (waiting_.load(std::memory_order_relaxed) & kNew)
            reading_ = waiting_.exchange(reading_, std::memory_order_acq_rel) & kPlace;
        return values_[reading_];
    }

private:
    static constexpr std::uint8_t kPlace = 3;
    static constexpr std::uint8_t kNew = 4;

    // One is being written, one read, and one waits in between
    std::array<T, 3> values_{};
    std::uint8_t writing_ = 0;
    std::uint8_t reading_ = 1;
    std::atomic<std::uint8_t> waiting_ = 2;
};

} // namespace lcd
