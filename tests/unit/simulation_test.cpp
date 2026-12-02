#include "aegisguard/simulation.hpp"

#include <gtest/gtest.h>

#include <span>

#include <optional>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace aegisguard {
namespace {

TEST(SimulationTest, RejectsInvalidConfiguration) {
    SimulationConfig config;
    config.max_speed = 0.0;
    EXPECT_THROW(Simulation simulation(config), std::invalid_argument);
}

TEST(SimulationTest, RejectsEachInvalidConfigurationLimit) {
    const auto expect_invalid = [](auto update) {
        SimulationConfig config;
        update(config);
        EXPECT_THROW(Simulation simulation(config), std::invalid_argument);
    };

    expect_invalid([](SimulationConfig& config) {
        config.world_width = 0.0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.world_height = std::numeric_limits<double>::infinity();
    });
    expect_invalid([](SimulationConfig& config) {
        config.fixed_delta_seconds = 0.0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.max_speed = std::numeric_limits<double>::max();
        config.fixed_delta_seconds = 2.0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.weapon_range = 0.0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.target_radius = 0.0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.weapon_damage = 0;
    });
    expect_invalid([](SimulationConfig& config) {
        config.weapon_damage = kInitialPlayerHealth + 1;
    });
    expect_invalid([](SimulationConfig& config) {
        config.maximum_rewind_ticks = 121;
    });
    expect_invalid([](SimulationConfig& config) {
        config.respawn_delay_ticks = 0;
    });
}

TEST(SimulationTest, AddsPlayersInsideWorldBounds) {
    Simulation simulation;
    EXPECT_EQ(simulation.add_player(1, {0.0, 100.0}), SimulationError::none);
    EXPECT_EQ(simulation.add_player(0, {1.0, 1.0}), SimulationError::invalid_player_id);
    EXPECT_EQ(simulation.add_player(1, {1.0, 1.0}), SimulationError::duplicate_player);
    EXPECT_EQ(simulation.add_player(2, {-1.0, 1.0}), SimulationError::invalid_position);
    EXPECT_EQ(simulation.add_player(3, {std::numeric_limits<double>::infinity(), 1.0}),
              SimulationError::invalid_position);
}

TEST(SimulationTest, MovesAtTheConfiguredFixedSpeed) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 20.0}), SimulationError::none);
    const std::array inputs{PlayerInput{1, {1.0, 0.0}}};

    EXPECT_EQ(simulation.step(inputs), SimulationError::none);

    const auto player = simulation.player(1);
    ASSERT_TRUE(player.has_value());
    EXPECT_DOUBLE_EQ(player->position.x, 10.0 + 5.0 / 60.0);
    EXPECT_DOUBLE_EQ(player->position.y, 20.0);
    EXPECT_DOUBLE_EQ(player->velocity.x, 5.0);
    EXPECT_EQ(simulation.tick(), 1U);
}

TEST(SimulationTest, CapsDiagonalMovementToMaximumSpeed) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    const std::array inputs{PlayerInput{1, {1.0, 1.0}}};

    ASSERT_EQ(simulation.step(inputs), SimulationError::none);

    const auto player = simulation.player(1);
    ASSERT_TRUE(player.has_value());
    EXPECT_NEAR(std::hypot(player->velocity.x, player->velocity.y), 5.0, 1e-12);
}

TEST(SimulationTest, ClampsMovementToWorldBounds) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {99.99, 50.0}), SimulationError::none);
    const std::array inputs{PlayerInput{1, {1.0, 0.0}}};

    ASSERT_EQ(simulation.step(inputs), SimulationError::none);

    const auto player = simulation.player(1);
    ASSERT_TRUE(player.has_value());
    EXPECT_DOUBLE_EQ(player->position.x, 100.0);
}

TEST(SimulationTest, StopsPlayersWithoutInput) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    const std::array inputs{PlayerInput{1, {1.0, 0.0}}};
    ASSERT_EQ(simulation.step(inputs), SimulationError::none);

    ASSERT_EQ(simulation.step({}), SimulationError::none);

    const auto player = simulation.player(1);
    ASSERT_TRUE(player.has_value());
    EXPECT_DOUBLE_EQ(player->velocity.x, 0.0);
    EXPECT_DOUBLE_EQ(player->position.x, 10.0 + 5.0 / 60.0);
}

