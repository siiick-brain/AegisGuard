#include "aegisguard/movement_anomaly.hpp"

#include <gtest/gtest.h>

#include <array>

#include <algorithm>
#include <limits>
#include <optional>
#include <numbers>
#include <stdexcept>

namespace aegisguard {
namespace {

using Clock = MovementAnomalyDetector::Clock;

MoveFrame sample(double x, double y, double aim = 0.0) {
    MoveFrame frame;
    frame.reported_position_x = x;
    frame.reported_position_y = y;
    frame.aim_angle_radians = aim;
    return frame;
}

TEST(MovementAnomalyTest, SpeedCheatRejected) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(sample(9.0, 0.0), start + std::chrono::milliseconds(100)),
              MovementAnomaly::speed);
}

TEST(MovementAnomalyTest, AClaimThatCatchesUpAfterASnapshotStallIsNotASpeedCheat) {
    // The client claims the last position the server sent it. When snapshots stall
    // for 0.5 s the claim holds still, then catches up at full speed in one frame.
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);
    for (int ms = 20; ms <= 500; ms += 20) {
        ASSERT_EQ(detector.observe(sample(0.0, 0.0), start + std::chrono::milliseconds(ms)),
                  MovementAnomaly::none);
    }
    EXPECT_EQ(detector.observe(sample(2.6, 0.0), start + std::chrono::milliseconds(520)),
              MovementAnomaly::none);
    // Faster than the maximum speed over the whole stall is still a cheat.
    EXPECT_EQ(detector.observe(sample(7.0, 0.0), start + std::chrono::milliseconds(540)),
              MovementAnomaly::speed);
}

TEST(MovementAnomalyTest, TeleportCheatRejected) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(sample(10.1, 0.0), start),
              MovementAnomaly::teleport);
}

TEST(MovementAnomalyTest, ReconnectStartsFromTheAimTheServerLastHeld) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start, std::numbers::pi);

    EXPECT_EQ(detector.observe(sample(0.0, 0.0, std::numbers::pi), start + std::chrono::milliseconds(10)),
              MovementAnomaly::none);
    EXPECT_EQ(detector.observe(sample(0.0, 0.0, 0.0), start + std::chrono::milliseconds(20)),
              MovementAnomaly::aim_snap);
}

TEST(MovementAnomalyTest, DeathmatchSpawnRebasesOnlyTheServerAuthoredPositionOnce) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);
    detector.expect_spawn({20.0, 0.0});
    EXPECT_EQ(detector.observe(sample(40.0, 0.0), start), MovementAnomaly::teleport);
    EXPECT_EQ(detector.observe(sample(20.0, 0.0), start), MovementAnomaly::none);
    EXPECT_EQ(detector.observe(sample(0.0, 0.0), start), MovementAnomaly::teleport);

    detector.expect_spawn({0.0, 0.0});
    detector.expire_spawn();
    EXPECT_EQ(detector.observe(sample(0.0, 0.0), start), MovementAnomaly::teleport);
}

TEST(MovementAnomalyTest, DeathmatchSpawnPreservesAimValidation) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);
    detector.expect_spawn({20.0, 0.0});
    EXPECT_EQ(detector.observe(sample(20.0, 0.0, std::numbers::pi), start),
              MovementAnomaly::aim_snap);
}

TEST(MovementAnomalyTest, AimSnapCheatRejected) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(
                  sample(0.0, 0.0, std::numbers::pi),
                  start + std::chrono::milliseconds(10)),
              MovementAnomaly::aim_snap);
}

TEST(MovementAnomalyTest, AcceptsExactSpeedTeleportAndAimThresholds) {
    const auto start = Clock::time_point{};
    MovementAnomalyConfig config;
    config.maximum_speed = 5.0;
    config.position_latency_grace_seconds = 0.0;
    config.position_jitter_tolerance = 0.0;
    config.teleport_distance_threshold = 10.0;
    config.maximum_aim_rate_radians_per_second = 1.0;
    config.aim_latency_grace_seconds = 0.0;

    MovementAnomalyDetector speed_detector(config, Vec2{0.0, 0.0}, start);
    EXPECT_EQ(speed_detector.observe(
                  sample(5.0, 0.0), start + std::chrono::seconds(1)),
              MovementAnomaly::none);

    config.maximum_speed = 100.0;
    MovementAnomalyDetector teleport_detector(
        config, Vec2{0.0, 0.0}, start);
    EXPECT_EQ(teleport_detector.observe(
                  sample(10.0, 0.0), start + std::chrono::seconds(1)),
              MovementAnomaly::none);

    config.teleport_distance_threshold = 100.0;
    MovementAnomalyDetector aim_detector(config, Vec2{0.0, 0.0}, start);
    EXPECT_EQ(aim_detector.observe(
                  sample(0.0, 0.0, 1.0), start + std::chrono::seconds(1)),
              MovementAnomaly::none);
}

