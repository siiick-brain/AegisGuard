#include "combat.h"

namespace aegisguard {
namespace {

constexpr Tick kFireCooldownTicks = 6;

}  // namespace

CombatResult Combat::fire(const FireIntent& intent, bool restricted) {
    const Tick tick = simulation_.tick();
    if (intent.tick_reference > tick ||
        tick - intent.tick_reference > kCombatRewindTicks) {
        const auto error = intent.tick_reference > tick
            ? SimulationError::future_fire_tick : SimulationError::stale_fire_tick;
        return {FireRejection::out_of_window, {error, std::nullopt}};
    }

    const auto shooter = simulation_.player(intent.player_id);
    if (!shooter) {
        return {FireRejection::simulation, {SimulationError::unknown_player, std::nullopt}};
    }
    if (shooter->health == 0) {
        return {FireRejection::simulation, {SimulationError::player_dead, std::nullopt}};
    }
    const auto [last, inserted] = last_fired_.try_emplace(intent.player_id, tick);
    const Tick cooldown = restricted ? 2 * kFireCooldownTicks : kFireCooldownTicks;
    if (!inserted && tick - last->second < cooldown) {
        return {FireRejection::rate_limited, {}};
    }

    const auto result = simulation_.fire(intent);
    if (result.error == SimulationError::none) {
        last->second = tick;
        return {FireRejection::none, result};
    }
    if (inserted) {
        last_fired_.erase(last);
    }
    if (result.error == SimulationError::stale_fire_tick) {
        return {FireRejection::out_of_window, result};
    }
    return {FireRejection::simulation, result};
}

}  // namespace aegisguard
