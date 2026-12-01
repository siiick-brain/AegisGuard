#include "aegisguard/protocol.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisguard {
namespace {

using Clock = TokenBucket::Clock;

std::array<std::uint8_t, kMaximumFrameSize> make_frame(
    std::uint64_t sequence, std::int16_t x, std::int16_t y,
    std::uint16_t angle = 0, std::int32_t position_x = 10000,
    std::int32_t position_y = 10000) {
    std::array<std::uint8_t, kMaximumFrameSize> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kMoveMessageType;
    bytes[4] = 0;
    bytes[5] = static_cast<std::uint8_t>(kMovePayloadSize);
    for (std::size_t index = 0; index < 8; ++index) {
        const auto shift = static_cast<unsigned int>((7 - index) * 8);
        bytes[6 + index] = static_cast<std::uint8_t>(sequence >> shift);
    }

    const auto x_bits = static_cast<std::uint16_t>(x);
    const auto y_bits = static_cast<std::uint16_t>(y);
    bytes[14] = static_cast<std::uint8_t>(x_bits >> 8U);
    bytes[15] = static_cast<std::uint8_t>(x_bits);
    bytes[16] = static_cast<std::uint8_t>(y_bits >> 8U);
    bytes[17] = static_cast<std::uint8_t>(y_bits);
    bytes[18] = static_cast<std::uint8_t>(angle >> 8U);
    bytes[19] = static_cast<std::uint8_t>(angle);
    for (std::size_t index = 0; index < 4; ++index) {
        const auto shift = static_cast<unsigned int>((3 - index) * 8);
        bytes[20 + index] = static_cast<std::uint8_t>(
            static_cast<std::uint32_t>(position_x) >> shift);
        bytes[24 + index] = static_cast<std::uint8_t>(
            static_cast<std::uint32_t>(position_y) >> shift);
    }
    return bytes;
}

std::array<std::uint8_t, kHelloFrameSize> make_hello() {
    std::array<std::uint8_t, kHelloFrameSize> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kHelloMessageType;
    bytes[5] = static_cast<std::uint8_t>(kHelloPayloadSize);
    bytes[14] = 0;
    bytes[15] = kProtocolVersion;
    return bytes;
}

std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize>
make_fire_frame(
    std::uint64_t sequence, std::uint16_t angle, std::uint64_t tick_reference) {
    std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize> bytes{};
    bytes[0] = 0x41;
    bytes[1] = 0x47;
    bytes[2] = kProtocolVersion;
    bytes[3] = kFireMessageType;
    bytes[5] = static_cast<std::uint8_t>(kFirePayloadSize);
    for (std::size_t index = 0; index < 8; ++index) {
        const auto shift = static_cast<unsigned int>((7 - index) * 8);
        bytes[6 + index] = static_cast<std::uint8_t>(sequence >> shift);
        bytes[kProtocolHeaderSize + 2 + index] =
            static_cast<std::uint8_t>(tick_reference >> shift);
    }
    bytes[kProtocolHeaderSize] = static_cast<std::uint8_t>(angle >> 8U);
    bytes[kProtocolHeaderSize + 1] = static_cast<std::uint8_t>(angle);
    return bytes;
}

TEST(ProtocolTest, DecodesVersionThreeMovementFrameWithAimAndPositionClaim) {
    const auto bytes = make_frame(42, -1000, 500, 16384, 12500, 7500);

    const auto result = decode_move_frame(bytes);

    ASSERT_EQ(result.error, ProtocolError::none);
    EXPECT_EQ(result.frame.sequence, 42U);
    EXPECT_DOUBLE_EQ(result.frame.x, -1.0);
    EXPECT_DOUBLE_EQ(result.frame.y, 0.5);
    EXPECT_NEAR(result.frame.aim_angle_radians, 1.57079632679, 1e-4);
    EXPECT_DOUBLE_EQ(result.frame.reported_position_x, 12.5);
    EXPECT_DOUBLE_EQ(result.frame.reported_position_y, 7.5);
}

TEST(ProtocolTest, DecodesVersionThreeFireIntent) {
    const auto bytes = make_fire_frame(17, 16384, 42);

    const auto result = decode_fire_frame(bytes);

    ASSERT_EQ(result.error, ProtocolError::none);
    EXPECT_EQ(result.frame.sequence, 17U);
    EXPECT_NEAR(result.frame.aim_angle_radians, 1.57079632679, 1e-4);
    EXPECT_EQ(result.frame.tick_reference, 42U);
}

TEST(ProtocolTest, RejectsFireFrameThatCarriesForgedHealthOrHitClaims) {
    std::array<std::uint8_t, kProtocolHeaderSize + kFirePayloadSize + 8> bytes{};
    const auto valid = make_fire_frame(1, 0, 0);
    std::copy(valid.begin(), valid.end(), bytes.begin());
    const auto claimed_payload_size = kFirePayloadSize + 8;
    bytes[4] = static_cast<std::uint8_t>(claimed_payload_size >> 8U);
    bytes[5] = static_cast<std::uint8_t>(claimed_payload_size);
    bytes[kProtocolHeaderSize + kFirePayloadSize] = 0xff;
    bytes[kProtocolHeaderSize + kFirePayloadSize + 1] = 0xff;

    EXPECT_EQ(decode_fire_frame(bytes).error, ProtocolError::payload_too_large);
}

TEST(ProtocolTest, RequiresExplicitVersionedHello) {
    const auto bytes = make_hello();

    const auto result = decode_hello_frame(bytes);

    ASSERT_EQ(result.error, ProtocolError::none);
    EXPECT_EQ(result.frame.protocol_version, kProtocolVersion);

    auto wrong_version = bytes;
    wrong_version[15] = 1;
    EXPECT_EQ(decode_hello_frame(wrong_version).error,
              ProtocolError::unsupported_version);
}

TEST(ProtocolTest, RejectsOldProtocolVersion) {
    auto bytes = make_frame(1, 0, 0);
    bytes[2] = kProtocolVersion - 1;
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::unsupported_version);
}

