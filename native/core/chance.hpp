#pragma once

#include <functional>
#include <random>

namespace lcd {

/// From 0 up to 1, another row of numbers each time the program runs, as the web's Math.random
inline std::function<double()> chance() {
    return [engine = std::minstd_rand(std::random_device{}())]() mutable {
        return std::uniform_real_distribution<double>()(engine);
    };
}

} // namespace lcd