TEST(MovementAnomalyTest, FalsePositiveLatency) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(sample(5.0, 0.0),
                               start + std::chrono::seconds(1)),
              MovementAnomaly::none);
}

TEST(MovementAnomalyTest, FalsePositiveJitter) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{10.0, 10.0}, start);

    EXPECT_EQ(detector.observe(sample(10.35, 9.8, 0.01),
                               start + std::chrono::milliseconds(16)),
              MovementAnomaly::none);
    EXPECT_EQ(detector.observe(sample(9.9, 10.25, 0.02),
                               start + std::chrono::milliseconds(32)),
              MovementAnomaly::none);
}

TEST(MovementAnomalyTest, FalsePositiveFastLegitimateTurn) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(
                  sample(0.0, 0.0, std::numbers::pi),
                  start + std::chrono::milliseconds(100)),
              MovementAnomaly::none);
}

TEST(MovementAnomalyTest, AcceptsAimWithinConfiguredLatencyGrace) {
    const auto start = Clock::time_point{};
    MovementAnomalyConfig config;
    config.maximum_aim_rate_radians_per_second = 10.0;
    config.aim_latency_grace_seconds = 0.05;
    MovementAnomalyDetector detector(config, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(
                  sample(0.0, 0.0, 0.4),
                  start + std::chrono::milliseconds(10)),
              MovementAnomaly::none);
}

TEST(MovementAnomalyTest, RejectsNonFiniteReportedTelemetry) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);
    EXPECT_EQ(detector.observe(
                  sample(std::numeric_limits<double>::infinity(), 0.0), start),
              MovementAnomaly::invalid_sample);
    EXPECT_EQ(detector.observe(
                  sample(0.0, std::numeric_limits<double>::infinity()), start),
              MovementAnomaly::invalid_sample);
    EXPECT_EQ(detector.observe(
                  sample(0.0, 0.0, std::numeric_limits<double>::infinity()),
                  start),
              MovementAnomaly::invalid_sample);
}

TEST(MovementAnomalyTest, RejectsClockRegression) {
    const auto start = Clock::time_point{};
    MovementAnomalyDetector detector({}, Vec2{0.0, 0.0}, start);

    EXPECT_EQ(detector.observe(sample(0.0, 0.0), start - std::chrono::milliseconds(1)),
              MovementAnomaly::clock_regression);
}

TEST(MovementAnomalyTest, RejectsInvalidThresholdConfiguration) {
    const auto expect_invalid = [](auto update) {
        MovementAnomalyConfig config;
        update(config);
        EXPECT_THROW(
            MovementAnomalyDetector(
                config, Vec2{0.0, 0.0}, Clock::time_point{}),
            std::invalid_argument);
    };

    expect_invalid([](MovementAnomalyConfig& config) {
        config.maximum_speed = 0.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.maximum_speed = std::numeric_limits<double>::quiet_NaN();
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.position_latency_grace_seconds = -1.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.position_latency_grace_seconds =
            std::numeric_limits<double>::infinity();
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.position_jitter_tolerance = -1.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.position_jitter_tolerance =
            std::numeric_limits<double>::infinity();
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.teleport_distance_threshold =
            std::numeric_limits<double>::infinity();
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.teleport_distance_threshold = 0.5;
        config.position_jitter_tolerance = 1.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.maximum_aim_rate_radians_per_second = 0.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.maximum_aim_rate_radians_per_second =
            std::numeric_limits<double>::infinity();
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.aim_latency_grace_seconds = -1.0;
    });
    expect_invalid([](MovementAnomalyConfig& config) {
        config.aim_latency_grace_seconds =
            std::numeric_limits<double>::quiet_NaN();
    });
}

