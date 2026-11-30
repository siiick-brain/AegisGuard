#pragma once

#include "aegisguard/simulation.hpp"
#include "world_state.h"

#include <map>

namespace aegisguard {

inline constexpr Tick kCombatRewindTicks = 12;

enum class FireRejection {
    none,
    out_of_window,
    rate_limited,
    simulation,
};

struct CombatResult {
    FireRejection rejection{};
    FireResult result{};
};

class Combat {
public:
    explicit Combat(Simulation& simulation) : simulation_(simulation) {}

    [[nodiscard]] CombatResult fire(const FireIntent& intent, bool restricted = false);
    void begin_round() noexcept { last_fired_.clear(); }

private:
    Simulation& simulation_;
    std::map<std::uint64_t, Tick> last_fired_;
};

}  // namespace aegisguard
