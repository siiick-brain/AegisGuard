#pragma once

#include "world_state.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <string>
#include <string_view>

namespace aegisguard {

struct EvidenceRecord {
    std::string_view rule;
    Tick tick{};
    std::string_view session;
    std::string_view measurements;
};

struct EvidenceCheckpoint {
    std::uint64_t count{};
    std::string digest = std::string(64, '0');
};

[[nodiscard]] bool append_evidence(std::ostream& output,
    EvidenceCheckpoint& checkpoint, EvidenceRecord record);
[[nodiscard]] bool verify_evidence(std::istream& input,
    const EvidenceCheckpoint& expected);

class EvidenceFileWriter {
public:
    EvidenceFileWriter(const std::filesystem::path& log_path,
                       const std::filesystem::path& checkpoint_path);
    [[nodiscard]] bool append(EvidenceRecord record);

private:
    EvidenceCheckpoint checkpoint_;
    std::ofstream log_;
    std::ofstream trusted_;
    bool failed_{};
};

}  // namespace aegisguard