TEST(ProtocolTest, RejectsMalformedHeadersAndLengths) {
    auto bytes = make_frame(1, 0, 0);
    EXPECT_EQ(decode_move_frame(std::span(bytes).first(5)).error,
              ProtocolError::incomplete_header);

    bytes[0] = 0;
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::invalid_magic);
    bytes[0] = 0x41;
    bytes[2] = kProtocolVersion - 1;
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::unsupported_version);
    bytes[2] = kProtocolVersion;
    bytes[3] = 0xff;
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::unknown_message_type);
    bytes[3] = kMoveMessageType;
    bytes[5] = static_cast<std::uint8_t>(kMovePayloadSize + 1);
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::payload_too_large);
    bytes[5] = 0;
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::invalid_payload_length);
}

TEST(ProtocolTest, RejectsIncompleteFramesTrailingBytesAndInvalidSequence) {
    auto bytes = make_frame(1, 0, 0);
    EXPECT_EQ(decode_move_frame(std::span(bytes).first(kMaximumFrameSize - 1)).error,
              ProtocolError::incomplete_frame);

    std::vector<std::uint8_t> trailing(bytes.begin(), bytes.end());
    trailing.push_back(0);
    EXPECT_EQ(decode_move_frame(trailing).error, ProtocolError::trailing_bytes);

    bytes = make_frame(0, 0, 0);
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::invalid_sequence);
}

TEST(ProtocolTest, RejectsMovementOutsideNormalizedRange) {
    const auto bytes = make_frame(1, 1001, 0);
    EXPECT_EQ(decode_move_frame(bytes).error, ProtocolError::invalid_movement);
}

TEST(ProtocolTest, AcceptsOnlyStrictlyIncreasingSequences) {
    SequenceGuard guard;
    EXPECT_EQ(guard.accept(0), ProtocolError::invalid_sequence);
    EXPECT_EQ(guard.accept(4), ProtocolError::none);
    EXPECT_EQ(guard.accept(4), ProtocolError::replay_or_out_of_order);
    EXPECT_EQ(guard.accept(3), ProtocolError::replay_or_out_of_order);
    EXPECT_EQ(guard.accept(5), ProtocolError::none);
    EXPECT_EQ(guard.last_accepted(), 5U);
}

TEST(ProtocolTest, ReadsACompleteFrameFromTcpStream) {
    asio::io_context context;
    asio::ip::tcp::acceptor acceptor(
        context, {asio::ip::address_v4::loopback(), 0});
    asio::ip::tcp::socket sender(context);
    asio::ip::tcp::socket receiver(context);
    sender.connect(acceptor.local_endpoint());
    acceptor.accept(receiver);

    const auto bytes = make_frame(8, 250, -250);
    asio::write(sender, asio::buffer(bytes));

    const auto result = read_move_frame(receiver);

    ASSERT_EQ(result.error, ProtocolError::none);
    EXPECT_EQ(result.frame.sequence, 8U);
    EXPECT_DOUBLE_EQ(result.frame.x, 0.25);
    EXPECT_DOUBLE_EQ(result.frame.y, -0.25);
}