TEST(SimulationTest, RejectsUnknownDuplicateAndInvalidInputsWithoutAdvancing) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    const std::array unknown{PlayerInput{2, {1.0, 0.0}}};
    const std::array duplicate{
        PlayerInput{1, {1.0, 0.0}},
        PlayerInput{1, {0.0, 1.0}},
    };
    const std::array invalid{PlayerInput{1, {2.0, 0.0}}};

    EXPECT_EQ(simulation.step(unknown), SimulationError::unknown_player);
    EXPECT_EQ(simulation.step(duplicate), SimulationError::duplicate_input);
    EXPECT_EQ(simulation.step(invalid), SimulationError::invalid_input);
    EXPECT_EQ(simulation.tick(), 0U);

    const auto player = simulation.player(1);
    ASSERT_TRUE(player.has_value());
    EXPECT_DOUBLE_EQ(player->position.x, 10.0);
    EXPECT_DOUBLE_EQ(player->velocity.x, 0.0);
}

TEST(SimulationTest, RejectsNonFiniteMovement) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    const std::array inputs{
        PlayerInput{1, {std::numeric_limits<double>::quiet_NaN(), 0.0}},
    };

    EXPECT_EQ(simulation.step(inputs), SimulationError::invalid_input);
    EXPECT_EQ(simulation.tick(), 0U);
}

TEST(SimulationTest, ReturnsNoStateForUnknownPlayers) {
    const Simulation simulation;
    EXPECT_FALSE(simulation.player(42).has_value());
}

TEST(SimulationTest, FireDamagesTheNearestServerOwnedTarget) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(3, {18.0, 10.0}), SimulationError::none);

    const FireResult result = simulation.fire(FireIntent{1, 0.0, 0});

    ASSERT_EQ(result.error, SimulationError::none);
    ASSERT_EQ(result.hit_player_id, 2U);
    EXPECT_EQ(simulation.player(1)->health, 100U);
    EXPECT_EQ(simulation.player(2)->health, 75U);
    EXPECT_EQ(simulation.player(3)->health, 100U);
}

TEST(SimulationTest, FireIncludesTargetsAtMaximumWeaponRange) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {30.0, 10.0}), SimulationError::none);

    const FireResult result = simulation.fire(FireIntent{1, 0.0, 0});

    ASSERT_EQ(result.error, SimulationError::none);
    EXPECT_EQ(result.hit_player_id, 2U);
    EXPECT_EQ(simulation.player(2)->health, 75U);
}

TEST(SimulationTest, ReportsActualDamageWhenConfiguredDamageExceedsRemainingHealth) {
    SimulationConfig config;
    config.weapon_damage = 60;
    Simulation simulation(config);
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    EXPECT_EQ(simulation.fire({1, 0.0, 0}).applied_damage, 60U);
    EXPECT_EQ(simulation.fire({1, 0.0, 0}).applied_damage, 40U);
    EXPECT_EQ(simulation.player(2)->health, 0U);
}

TEST(SimulationTest, AimGeometryUsesTheNearestLivingServerTarget) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(3, {18.0, 10.0}), SimulationError::none);
    const std::array inputs{PlayerInput{2, {1.0, 0.0}}};
    ASSERT_EQ(simulation.step(inputs), SimulationError::none);
    const auto geometry = simulation.aim_geometry(1, 0.0);
    EXPECT_EQ(geometry.target_id, 2U);
    EXPECT_DOUBLE_EQ(geometry.signed_error, 0.0);
    EXPECT_TRUE(geometry.target_moving);
    EXPECT_EQ(simulation.aim_geometry(1, std::numbers::pi).target_id, 0U);
}

TEST(SimulationTest, AimGeometryJudgesAimAtTheTickTheClientSaw) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    const auto seen = simulation.tick();
    const std::array inputs{PlayerInput{2, {0.0, 1.0}}};
    for (int i = 0; i < 9; ++i) {
        ASSERT_EQ(simulation.step(inputs), SimulationError::none);
    }
    // Aim straight at where target 2 stood at the tick the client reports. It has
    // since moved 0.75 units sideways, beyond the 0.5 unit target radius.
    const auto at_seen = simulation.aim_geometry(1, 0.0, seen);
    EXPECT_EQ(at_seen.target_id, 2U);
    EXPECT_NEAR(at_seen.signed_error, 0.0, 1e-12);
    EXPECT_EQ(simulation.aim_geometry(1, 0.0).target_id, 0U);
    EXPECT_EQ(simulation.aim_geometry(1, 0.0, simulation.tick() + 100).target_id, 0U);
}

