#include "combat.h"

#include "aegisguard/protocol.hpp"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <numbers>

namespace aegisguard {
namespace {

SimulationConfig combat_config() {
    SimulationConfig config;
    config.maximum_rewind_ticks = 12;
    return config;
}

class CombatTest : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_EQ(world.add_player(1, {10, 10}), SimulationError::none);
        ASSERT_EQ(world.add_player(2, {15, 10}), SimulationError::none);
    }

    Simulation world{combat_config()};
    Combat combat{world};
};

TEST_F(CombatTest, ValidShotReducesHealth) {
    const auto result = combat.fire({1, 0, 0});
    EXPECT_EQ(result.rejection, FireRejection::none);
    EXPECT_EQ(result.result.hit_player_id, 2U);
    EXPECT_EQ(world.player(2)->health, 75U);
}

TEST_F(CombatTest, MissDoesNotChangeHealth) {
    const auto result = combat.fire({1, std::numbers::pi, 0});
    EXPECT_EQ(result.rejection, FireRejection::none);
    EXPECT_FALSE(result.result.hit_player_id);
    EXPECT_EQ(world.player(2)->health, 100U);
}

TEST_F(CombatTest, OutOfRangeTargetTakesNoDamage) {
    ASSERT_EQ(world.add_player(3, {35, 25}), SimulationError::none);
    ASSERT_EQ(world.add_player(4, {10, 25}), SimulationError::none);
    EXPECT_FALSE(combat.fire({4, 0, 0}).result.hit_player_id);
    EXPECT_EQ(world.player(3)->health, 100U);
}

TEST_F(CombatTest, ShotAtTwelveTicksUsesHistoricalPosition) {
    const std::array input{PlayerInput{2, {0, 1}}};
    for (int i = 0; i < 12; ++i) {
        ASSERT_EQ(world.step(input), SimulationError::none);
    }
    ASSERT_GT(world.player(2)->position.y, 10.5);
    EXPECT_EQ(combat.fire({1, 0, 0}).result.hit_player_id, 2U);
    EXPECT_EQ(world.player(2)->health, 75U);
}

TEST_F(CombatTest, ShotAtThirteenTicksIsOutOfWindow) {
    for (int i = 0; i < 13; ++i) {
        ASSERT_EQ(world.step({}), SimulationError::none);
    }
    EXPECT_EQ(combat.fire({1, 0, 0}).rejection, FireRejection::out_of_window);
    EXPECT_EQ(combat.fire({1, 0, 14}).rejection, FireRejection::out_of_window);
    EXPECT_EQ(world.player(2)->health, 100U);
}

TEST_F(CombatTest, ForgedHealthFieldCannotChangeStoredHealth) {
    std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize + 4> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kFireMessageType;
    bytes[5] = kFirePayloadSize + 4;
    bytes[13] = 1;
    bytes.back() = 1;
    const auto before = std::bit_cast<std::array<std::byte, 4>>(world.player(2)->health);
    EXPECT_NE(decode_fire_frame(bytes).error, ProtocolError::none);
    EXPECT_EQ((std::bit_cast<std::array<std::byte, 4>>(world.player(2)->health)), before);
}

TEST_F(CombatTest, ForgedHitResultIsRejectedAtTheWireBoundary) {
    std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize + 8> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kFireMessageType;
    bytes[5] = kFirePayloadSize + 8;
    bytes[13] = 1;
    bytes.back() = 2;
    EXPECT_NE(decode_fire_frame(bytes).error, ProtocolError::none);
    EXPECT_EQ(world.player(2)->health, 100U);
}

TEST_F(CombatTest, DeadPlayerCannotFire) {
    for (int i = 0; i < 4; ++i) {
        ASSERT_EQ(world.fire({1, 0, 0}).hit_player_id, 2U);
    }
    EXPECT_EQ(combat.fire({2, std::numbers::pi, 0}).result.error,
              SimulationError::player_dead);
    EXPECT_EQ(world.player(1)->health, 100U);
}

TEST_F(CombatTest, ReplayedFireSequenceIsRejected) {
    std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kFireMessageType;
    bytes[5] = kFirePayloadSize;
    bytes[13] = 1;
    const auto frame = decode_fire_frame(bytes);
    ASSERT_EQ(frame.error, ProtocolError::none);
    SequenceGuard sequence;
    ASSERT_EQ(sequence.accept(frame.frame.sequence), ProtocolError::none);
    ASSERT_EQ(combat.fire({1, 0, 0}).result.hit_player_id, 2U);
    EXPECT_EQ(sequence.accept(frame.frame.sequence), ProtocolError::replay_or_out_of_order);
    EXPECT_EQ(world.player(2)->health, 75U);
}

TEST_F(CombatTest, MissConsumesCooldownAndOtherPlayerCanFireIndependently) {
    ASSERT_EQ(combat.fire({1, std::numbers::pi, 0}).rejection, FireRejection::none);
    EXPECT_EQ(combat.fire({1, 0, 0}).rejection, FireRejection::rate_limited);
    EXPECT_EQ(combat.fire({2, std::numbers::pi, 0}).rejection, FireRejection::none);
    for (int i = 0; i < 5; ++i) {
        ASSERT_EQ(world.step({}), SimulationError::none);
    }
    EXPECT_EQ(combat.fire({1, 0, 5}).rejection, FireRejection::rate_limited);
    ASSERT_EQ(world.step({}), SimulationError::none);
    EXPECT_EQ(combat.fire({1, 0, 6}).result.hit_player_id, 2U);
}

TEST_F(CombatTest, RestrictedPlayerWaitsTwiceTheNormalFireCooldown) {
    ASSERT_EQ(combat.fire({1, std::numbers::pi, 0}, true).rejection, FireRejection::none);
    for (int i = 0; i < 6; ++i) {
        ASSERT_EQ(world.step({}), SimulationError::none);
    }
    EXPECT_EQ(combat.fire({1, 0, 6}, true).rejection, FireRejection::rate_limited);
    EXPECT_EQ(combat.fire({2, 0, 6}).rejection, FireRejection::none);
    for (int i = 0; i < 6; ++i) {
        ASSERT_EQ(world.step({}), SimulationError::none);
    }
    EXPECT_EQ(combat.fire({1, 0, 12}, true).result.hit_player_id, 2U);
}

}  // namespace
}  // namespace aegisguard