TEST(ProtocolTest, EnforcesTokenBucketCapacityAndRefill) {
    const auto start = Clock::time_point{};
    TokenBucket limiter(2.0, 2.0, start);

    EXPECT_TRUE(limiter.consume(start));
    EXPECT_TRUE(limiter.consume(start));
    EXPECT_FALSE(limiter.consume(start));
    EXPECT_TRUE(limiter.consume(start + std::chrono::milliseconds(500)));
    EXPECT_FALSE(limiter.consume(start + std::chrono::milliseconds(500)));
    EXPECT_TRUE(limiter.consume(start + std::chrono::seconds(5)));
    EXPECT_TRUE(limiter.consume(start + std::chrono::seconds(5)));
    EXPECT_FALSE(limiter.consume(start + std::chrono::seconds(5)));
}

TEST(ProtocolTest, RejectsInvalidRateLimitConfigurationAndClockRegression) {
    const auto start = Clock::time_point{};
    EXPECT_THROW(TokenBucket(0.0, 1.0, start), std::invalid_argument);
    EXPECT_THROW(
        TokenBucket(1.0, std::numeric_limits<double>::infinity(), start),
        std::invalid_argument);

    TokenBucket limiter(1.0, 1.0, start);
    EXPECT_FALSE(limiter.consume(start - std::chrono::seconds(1)));
    EXPECT_DOUBLE_EQ(limiter.available_tokens(), 1.0);
}

