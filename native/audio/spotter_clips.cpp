#include "audio/sound_file.hpp"
#include "audio/spotter.hpp"

#include "embedded/kSpotter_clare_blue_flag.hpp"
#include "embedded/kSpotter_clare_car_left.hpp"
#include "embedded/kSpotter_clare_car_right.hpp"
#include "embedded/kSpotter_clare_clear.hpp"
#include "embedded/kSpotter_clare_clear_left.hpp"
#include "embedded/kSpotter_clare_clear_right.hpp"
#include "embedded/kSpotter_clare_still_there.hpp"
#include "embedded/kSpotter_clare_three_wide.hpp"
#include "embedded/kSpotter_geoffrey_blue_flag.hpp"
#include "embedded/kSpotter_geoffrey_car_left.hpp"
#include "embedded/kSpotter_geoffrey_car_right.hpp"
#include "embedded/kSpotter_geoffrey_clear.hpp"
#include "embedded/kSpotter_geoffrey_clear_left.hpp"
#include "embedded/kSpotter_geoffrey_clear_right.hpp"
#include "embedded/kSpotter_geoffrey_still_there.hpp"
#include "embedded/kSpotter_geoffrey_three_wide.hpp"
#include "embedded/kSpotter_jim_blue_flag.hpp"
#include "embedded/kSpotter_jim_car_left.hpp"
#include "embedded/kSpotter_jim_car_right.hpp"
#include "embedded/kSpotter_jim_clear.hpp"
#include "embedded/kSpotter_jim_clear_left.hpp"
#include "embedded/kSpotter_jim_clear_right.hpp"
#include "embedded/kSpotter_jim_still_there.hpp"
#include "embedded/kSpotter_jim_three_wide.hpp"

namespace lcd {

const SpotterClips& spotterClips() {
    // As kSpotterVoices and SpotterCall have them
    static constexpr std::array<std::array<std::span<const unsigned char>, kSpotterCalls>,
                                kSpotterVoices.size()>
        kFiles{{{{kSpotter_jim_car_left, kSpotter_jim_car_right, kSpotter_jim_three_wide,
                  kSpotter_jim_clear_left, kSpotter_jim_clear_right, kSpotter_jim_clear,
                  kSpotter_jim_still_there, kSpotter_jim_blue_flag}},
                {{kSpotter_clare_car_left, kSpotter_clare_car_right, kSpotter_clare_three_wide,
                  kSpotter_clare_clear_left, kSpotter_clare_clear_right, kSpotter_clare_clear,
                  kSpotter_clare_still_there, kSpotter_clare_blue_flag}},
                {{kSpotter_geoffrey_car_left, kSpotter_geoffrey_car_right, kSpotter_geoffrey_three_wide,
                  kSpotter_geoffrey_clear_left, kSpotter_geoffrey_clear_right, kSpotter_geoffrey_clear,
                  kSpotter_geoffrey_still_there, kSpotter_geoffrey_blue_flag}}}};
    static const SpotterClips kClips = [] {
        SpotterClips out;
        for (std::size_t voice = 0; voice < out.size(); voice++)
            for (std::size_t call = 0; call < kSpotterCalls; call++)
                out[voice][call] =
                    std::make_shared<SoundBuffer>(decodeSound(std::as_bytes(kFiles[voice][call])));
        return out;
    }();
    return kClips;
}

} // namespace lcd
