#include "server/net/replication.h"

#include "aegisguard/protocol.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <stdexcept>

namespace aegisguard::net {
namespace {

TEST(Replication, EncodesAuthoritativePlayersAndRecipientAcknowledgement) {
    const std::array players{
        WorldPlayerState{7, -250, 1500, 0x1234, 42, true, true},
        WorldPlayerState{8, 500, -125, 0x8000, 0, false, false},
    };
    const auto frame = encode_snapshot({64, players}, 3, 19);
    const std::array<std::uint8_t, 77> expected{
        0x41, 0x47, 4, 4, 0, 63, 0, 0, 0, 0, 0, 0, 0, 3,
        0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 19, 2,
        0, 0, 0, 0, 0, 0, 0, 7, 0xff, 0xff, 0xff, 0x06,
        0, 0, 0x05, 0xdc, 0x12, 0x34, 0, 0, 0, 42, 3,
        0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0x01, 0xf4,
        0xff, 0xff, 0xff, 0x83, 0x80, 0, 0, 0, 0, 0, 0,
    };
    EXPECT_EQ(frame, Frame(expected.begin(), expected.end()));
    EXPECT_EQ(validate_wire_frame(frame), ProtocolError::none);
}

TEST(Replication, CapsSnapshotsAtSixteenPlayers) {
    std::array<WorldPlayerState, 17> players{};
    for (std::size_t index = 0; index < players.size(); ++index) {
        players[index].id = index + 1;
    }
    const auto frame = encode_snapshot({0, players}, 1, 0);
    ASSERT_EQ(frame.size(), 399U);
    EXPECT_EQ(frame[30], 16);
    EXPECT_EQ(frame[frame.size() - 16], 16);
    EXPECT_EQ(validate_wire_frame(frame), ProtocolError::none);
}

TEST(Replication, RejectsInvalidHeaderAndEventPayload) {
    const std::array<std::uint8_t, 3> reject{7, 0, 2};
    EXPECT_EQ(validate_wire_frame(encode_event(reject, 1)), ProtocolError::none);
    const std::array<std::uint8_t, 3> invalid_event{7, 0, 0};
    EXPECT_THROW(static_cast<void>(encode_event(invalid_event, 1)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(encode_snapshot({}, 0, 0)), std::invalid_argument);
}

TEST(Replication, PongEchoesTheCompleteTimestamp) {
    const std::array<std::uint8_t, 8> timestamp{0xfe, 2, 3, 4, 5, 6, 7, 8};
    const auto frame = encode_pong(timestamp, 1);
    EXPECT_EQ(validate_wire_frame(frame), ProtocolError::none);
    ASSERT_EQ(frame.size(), 22U);
    EXPECT_EQ(Frame(frame.begin() + kProtocolHeaderSize, frame.end()),
        Frame(timestamp.begin(), timestamp.end()));
}

TEST(OutboundQueue, SlowRecipientDropsOnlyOnceAndKeepsActiveWriteAlive) {
    OutboundQueue stalled(2);
    OutboundQueue healthy(2);
    EXPECT_EQ(stalled.push({1}), EnqueueResult::accepted);
    const auto in_flight = stalled.front();
    ASSERT_TRUE(in_flight);
    EXPECT_EQ(stalled.push({2}), EnqueueResult::accepted);
    EXPECT_EQ(stalled.push({3}), EnqueueResult::drop_slow_client);
    EXPECT_EQ(stalled.push({4}), EnqueueResult::closed);
    stalled.complete_write();
    EXPECT_FALSE(stalled.front());
    EXPECT_EQ(*in_flight, Frame{1});
    EXPECT_EQ(healthy.push({3}), EnqueueResult::accepted);
    const auto delivered = healthy.front();
    ASSERT_TRUE(delivered);
    EXPECT_EQ(*delivered, Frame{3});
    healthy.complete_write();
    EXPECT_FALSE(healthy.front());
}

TEST(OutboundQueue, RejectsOversizedFramesWithoutConsumingCapacity) {
    OutboundQueue queue(1);
    EXPECT_THROW(
        static_cast<void>(queue.push(Frame(kProtocolHeaderSize + kMaximumWirePayloadSize + 1))),
        std::invalid_argument);
    EXPECT_FALSE(queue.front());
    EXPECT_EQ(queue.push({1}), EnqueueResult::accepted);
}
TEST(OutboundQueue, CompletionPreservesSendOrderAndReleasesCapacity) {
    OutboundQueue queue(2);
    EXPECT_EQ(queue.push({1}), EnqueueResult::accepted);
    EXPECT_EQ(queue.push({2}), EnqueueResult::accepted);
    ASSERT_TRUE(queue.front());
    EXPECT_EQ(*queue.front(), Frame{1});
    queue.complete_write();
    EXPECT_EQ(queue.push({3}), EnqueueResult::accepted);
    ASSERT_TRUE(queue.front());
    EXPECT_EQ(*queue.front(), Frame{2});
    queue.complete_write();
    ASSERT_TRUE(queue.front());
    EXPECT_EQ(*queue.front(), Frame{3});
}

}  // namespace
}  // namespace aegisguard::net
