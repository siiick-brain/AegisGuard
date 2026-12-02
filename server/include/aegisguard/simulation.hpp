#pragma once

#include <deque>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <vector>

namespace aegisguard {

struct Vec2 {
    double x{};
    double y{};
};

struct SimulationConfig {
    double world_width{100.0};
    double world_height{100.0};
    double max_speed{5.0};
    double fixed_delta_seconds{1.0 / 60.0};
    double weapon_range{20.0};
    double target_radius{0.5};
    std::uint32_t weapon_damage{25};
    std::uint64_t maximum_rewind_ticks{12};
    std::uint64_t respawn_delay_ticks{180};
    bool deathmatch{};
};

inline constexpr std::uint32_t kInitialPlayerHealth = 100;

struct PlayerState {
    std::uint64_t id{};
    Vec2 position{};
    Vec2 velocity{};
    std::uint32_t health{kInitialPlayerHealth};
};

struct PlayerInput {
    std::uint64_t player_id{};
    Vec2 movement{};
};

struct AimGeometry {
    std::uint64_t target_id{};
    double signed_error{};
    bool target_moving{};
};

struct FireIntent {
    std::uint64_t player_id{};
    double aim_angle_radians{};
    std::uint64_t tick_reference{};
};

enum class SimulationError {
    none,
    invalid_configuration,
    invalid_player_id,
    duplicate_player,
    invalid_position,
    unknown_player,
    duplicate_input,
    invalid_input,
    tick_overflow,
    invalid_fire_intent,
    future_fire_tick,
    stale_fire_tick,
    player_dead,
    spatial_failure,
    match_full,
    match_inactive,
};

enum class MatchPhase { waiting, playing, intermission };

struct MatchScore {
    std::uint64_t player_id{};
    std::uint16_t kills{};

    bool operator==(const MatchScore&) const = default;
};

struct FireResult {
    SimulationError error{SimulationError::none};
    std::optional<std::uint64_t> hit_player_id;
    std::uint32_t applied_damage{};
    bool killed{};
};

class Simulation {
public:
    explicit Simulation(SimulationConfig config = {});

    [[nodiscard]] SimulationError add_player(std::uint64_t id, Vec2 position);
    [[nodiscard]] SimulationError step(std::span<const PlayerInput> inputs);
    [[nodiscard]] FireResult fire(const FireIntent& intent);
    [[nodiscard]] std::optional<PlayerState> player(std::uint64_t id) const;
    [[nodiscard]] std::uint64_t tick() const noexcept;
    [[nodiscard]] double fixed_delta_seconds() const noexcept;
    [[nodiscard]] Vec2 world_bounds() const noexcept;
    // With a tick still in the rewind history, positions come from that tick, the
    // same ones fire validation uses. Otherwise current positions are used.
    [[nodiscard]] AimGeometry aim_geometry(std::uint64_t player_id, double yaw,
        std::optional<std::uint64_t> at_tick = std::nullopt) const noexcept;
    void set_match_connected(std::uint64_t id, bool connected);
    [[nodiscard]] bool deathmatch_enabled() const noexcept;
    [[nodiscard]] MatchPhase match_phase() const noexcept;
    [[nodiscard]] std::uint64_t match_phase_tick() const noexcept;
    [[nodiscard]] std::vector<MatchScore> match_ranking() const;
    [[nodiscard]] const std::vector<std::uint64_t>& match_respawned() const noexcept;
    [[nodiscard]] bool spawn_protected(std::uint64_t id) const noexcept;

private:
    struct Snapshot {
        std::uint64_t tick{};
        std::map<std::uint64_t, Vec2> living_players;
    };

    SimulationConfig config_;
    std::map<std::uint64_t, PlayerState> players_;
    std::map<std::uint64_t, Vec2> spawn_positions_;
    std::map<std::uint64_t, std::uint64_t> respawn_ticks_;
    std::deque<Snapshot> history_;
    std::uint64_t tick_{};
    MatchPhase match_phase_{MatchPhase::waiting};
    std::uint64_t match_phase_tick_{};
    std::uint64_t match_duration_ticks_{};
    std::uint64_t match_intermission_ticks_{};
    std::uint64_t match_protection_ticks_{};
    std::set<std::uint64_t> match_connected_;
    std::map<std::uint64_t, std::uint16_t> match_scores_;
    std::map<std::uint64_t, std::uint64_t> match_spawn_ticks_;
    std::vector<std::uint64_t> match_respawned_;

    void record_snapshot();
    void start_match_round();
    void finish_match_round() noexcept;
    void advance_match_round();
};

}  // namespace aegisguard
