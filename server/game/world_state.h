#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace aegisguard {

using Tick = std::uint64_t;
inline constexpr std::size_t kMaximumWorldSnapshotPlayers = 16;

struct WorldPlayerState {
    std::uint64_t id{};
    std::int32_t x_milliunits{};
    std::int32_t y_milliunits{};
    std::uint16_t yaw_turn_fraction{};
    std::uint32_t health{};
    bool alive{};
    bool spawn_protected{};
};

struct WorldSnapshot {
    Tick server_tick{};
    std::span<const WorldPlayerState> players{};
};

}  // namespace aegisguard