TEST(SimulationTest, RewindUsesServerRecordedTargetPosition) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    const std::array inputs{PlayerInput{2, {0.0, 1.0}}};
    for (int tick = 0; tick < 12; ++tick) {
        ASSERT_EQ(simulation.step(inputs), SimulationError::none);
    }
    ASSERT_GT(simulation.player(2)->position.y, 10.5);

    const FireResult result = simulation.fire(FireIntent{1, 0.0, 0});

    ASSERT_EQ(result.error, SimulationError::none);
    EXPECT_EQ(result.hit_player_id, 2U);
    EXPECT_EQ(simulation.player(2)->health, 75U);
}

TEST(SimulationTest, RejectsFutureAndStaleFireTicksWithoutChangingState) {
    SimulationConfig config;
    config.maximum_rewind_ticks = 2;
    Simulation simulation(config);
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);

    EXPECT_EQ(
        simulation.fire(FireIntent{1, 0.0, 1}).error,
        SimulationError::future_fire_tick);
    for (int tick = 0; tick < 3; ++tick) {
        ASSERT_EQ(simulation.step({}), SimulationError::none);
    }
    EXPECT_EQ(
        simulation.fire(FireIntent{1, 0.0, 0}).error,
        SimulationError::stale_fire_tick);
    EXPECT_EQ(simulation.player(2)->health, 100U);
}

TEST(SimulationTest, RespawnsEliminatedPlayerAtItsServerOwnedSpawnPoint) {
    SimulationConfig config;
    config.weapon_damage = 100;
    config.respawn_delay_ticks = 2;
    Simulation simulation(config);
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);

    const FireResult result = simulation.fire(FireIntent{1, 0.0, 0});

    ASSERT_EQ(result.hit_player_id, 2U);
    ASSERT_EQ(simulation.player(2)->health, 0U);
    ASSERT_EQ(simulation.step({}), SimulationError::none);
    EXPECT_EQ(simulation.player(2)->health, 0U);
    ASSERT_EQ(simulation.step({}), SimulationError::none);
    EXPECT_EQ(simulation.player(2)->health, 100U);
    EXPECT_DOUBLE_EQ(simulation.player(2)->position.x, 15.0);
    EXPECT_DOUBLE_EQ(simulation.player(2)->position.y, 10.0);
}

TEST(SimulationTest, ReportsRespawnOutsideDeathmatchSoTheListenerRebasesMovement) {
    SimulationConfig config;
    config.weapon_damage = 100;
    config.respawn_delay_ticks = 1;
    Simulation simulation(config);
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {15.0, 10.0}), SimulationError::none);
    ASSERT_TRUE(simulation.fire(FireIntent{1, 0.0, 0}).killed);

    ASSERT_EQ(simulation.step({}), SimulationError::none);

    EXPECT_EQ(simulation.match_respawned(), (std::vector<std::uint64_t>{2}));
    EXPECT_FALSE(simulation.spawn_protected(2));
    ASSERT_EQ(simulation.step({}), SimulationError::none);
    EXPECT_TRUE(simulation.match_respawned().empty());
}

TEST(SimulationEdgeTest, RejectsSpawnsOutsideTheWorldAndInvalidInput) {
    Simulation simulation;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const Vec2 position : {Vec2{nan, 1.0}, Vec2{1.0, nan}, Vec2{-0.1, 1.0}, Vec2{100.1, 1.0},
                                Vec2{1.0, -0.1}, Vec2{1.0, 100.1}}) {
        EXPECT_EQ(simulation.add_player(1, position), SimulationError::invalid_position);
    }
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    for (const Vec2 movement : {Vec2{nan, 0.0}, Vec2{0.0, nan}, Vec2{1.5, 0.0}, Vec2{0.0, -1.5}}) {
        const PlayerInput input{1, movement};
        EXPECT_EQ(simulation.step(std::span(&input, 1)), SimulationError::invalid_input);
    }
}

