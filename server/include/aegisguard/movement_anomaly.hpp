#pragma once

#include "aegisguard/protocol.hpp"
#include "aegisguard/rule_detector.hpp"
#include "aegisguard/simulation.hpp"

#include <array>
#include <chrono>
#include <deque>
#include <optional>

namespace aegisguard {

enum class MovementAnomaly {
    none,
    speed,
    teleport,
    aim_snap,
    invalid_sample,
    clock_regression,
};

struct MovementAnomalyConfig {
    double maximum_speed{5.0};
    double position_latency_grace_seconds{0.25};
    double position_jitter_tolerance{1.0};
    double teleport_distance_threshold{10.0};
    double maximum_aim_rate_radians_per_second{40.0};
    double aim_latency_grace_seconds{0.02};
};

class MovementAnomalyDetector {
public:
    using Clock = std::chrono::steady_clock;

    MovementAnomalyDetector(
        MovementAnomalyConfig config,
        Vec2 initial_position,
        Clock::time_point now,
        double initial_aim_radians = 0.0);

    void expect_spawn(Vec2 position) noexcept;
    void expire_spawn() noexcept;
    [[nodiscard]] MovementAnomaly observe(
        const MoveFrame& frame, Clock::time_point now) noexcept;

private:
    MovementAnomalyConfig config_;
    Vec2 previous_position_;
    double previous_aim_angle_{};
    Clock::time_point previous_time_;
    // When the claimed position last changed.
    Clock::time_point position_time_;
    std::optional<Vec2> expected_spawn_;
};

struct AimObservations {
    bool precision{};
    bool trigger_timing{};
};

class InputTelemetry {
public:
    using Clock = MovementAnomalyDetector::Clock;

    explicit InputTelemetry(MovementAnomalyConfig config);
    // Claims already in flight when the server respawns a player still name
    // the old position, so they do not count toward desync.
    void expect_spawn() noexcept { spawn_pending_ = true; desync_samples_ = 0; track_.clear(); }
    void expire_spawn() noexcept { spawn_pending_ = false; }
    [[nodiscard]] std::optional<RuleSignal> observe(
        const InputDecodeResult& input, Vec2 authoritative_position, Vec2 world_bounds,
        Clock::time_point now) noexcept;
    [[nodiscard]] AimObservations observe_aim(
        AimGeometry geometry, bool fired, Clock::time_point now) noexcept;

private:
    static constexpr std::size_t kAimWindow = 8;
    // About one second of authoritative positions at 60 inputs per second.
    static constexpr std::size_t kTrackLength = 64;
    MovementAnomalyConfig config_;
    std::array<double, kAimWindow> aim_errors_{};
    std::array<double, kAimWindow> reaction_seconds_{};
    std::size_t aim_count_{};
    std::size_t reaction_count_{};
    std::size_t reaction_next_{};
    std::uint64_t aim_target_{};
    Clock::time_point first_aligned_{};
    bool recorded_reaction_{};
    Clock::time_point last_receive_{};
    Clock::time_point last_client_receive_{};
    std::uint64_t last_client_time_ms_{};
    unsigned outside_samples_{};
    unsigned desync_samples_{};
    bool have_received_{};
    bool spawn_pending_{};
    std::deque<Vec2> track_;
};

void validate_movement_anomaly_config(const MovementAnomalyConfig& config);

}  // namespace aegisguard
