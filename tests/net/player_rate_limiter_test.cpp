#include "server/ratelimit/player_rate_limiter.h"

#include <gtest/gtest.h>

#include <chrono>
#include <stdexcept>

namespace aegisguard::net {
namespace {

using namespace std::chrono_literals;
using Decision = PlayerRateDecision;
using Clock = PlayerRateLimiter::Clock;
constexpr auto kStart = Clock::time_point{} + 15s;

TEST(PlayerRateLimiterTest, ThrottlesFiveTimesTheLimitAndIsolatesPlayers) {
    constexpr std::size_t limit = 25;
    PlayerRateLimiter limiter(limit, 1s, 16);
    std::size_t allowed = 0;
    for (std::size_t i = 0; i < 5 * limit; ++i) {
        const auto decision = limiter.consume(42, kStart);
        EXPECT_EQ(decision, i < limit ? Decision::allowed : Decision::rate_limited);
        allowed += decision == Decision::allowed;
    }
    EXPECT_EQ(allowed, limit);
    EXPECT_EQ(limiter.consume(43, kStart), Decision::allowed);
}

TEST(PlayerRateLimiterTest, RetainsPlayerAllowanceAcrossConnectionLifetimes) {
    PlayerRateLimiter limiter(1, 1s, 16);
    constexpr auto player_id = 42;
    EXPECT_EQ(limiter.consume(player_id, kStart), Decision::allowed);
    EXPECT_EQ(limiter.consume(player_id, kStart + 10ms), Decision::rate_limited);
}

TEST(PlayerRateLimiterTest, RefillsAtTheWindowBoundary) {
    PlayerRateLimiter limiter(1, 1s, 16);
    EXPECT_EQ(limiter.consume(42, kStart), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart + 999ms), Decision::rate_limited);
    EXPECT_EQ(limiter.consume(42, kStart + 1s), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart + 1s), Decision::rate_limited);
}

TEST(PlayerRateLimiterTest, ABackwardClockDoesNotAdvanceTheWindow) {
    PlayerRateLimiter limiter(1, 1s, 16);
    EXPECT_EQ(limiter.consume(42, kStart), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart + 700ms), Decision::rate_limited);
    EXPECT_EQ(limiter.consume(42, kStart - 15s), Decision::rate_limited);
    EXPECT_EQ(limiter.consume(42, kStart + 999ms), Decision::rate_limited);
    EXPECT_EQ(limiter.consume(42, kStart + 1s), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart - 100ms), Decision::rate_limited);
}

TEST(PlayerRateLimiterTest, StateCapacityRejectsNewPlayersUntilAWindowExpires) {
    PlayerRateLimiter limiter(1, 1s, 1);
    EXPECT_EQ(limiter.consume(42, kStart), Decision::allowed);
    EXPECT_EQ(limiter.consume(43, kStart + 10ms), Decision::rate_limited);
    EXPECT_EQ(limiter.consume(43, kStart + 1s), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart + 1s), Decision::rate_limited);
}

TEST(PlayerRateLimiterTest, RejectsInvalidBoundsAndUnboundPlayerId) {
    EXPECT_THROW(PlayerRateLimiter(0, 1s, 16), std::invalid_argument);
    EXPECT_THROW(PlayerRateLimiter(1, 0s, 16), std::invalid_argument);
    EXPECT_THROW(PlayerRateLimiter(1, 1s, 0), std::invalid_argument);
    PlayerRateLimiter limiter(1, 1s, 1);
    EXPECT_EQ(limiter.consume(0, kStart + 50s), Decision::invalid_player);
    EXPECT_EQ(limiter.consume(42, kStart), Decision::allowed);
    EXPECT_EQ(limiter.consume(42, kStart + 1s), Decision::allowed);
}

}  // namespace
}  // namespace aegisguard::net