std::vector<std::uint8_t> wire(std::uint8_t type, std::vector<std::uint8_t> payload,
                               std::uint64_t sequence = 1) {
    std::vector<std::uint8_t> frame{'A', 'G', kProtocolVersion, type,
        static_cast<std::uint8_t>(payload.size() >> 8U), static_cast<std::uint8_t>(payload.size())};
    for (int shift = 56; shift >= 0; shift -= 8) {
        frame.push_back(static_cast<std::uint8_t>(sequence >> static_cast<unsigned>(shift)));
    }
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

std::vector<std::uint8_t> bytes_with(std::size_t size, std::initializer_list<std::pair<std::size_t, std::uint8_t>> set) {
    std::vector<std::uint8_t> payload(size, 0);
    for (const auto& [offset, value] : set) {
        payload[offset] = value;
    }
    return payload;
}

TEST(ProtocolWireTest, EventKindsEnforceTheirSizesAndNonZeroFields) {
    struct Case { std::vector<std::uint8_t> payload; ProtocolError expected; };
    const std::vector<Case> cases{
        {bytes_with(27, {{0, 1}, {8, 1}, {16, 1}, {18, 1}}), ProtocolError::none},
        {bytes_with(27, {{0, 1}, {16, 1}, {18, 1}}), ProtocolError::invalid_payload},
        {bytes_with(27, {{0, 1}, {8, 1}, {16, 1}}), ProtocolError::invalid_payload},
        {bytes_with(26, {{0, 1}, {8, 1}, {16, 1}, {18, 1}}), ProtocolError::invalid_payload},
        {bytes_with(25, {{0, 2}, {8, 1}, {16, 1}}), ProtocolError::none},
        {bytes_with(25, {{0, 2}, {8, 1}}), ProtocolError::invalid_payload},
        {bytes_with(17, {{0, 3}, {8, 1}}), ProtocolError::none},
        {bytes_with(17, {{0, 4}}), ProtocolError::invalid_payload},
        {bytes_with(9, {{0, 5}}), ProtocolError::none},
        {bytes_with(10, {{0, 5}}), ProtocolError::invalid_payload},
        {bytes_with(20, {{0, 6}, {9, 1}, {17, 1}}), ProtocolError::none},
        {bytes_with(20, {{0, 6}, {9, 1}}), ProtocolError::invalid_payload},
        {bytes_with(21, {{0, 6}, {9, 1}, {17, 1}}), ProtocolError::invalid_payload},
        {bytes_with(3, {{0, 7}, {2, 1}}), ProtocolError::none},
        {bytes_with(3, {{0, 7}}), ProtocolError::invalid_payload},
        {bytes_with(4, {{0, 8}, {1, 2}, {3, 1}}), ProtocolError::none},
        {bytes_with(4, {{0, 8}, {1, 3}, {3, 1}}), ProtocolError::invalid_payload},
        {bytes_with(4, {{0, 8}, {1, 1}}), ProtocolError::invalid_payload},
        {bytes_with(4, {{0, 9}}), ProtocolError::invalid_payload},
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        EXPECT_EQ(validate_wire_frame(wire(kEventMessageType, cases[i].payload)), cases[i].expected) << i;
    }
}

TEST(ProtocolWireTest, SnapshotsRejectZeroIdsReservedFlagsAndWrongCounts) {
    auto snapshot = bytes_with(17 + 23, {{16, 1}, {17 + 7, 5}});
    EXPECT_EQ(validate_wire_frame(wire(kSnapshotMessageType, snapshot)), ProtocolError::none);
    auto reserved = snapshot;
    reserved[17 + 22] = 0x04;
    EXPECT_EQ(validate_wire_frame(wire(kSnapshotMessageType, reserved)), ProtocolError::invalid_payload);
    auto zero_id = bytes_with(17 + 23, {{16, 1}});
    EXPECT_EQ(validate_wire_frame(wire(kSnapshotMessageType, zero_id)), ProtocolError::invalid_payload);
    auto miscounted = bytes_with(17 + 23, {{16, 2}, {17 + 7, 5}});
    EXPECT_EQ(validate_wire_frame(wire(kSnapshotMessageType, miscounted)), ProtocolError::invalid_payload);
    EXPECT_EQ(validate_wire_frame(wire(kSnapshotMessageType, bytes_with(18, {}))),
              ProtocolError::invalid_payload_length);
}

TEST(ProtocolWireTest, HeadersCheckPayloadSizesAndTheSequenceRule) {
    EXPECT_EQ(validate_wire_frame(wire(kPingMessageType, bytes_with(7, {}))), ProtocolError::invalid_payload_length);
    EXPECT_EQ(validate_wire_frame(wire(kPongMessageType, bytes_with(8, {}))), ProtocolError::none);
    EXPECT_EQ(validate_wire_frame(wire(kFireMessageType, bytes_with(9, {}))), ProtocolError::invalid_payload_length);
    EXPECT_EQ(validate_wire_frame(wire(kEventMessageType, bytes_with(2, {{0, 7}}))),
              ProtocolError::invalid_payload_length);
    EXPECT_EQ(validate_wire_frame(wire(kHelloMessageType, {0, 4}, 1)), ProtocolError::invalid_sequence);
    EXPECT_EQ(validate_wire_frame(wire(kPingMessageType, bytes_with(8, {}), 0)), ProtocolError::invalid_sequence);
    auto truncated = wire(kPongMessageType, bytes_with(8, {}));
    truncated.pop_back();
    EXPECT_EQ(validate_wire_frame(truncated), ProtocolError::incomplete_frame);
}

TEST(ProtocolWireTest, DecodersRejectTheWrongTypeAndFrameLength) {
    const auto ping = wire(kPingMessageType, bytes_with(8, {}));
    EXPECT_EQ(decode_input_frame(ping).error, ProtocolError::unknown_message_type);
    EXPECT_EQ(decode_fire_frame(ping).error, ProtocolError::unknown_message_type);
    EXPECT_EQ(decode_hello_frame(ping).error, ProtocolError::unknown_message_type);
    auto fire = wire(kFireMessageType, bytes_with(10, {}));
    fire.push_back(0);
    EXPECT_EQ(decode_fire_frame(fire).error, ProtocolError::trailing_bytes);
    fire.resize(fire.size() - 2);
    EXPECT_EQ(decode_fire_frame(fire).error, ProtocolError::incomplete_frame);
    auto input = wire(kInputMessageType, bytes_with(kInputPayloadSize, {}));
    input.push_back(0);
    EXPECT_EQ(decode_input_frame(input).error, ProtocolError::trailing_bytes);
    auto hello = wire(kHelloMessageType, {0, 4}, 0);
    hello.push_back(0);
    EXPECT_EQ(decode_hello_frame(hello).error, ProtocolError::trailing_bytes);
    EXPECT_EQ(decode_input_frame(std::vector<std::uint8_t>{'A', 'G'}).error, ProtocolError::incomplete_header);
    auto far_y = wire(kInputMessageType, bytes_with(kInputPayloadSize, {{2, 0x03}, {3, 0xE9}}));
    EXPECT_EQ(decode_input_frame(far_y).error, ProtocolError::invalid_movement);
}


}  // namespace
}  // namespace aegisguard
