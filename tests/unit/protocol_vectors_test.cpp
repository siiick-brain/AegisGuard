#include "aegisguard/protocol.hpp"

#include <gtest/gtest.h>

#include <charconv>
#include <string_view>
#include <vector>

namespace {

using aegisguard::ProtocolError;

struct WireVector {
    std::string_view name;
    std::string_view hex;
    ProtocolError error;
};

constexpr WireVector kVectors[] = {
#include "protocol_vectors.inc"
};

TEST(ProtocolVectorsTest, SharedFramesMatchExpectedDecodeResults) {
    for (const auto& vector : kVectors) {
        SCOPED_TRACE(vector.name);
        ASSERT_EQ(vector.hex.size() % 2, 0U);
        std::vector<std::uint8_t> bytes;
        for (std::size_t offset = 0; offset < vector.hex.size(); offset += 2) {
            unsigned value = 0;
            const char* end = vector.hex.data() + offset + 2;
            const auto result = std::from_chars(end - 2, end, value, 16);
            ASSERT_EQ(result.ec, std::errc{});
            ASSERT_EQ(result.ptr, end);
            bytes.push_back(static_cast<std::uint8_t>(value));
        }
        EXPECT_EQ(aegisguard::validate_wire_frame(bytes), vector.error);
        if (vector.name == "input-fire") {
            const auto input = aegisguard::decode_input_frame(bytes);
            EXPECT_EQ(input.movement.sequence, 1U);
            EXPECT_DOUBLE_EQ(input.movement.x, 1.0);
            EXPECT_DOUBLE_EQ(input.movement.reported_position_x, 10.0);
            EXPECT_EQ(input.buttons, aegisguard::kFireButton);
        }
    }
}

}  // namespace
