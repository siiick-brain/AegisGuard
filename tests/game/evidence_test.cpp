#include "evidence.h"

#include <gtest/gtest.h>

#include <chrono>
#include <sstream>
#include <stdexcept>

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

class EvidenceFileTest : public testing::Test {
protected:
    void SetUp() override {
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = std::filesystem::temp_directory_path() /
            ("aegisguard-evidence-" + std::to_string(ticks));
        ASSERT_TRUE(std::filesystem::create_directory(directory));
        log_path = directory / "detection.log";
        checkpoint_path = directory / "checkpoint";
    }

    void TearDown() override {
        std::error_code ignored;
        std::filesystem::remove(log_path, ignored);
        std::filesystem::remove(checkpoint_path, ignored);
        std::filesystem::remove(directory, ignored);
    }

    std::filesystem::path directory;
    std::filesystem::path log_path;
    std::filesystem::path checkpoint_path;
};

TEST_F(EvidenceFileTest, ResumesFromAnIndependentCheckpoint) {
    {
        EvidenceFileWriter writer(log_path, checkpoint_path);
        ASSERT_TRUE(writer.append({"speed", 1, "session-1", "count=1"}));
    }
    {
        EvidenceFileWriter writer(log_path, checkpoint_path);
        ASSERT_TRUE(writer.append({"aim_snap", 2, "session-1", "count=2"}));
    }
    std::ifstream checkpoint(checkpoint_path, std::ios::binary);
    EvidenceCheckpoint expected;
    ASSERT_TRUE(checkpoint >> expected.count >> expected.digest);
    EXPECT_EQ(expected.count, 1U);
    ASSERT_TRUE(checkpoint >> expected.count >> expected.digest);
    EXPECT_EQ(expected.count, 2U);
    std::ifstream input(log_path, std::ios::binary);
    EXPECT_TRUE(verify_evidence(input, expected));
}

TEST_F(EvidenceFileTest, RefusesToResumeWhenLogWasTruncated) {
    {
        EvidenceFileWriter writer(log_path, checkpoint_path);
        ASSERT_TRUE(writer.append({"speed", 1, "session-1", "count=1"}));
    }
    std::filesystem::resize_file(log_path, 0);
    EXPECT_THROW(EvidenceFileWriter(log_path, checkpoint_path), std::runtime_error);
}

TEST_F(EvidenceFileTest, RejectsPartialCheckpointAndSameFilePaths) {
    {
        EvidenceFileWriter writer(log_path, checkpoint_path);
        ASSERT_TRUE(writer.append({"speed", 1, "session-1", "count=1"}));
    }
    std::filesystem::resize_file(checkpoint_path, std::filesystem::file_size(checkpoint_path) - 1);
    EXPECT_THROW(EvidenceFileWriter(log_path, checkpoint_path), std::runtime_error);
    EXPECT_THROW(EvidenceFileWriter(log_path, log_path), std::invalid_argument);
}

}  // namespace
}  // namespace aegisguard
