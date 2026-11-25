#include "evidence.h"

#include <gtest/gtest.h>

#include <sstream>

namespace aegisguard {
namespace {

class EvidenceTest : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(append_evidence(log, checkpoint, {"speed", 15, "session-1", "delta=10"}));
        ASSERT_TRUE(append_evidence(log, checkpoint, {"aim", 23, "session-1", "angle=80"}));
    }

    bool verifies(const std::string& bytes) const {
        std::istringstream input(bytes);
        return verify_evidence(input, checkpoint);
    }

    std::ostringstream log;
    EvidenceCheckpoint checkpoint;
};

TEST_F(EvidenceTest, VerifiesIntactLogAgainstTrustedCheckpoint) {
    EXPECT_EQ(checkpoint.count, 2U);
    EXPECT_TRUE(verifies(log.str()));
}

TEST_F(EvidenceTest, DetectsTampering) {
    auto bytes = log.str();
    bytes.replace(bytes.find("delta=10"), 8, "delta=11");
    EXPECT_FALSE(verifies(bytes));
}

TEST_F(EvidenceTest, DetectsReordering) {
    const auto bytes = log.str();
    const auto boundary = bytes.find('\n') + 1;
    EXPECT_FALSE(verifies(bytes.substr(boundary) + bytes.substr(0, boundary)));
}

TEST_F(EvidenceTest, DetectsTruncationAtRecordBoundary) {
    const auto bytes = log.str();
    EXPECT_FALSE(verifies(bytes.substr(0, bytes.find('\n') + 1)));
    EXPECT_FALSE(verifies(bytes.substr(0, bytes.size() - 1)));
}

TEST_F(EvidenceTest, RejectsForgedRecordBoundary) {
    EXPECT_FALSE(append_evidence(log, checkpoint, {"speed\nforged", 24, "session-1", "delta=100"}));
    EXPECT_EQ(checkpoint.count, 2U);
    EXPECT_TRUE(verifies(log.str()));
}

TEST(EvidenceEmptyTest, AcceptsEmptyLogOnlyWithGenesisCheckpoint) {
    std::istringstream empty;
    EXPECT_TRUE(verify_evidence(empty, {}));
    std::istringstream missing;
    EXPECT_FALSE(verify_evidence(missing, {1, std::string(64, 'a')}));
}

}  // namespace
}  // namespace aegisguard