TEST(SimulationEdgeTest, RejectsEveryInvalidFireIntent) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    EXPECT_EQ(simulation.fire({9, 0.0, 0}).error, SimulationError::unknown_player);
    EXPECT_EQ(simulation.fire({1, std::numeric_limits<double>::quiet_NaN(), 0}).error,
              SimulationError::invalid_fire_intent);
    EXPECT_EQ(simulation.fire({1, -0.1, 0}).error, SimulationError::invalid_fire_intent);
    EXPECT_EQ(simulation.fire({1, 2.0 * std::numbers::pi, 0}).error, SimulationError::invalid_fire_intent);
    EXPECT_EQ(simulation.fire({1, 0.0, 5}).error, SimulationError::future_fire_tick);
    for (int i = 0; i < 20; ++i) {
        ASSERT_EQ(simulation.step({}), SimulationError::none);
    }
    EXPECT_EQ(simulation.fire({1, 0.0, 0}).error, SimulationError::stale_fire_tick);
}

TEST(SimulationEdgeTest, HitsOnlyTheNearestTargetInsideTheRayAndRange) {
    SimulationConfig config;
    config.weapon_damage = 10;
    Simulation simulation(config);
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {18.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(3, {14.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(4, {5.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(5, {10.0, 40.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(6, {14.0, 11.0}), SimulationError::none);

    EXPECT_EQ(simulation.fire({1, 0.0, 0}).hit_player_id, std::optional<std::uint64_t>{3});
    EXPECT_FALSE(simulation.fire({1, std::numbers::pi / 2.0, 0}).hit_player_id);
    EXPECT_FALSE(simulation.fire({1, std::numbers::pi * 0.75, 0}).hit_player_id);
}

TEST(SimulationEdgeTest, AimGeometryIgnoresDeadUnknownAndOutOfRangeTargets) {
    Simulation simulation;
    ASSERT_EQ(simulation.add_player(1, {10.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(2, {14.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(3, {16.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(4, {6.0, 10.0}), SimulationError::none);
    ASSERT_EQ(simulation.add_player(5, {10.0, 35.0}), SimulationError::none);

    EXPECT_EQ(simulation.aim_geometry(9, 0.0).target_id, 0U);
    EXPECT_EQ(simulation.aim_geometry(1, std::numeric_limits<double>::quiet_NaN()).target_id, 0U);
    EXPECT_EQ(simulation.aim_geometry(1, 0.0).target_id, 2U);
    EXPECT_EQ(simulation.aim_geometry(1, std::numbers::pi / 2.0).target_id, 0U);
    EXPECT_EQ(simulation.aim_geometry(1, 0.3).target_id, 0U);
    simulation.set_match_connected(1, false);
    EXPECT_EQ(simulation.aim_geometry(1, 0.0).target_id, 2U);
}

SimulationConfig deathmatch_config() {
    SimulationConfig config;
    config.deathmatch = true;
    config.fixed_delta_seconds = 1.0;
    config.weapon_damage = kInitialPlayerHealth;
    return config;
}

class DeathmatchTest : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_EQ(simulation.add_player(5, {15, 10}), SimulationError::none);
        ASSERT_EQ(simulation.add_player(2, {10, 10}), SimulationError::none);
        ASSERT_EQ(simulation.add_player(9, {20, 10}), SimulationError::none);
    }

    void join_two() {
        simulation.set_match_connected(2, true);
        simulation.set_match_connected(5, true);
        advance(1);
    }

    void advance(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            ASSERT_EQ(simulation.step({}), SimulationError::none);
        }
    }

    Simulation simulation{deathmatch_config()};
};

TEST_F(DeathmatchTest, StartsOnlyWhenTwoPlayersHaveJoined) {
    simulation.set_match_connected(2, true);
    advance(1);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::waiting);
    EXPECT_EQ(simulation.fire({2, 0, simulation.tick()}).error,
              SimulationError::match_inactive);

    simulation.set_match_connected(9, true);
    advance(1);
    ASSERT_EQ(simulation.match_phase(), MatchPhase::playing);
    EXPECT_EQ(simulation.fire({2, 0, simulation.tick()}).hit_player_id, 9U);
    EXPECT_EQ(simulation.player(5)->health, kInitialPlayerHealth);
}

TEST_F(DeathmatchTest, LateJoinCannotBeHitByAFrameFromBeforeJoining) {
    join_two();
    const auto previous_tick = simulation.tick();
    simulation.set_match_connected(9, true);
    advance(1);
    EXPECT_FALSE(simulation.fire({5, 0, previous_tick}).hit_player_id);
    EXPECT_EQ(simulation.player(9)->health, kInitialPlayerHealth);
    EXPECT_TRUE(simulation.fire({5, 0, simulation.tick()}).killed);
}

TEST_F(DeathmatchTest, ScoresEliminationsAndRankTiesByPlayerId) {
    join_two();
    EXPECT_EQ(simulation.match_ranking(),
              (std::vector<MatchScore>{{2, 0}, {5, 0}}));

    const auto fire = simulation.fire({5, std::numbers::pi, simulation.tick()});
    ASSERT_TRUE(fire.killed);
    EXPECT_EQ(fire.hit_player_id, 2U);
    EXPECT_EQ(simulation.match_ranking(),
              (std::vector<MatchScore>{{5, 1}, {2, 0}}));
}

TEST_F(DeathmatchTest, DeadPlayerCannotScoreOrDamageAnyone) {
    join_two();
    ASSERT_TRUE(simulation.fire({2, 0, simulation.tick()}).killed);
    EXPECT_EQ(simulation.fire({5, std::numbers::pi, simulation.tick()}).error,
              SimulationError::player_dead);
    EXPECT_EQ(simulation.player(2)->health, kInitialPlayerHealth);
    EXPECT_EQ(simulation.match_ranking(),
              (std::vector<MatchScore>{{2, 1}, {5, 0}}));
}

TEST_F(DeathmatchTest, RespawnProtectionBlocksDamageForExactlyTwoSeconds) {
    join_two();
    ASSERT_TRUE(simulation.fire({2, 0, simulation.tick()}).killed);
    advance(2);
    EXPECT_EQ(simulation.player(5)->health, 0U);
    advance(1);
    EXPECT_EQ(simulation.match_respawned(), (std::vector<std::uint64_t>{5}));
    ASSERT_EQ(simulation.player(5)->health, kInitialPlayerHealth);
    EXPECT_TRUE(simulation.spawn_protected(5));
    EXPECT_EQ(simulation.fire({2, 0, simulation.tick()}).applied_damage, 0U);
    advance(1);
    EXPECT_TRUE(simulation.spawn_protected(5));
    EXPECT_EQ(simulation.fire({2, 0, simulation.tick()}).applied_damage, 0U);
    advance(1);
    EXPECT_FALSE(simulation.spawn_protected(5));
    EXPECT_TRUE(simulation.fire({2, 0, simulation.tick()}).killed);
}

TEST_F(DeathmatchTest, EndsAtTenKillsAndRestartsAfterTenSeconds) {
    join_two();
    for (int count = 1; count <= 10; ++count) {
        ASSERT_TRUE(simulation.fire({2, 0, simulation.tick()}).killed);
        if (count != 10) {
            ASSERT_EQ(simulation.match_phase(), MatchPhase::playing);
            advance(5);
        }
    }
    ASSERT_EQ(simulation.match_phase(), MatchPhase::intermission);
    EXPECT_EQ(simulation.match_ranking().front(), (MatchScore{2, 10}));
    advance(9);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::intermission);
    advance(1);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::playing);
    EXPECT_EQ(simulation.match_ranking(),
              (std::vector<MatchScore>{{2, 0}, {5, 0}}));
    EXPECT_EQ(simulation.player(5)->health, kInitialPlayerHealth);
    EXPECT_EQ(simulation.fire({2, 0, simulation.tick() - 1}).error,
              SimulationError::stale_fire_tick);
}

TEST_F(DeathmatchTest, EndsAtThreeHundredSecondsAndWaitsForTwoOnRestart) {
    join_two();
    advance(299);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::playing);
    advance(1);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::intermission);
    simulation.set_match_connected(5, false);
    advance(10);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::waiting);
    simulation.set_match_connected(9, true);
    advance(1);
    EXPECT_EQ(simulation.match_phase(), MatchPhase::playing);
    EXPECT_EQ(simulation.match_ranking(),
              (std::vector<MatchScore>{{2, 0}, {9, 0}}));
}

TEST(DeathmatchConfigurationTest, RejectsMoreThanEightPlayers) {
    Simulation simulation{deathmatch_config()};
    for (std::uint64_t id = 1; id <= 8; ++id) {
        ASSERT_EQ(simulation.add_player(id, {10, 10}), SimulationError::none);
    }
    EXPECT_EQ(simulation.add_player(9, {10, 10}), SimulationError::match_full);
}

}  // namespace
}  // namespace aegisguard