TEST(InputTelemetryTest, ReportsSustainedDesyncAndForgivesAnIsolatedCorrection) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    const Vec2 world{100.0, 100.0};
    const Vec2 authoritative{10.0, 10.0};
    InputDecodeResult frame;
    frame.movement = sample(16.0, 10.0);
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now));
    frame.movement = sample(10.2, 10.0);
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(150)));
    frame.movement = sample(16.0, 10.0);
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(170)));
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(190)));
    EXPECT_EQ(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(210)),
              RuleSignal::claimed_position_desync);
}

TEST(InputTelemetryTest, AcceptsLaggingClaimsOnTheServerTrack) {
    InputTelemetry detector({});
    const auto start = Clock::time_point{};
    InputDecodeResult frame;
    // The server moves 5 units per second. The client claims positions it saw
    // about 300 ms earlier, which lie on the track but far from the present.
    for (int i = 0; i < 60; ++i) {
        const Vec2 server{10.0 + i * 5.0 / 60.0, 10.0};
        frame.movement = sample(std::max(10.0, server.x - 1.5), 10.0);
        EXPECT_FALSE(detector.observe(frame, server, {100.0, 100.0},
            start + std::chrono::milliseconds(17 * i))) << i;
    }
}

TEST(InputTelemetryTest, ReportsSmallOffsetsTheServerNeverHeld) {
    InputTelemetry detector({});
    const auto start = Clock::time_point{};
    InputDecodeResult frame;
    std::optional<RuleSignal> signal;
    for (int i = 0; i < 6 && !signal; ++i) {
        const Vec2 server{10.0 + i * 5.0 / 60.0, 10.0};
        // A 0.83 unit sideways jump that a per-sample speed bound allows.
        frame.movement = sample(server.x, 10.0 + (i >= 1 ? 0.83 : 0.0));
        signal = detector.observe(frame, server, {100.0, 100.0}, start + std::chrono::milliseconds(17 * i));
    }
    EXPECT_EQ(signal, RuleSignal::claimed_position_desync);
}

TEST(InputTelemetryTest, RespawnForgivesClaimsSentBeforeTheClientSawIt) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    const Vec2 world{100.0, 100.0};
    const Vec2 spawn{80.0, 80.0};
    InputDecodeResult frame;
    frame.movement = sample(10.0, 10.0);
    detector.expect_spawn();
    for (int i = 0; i < 9; ++i) {
        EXPECT_FALSE(detector.observe(frame, spawn, world, now + std::chrono::milliseconds(17 * i)));
    }
    frame.movement = sample(80.0, 80.0);
    EXPECT_FALSE(detector.observe(frame, spawn, world, now + std::chrono::milliseconds(170)));
    frame.movement = sample(10.0, 10.0);
    EXPECT_FALSE(detector.observe(frame, spawn, world, now + std::chrono::milliseconds(187)));
    EXPECT_FALSE(detector.observe(frame, spawn, world, now + std::chrono::milliseconds(204)));
    EXPECT_EQ(detector.observe(frame, spawn, world, now + std::chrono::milliseconds(221)),
              RuleSignal::claimed_position_desync);
}

TEST(InputTelemetryTest, ExpiredRespawnGraceStillReportsDesync) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    InputDecodeResult frame;
    frame.movement = sample(10.0, 10.0);
    detector.expect_spawn();
    detector.expire_spawn();
    EXPECT_FALSE(detector.observe(frame, {80.0, 80.0}, {100.0, 100.0}, now));
    EXPECT_FALSE(detector.observe(frame, {80.0, 80.0}, {100.0, 100.0}, now + std::chrono::milliseconds(17)));
    EXPECT_EQ(detector.observe(frame, {80.0, 80.0}, {100.0, 100.0}, now + std::chrono::milliseconds(34)),
              RuleSignal::claimed_position_desync);
}

TEST(InputTelemetryTest, ReportsRepeatedOutOfBoundsClaimsButToleratesEdgeRounding) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    const Vec2 world{100.0, 100.0};
    const Vec2 authoritative{100.0, 10.0};
    InputDecodeResult frame;
    frame.movement = sample(100.1, 10.0);
    for (int i = 0; i < 4; ++i) {
        EXPECT_FALSE(detector.observe(frame, authoritative, world, now));
    }
    frame.movement = sample(102.0, 10.0);
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now));
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now));
    EXPECT_EQ(detector.observe(frame, authoritative, world, now), RuleSignal::outside_world_bounds);
}

