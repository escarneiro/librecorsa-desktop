#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

namespace lcd {

/// Hands values from one thread to one other, each once and in order. Neither ever waits for the other: with
/// `Size` of them waiting, the next is not taken.
template <class T, std::size_t Size> class Queue {
public:
    /// Only the writing thread. False when it is full.
    bool push(const T& value) {
        const std::size_t at = written_.load(std::memory_order_relaxed);
        if (at - read_.load(std::memory_order_acquire) == Size)
            return false;
        values_[at % Size] = value;
        written_.store(at + 1, std::memory_order_release);
        return true;
    }
    /// Only the reading thread
    std::optional<T> pop() {
        const std::size_t at = read_.load(std::memory_order_relaxed);
        if (at == written_.load(std::memory_order_acquire))
            return std::nullopt;
        const T value = values_[at % Size];
        read_.store(at + 1, std::memory_order_release);
        return value;
    }
    /// From either: whether all have been read
    bool empty() const {
        return read_.load(std::memory_order_acquire) == written_.load(std::memory_order_acquire);
    }

private:
    std::array<T, Size> values_{};
    std::atomic<std::size_t> written_ = 0;
    std::atomic<std::size_t> read_ = 0;
};

} // namespace lcd