TEST(InputTelemetryTest, ReportsTimestampRegressionAndImplausibleLeap) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    const Vec2 world{100.0, 100.0};
    const Vec2 authoritative{10.0, 10.0};
    InputDecodeResult frame;
    frame.movement = sample(10.0, 10.0);
    frame.client_time_ms = 100;
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now));
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(10)));
    frame.client_time_ms = 0;
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(20)));
    frame.client_time_ms = 99;
    EXPECT_EQ(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(30)),
              RuleSignal::client_timestamp_anomaly);
    frame.client_time_ms = 6000;
    EXPECT_EQ(detector.observe(frame, authoritative, world, now + std::chrono::milliseconds(40)),
              RuleSignal::client_timestamp_anomaly);
    EXPECT_FALSE(detector.observe(frame, authoritative, world, now + std::chrono::seconds(6)));
}

TEST(InputTelemetryTest, ReportsConsistentCenterAimAndAcceptsVaryingAim) {
    InputTelemetry centered({});
    InputTelemetry varying({});
    const auto start = Clock::time_point{};
    for (int index = 0; index < 8; ++index) {
        const auto when = start + std::chrono::milliseconds(100 * index);
        EXPECT_EQ(centered.observe_aim({7, 0.0001, true}, true, when).precision, index == 7);
        const double error = index % 2 == 0 ? 0.02 : -0.02;
        EXPECT_FALSE(varying.observe_aim({7, error, true}, true, when).precision);
    }
}

TEST(InputTelemetryTest, OneStrayShotDoesNotHideNearPerfectAim) {
    InputTelemetry aimbot({});
    InputTelemetry steady_human({});
    const auto start = Clock::time_point{};
    bool aimbot_reported = false;
    for (int index = 0; index < 8; ++index) {
        const auto when = start + std::chrono::milliseconds(150 * index);
        // The first shot of an engagement lands wide. The rest are near perfect.
        const double aimbot_error = index == 0 ? 0.0237 : (index % 2 == 0 ? 0.0002 : -0.0001);
        aimbot_reported = aimbot.observe_aim({7, aimbot_error, true}, true, when).precision || aimbot_reported;
        // Tight but human aim: every shot a few milliradians off centre.
        const double human_error = index % 2 == 0 ? 0.003 : -0.004;
        EXPECT_FALSE(steady_human.observe_aim({7, human_error, true}, true, when).precision);
    }
    EXPECT_TRUE(aimbot_reported);
}

TEST(InputTelemetryTest, BlankShotsDoNotEraseAimEvidence) {
    InputTelemetry interleaved({});
    InputTelemetry human({});
    const auto start = Clock::time_point{};
    bool reported = false;
    for (int index = 0; index < 8; ++index) {
        const auto when = start + std::chrono::milliseconds(200 * index);
        // A shot at nothing, such as a dead or out-of-range target, between hits.
        EXPECT_FALSE(interleaved.observe_aim({}, true, when).precision);
        reported = interleaved.observe_aim({7, 0.0001, true}, true,
            when + std::chrono::milliseconds(100)).precision || reported;
        EXPECT_FALSE(human.observe_aim({}, true, when).precision);
        EXPECT_FALSE(human.observe_aim({7, index % 2 == 0 ? 0.02 : -0.02, true}, true,
            when + std::chrono::milliseconds(100)).precision);
    }
    EXPECT_TRUE(reported);
}

TEST(InputTelemetryTest, ReportsRepeatedEarlyAcquisitionsAndAcceptsNormalReactions) {
    InputTelemetry fast({});
    InputTelemetry ordinary({});
    const auto start = Clock::time_point{};
    for (int index = 0; index < 8; ++index) {
        const auto when = start + std::chrono::milliseconds(300 * index);
        for (auto* observer : {&fast, &ordinary}) {
            EXPECT_FALSE(observer->observe_aim({}, false, when).trigger_timing);
            EXPECT_FALSE(observer->observe_aim({7, 0.01, true}, false, when).trigger_timing);
        }
        EXPECT_EQ(fast.observe_aim({7, 0.01, true}, true,
                  when + std::chrono::milliseconds(30)).trigger_timing, index == 7);
        EXPECT_FALSE(ordinary.observe_aim({7, 0.01, true}, true,
                     when + std::chrono::milliseconds(120)).trigger_timing);
    }
}

TEST(InputTelemetryTest, ReportsFastReactionsDespiteJitterAndOneSlowShot) {
    InputTelemetry triggerbot({});
    const auto start = Clock::time_point{};
    // Network jitter spreads the measured reactions. One reaction is human slow.
    const std::array<int, 8> reaction_ms{12, 85, 40, 260, 66, 18, 90, 51};
    bool reported = false;
    for (std::size_t index = 0; index < reaction_ms.size(); ++index) {
        const auto aligned = start + std::chrono::milliseconds(1000 * static_cast<int>(index));
        EXPECT_FALSE(triggerbot.observe_aim({}, false, aligned - std::chrono::milliseconds(20)).trigger_timing);
        EXPECT_FALSE(triggerbot.observe_aim({7, 0.01, true}, false, aligned).trigger_timing);
        reported = triggerbot.observe_aim({7, 0.01, true}, true,
            aligned + std::chrono::milliseconds(reaction_ms[index])).trigger_timing || reported;
    }
    EXPECT_TRUE(reported);
}

// Reacts to a fresh alignment after the given delay and returns the trigger result.
bool react(InputTelemetry& telemetry, int sample, int reaction_ms) {
    const auto aligned = Clock::time_point{} + std::chrono::milliseconds(1000 * sample);
    EXPECT_FALSE(telemetry.observe_aim({}, false, aligned - std::chrono::milliseconds(20)).trigger_timing);
    EXPECT_FALSE(telemetry.observe_aim({7, 0.01, true}, false, aligned).trigger_timing);
    return telemetry.observe_aim({7, 0.01, true}, true,
        aligned + std::chrono::milliseconds(reaction_ms)).trigger_timing;
}

TEST(InputTelemetryTest, JudgesTheLatestEightReactionsSoSlowStartsAreNotDiscarded) {
    InputTelemetry triggerbot({});
    // Two slow reactions then fast ones. Fixed batches of 8 would see only 6 fast.
    const std::array<int, 9> reaction_ms{300, 300, 40, 40, 40, 40, 40, 40, 40};
    for (std::size_t index = 0; index < reaction_ms.size(); ++index) {
        EXPECT_EQ(react(triggerbot, static_cast<int>(index), reaction_ms[index]), index == 8);
    }
}

TEST(InputTelemetryTest, AFlagClearsTheReactionHistory) {
    InputTelemetry triggerbot({});
    for (int index = 0; index < 16; ++index) {
        // Without the reset every later fast reaction would flag again.
        EXPECT_EQ(react(triggerbot, index, 40), index == 7 || index == 15);
    }
}

TEST(InputTelemetryTest, HumanReactionsNeverFlagHoweverLongThePlayerPlays) {
    InputTelemetry player({});
    // One lucky fast reaction in every four stays far below 7 of 8.
    for (int index = 0; index < 64; ++index) {
        EXPECT_FALSE(react(player, index, index % 4 == 0 ? 90 : 200 + index));
    }
}

TEST(InputTelemetryTest, ATargetThatPausesDoesNotRestartTheReactionClock) {
    InputTelemetry player({});
    for (int index = 0; index < 16; ++index) {
        const auto aligned = Clock::time_point{} + std::chrono::milliseconds(1000 * index);
        // The player is on target 300 ms before firing. The target stands still in between
        // and moves again just before the shot, which used to measure a 30 ms reaction.
        EXPECT_FALSE(player.observe_aim({7, 0.01, true}, false, aligned).trigger_timing);
        EXPECT_FALSE(player.observe_aim({7, 0.01, false}, false,
                     aligned + std::chrono::milliseconds(150)).trigger_timing);
        EXPECT_FALSE(player.observe_aim({7, 0.01, true}, false,
                     aligned + std::chrono::milliseconds(270)).trigger_timing);
        EXPECT_FALSE(player.observe_aim({7, 0.01, true}, true,
                     aligned + std::chrono::milliseconds(300)).trigger_timing);
        EXPECT_FALSE(player.observe_aim({}, false, aligned + std::chrono::milliseconds(500)).trigger_timing);
    }
}

TEST(InputTelemetryTest, RepeatedShotsAtAStationaryTargetDoNotRaiseAimSignals) {
    InputTelemetry detector({});
    const auto now = Clock::time_point{};
    for (int index = 0; index < 20; ++index) {
        const auto result = detector.observe_aim({7, 0.0, false}, true, now);
        EXPECT_FALSE(result.precision);
        EXPECT_FALSE(result.trigger_timing);
    }
}

}  // namespace
}  // namespace aegisguard
