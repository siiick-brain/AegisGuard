#include "evidence.h"

#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace aegisguard {
namespace {

constexpr std::size_t digest_length = SHA256_DIGEST_LENGTH * 2;
constexpr std::size_t max_line_length = 4096;
constexpr std::string_view hex = "0123456789abcdef";

bool valid_digest(std::string_view digest) {
    return digest.size() == digest_length &&
        digest.find_first_not_of(hex) == std::string_view::npos;
}

bool valid_field(std::string_view field) {
    return !field.empty() && field.size() <= 1024 &&
        std::ranges::all_of(field, [](unsigned char character) {
            return character >= 0x20 && character <= 0x7e;
        });
}

std::string chain_digest(const std::string& previous, std::string_view body) {
    std::string bytes = previous;
    bytes.append(body);
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    if (!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), digest.data())) {
        return {};
    }
    std::string encoded;
    encoded.reserve(digest_length);
    for (const auto byte : digest) {
        encoded.push_back(hex[byte >> 4]);
        encoded.push_back(hex[byte & 15]);
    }
    return encoded;
}

EvidenceCheckpoint read_checkpoint(std::istream& input) {
    EvidenceCheckpoint result;
    std::array<char, 96> line{};
    while (input.getline(line.data(), line.size())) {
        if (input.eof()) {
            throw std::runtime_error("evidence checkpoint line is incomplete");
        }
        const std::string_view row(line.data(), static_cast<std::size_t>(input.gcount() - 1));
        const auto split = row.find(' ');
        if (split == std::string_view::npos) {
            throw std::runtime_error("evidence checkpoint entry is invalid");
        }
        std::uint64_t count{};
        const auto end = row.data() + split;
        const auto parsed = std::from_chars(row.data(), end, count);
        const auto digest = row.substr(split + 1);
        if (parsed.ec != std::errc{} || parsed.ptr != end ||
            result.count == std::numeric_limits<std::uint64_t>::max() ||
            count != result.count + 1 || !valid_digest(digest)) {
            throw std::runtime_error("evidence checkpoint entry is invalid");
        }
        result.count = count;
        result.digest = digest;
    }
    if (!input.eof() || input.bad() || input.gcount() != 0) {
        throw std::runtime_error("cannot read evidence checkpoint");
    }
    return result;
}

}  // namespace

bool append_evidence(std::ostream& output, EvidenceCheckpoint& checkpoint,
    EvidenceRecord record) {
    if (!valid_digest(checkpoint.digest) ||
        checkpoint.count == std::numeric_limits<std::uint64_t>::max() ||
        !valid_field(record.rule) || !valid_field(record.session) ||
        !valid_field(record.measurements)) {
        return false;
    }
    std::string body = std::to_string(record.tick);
    for (const auto field : {record.rule, record.session, record.measurements}) {
        body.push_back('\t');
        body.append(field);
    }
    auto digest = chain_digest(checkpoint.digest, body);
    if (digest.empty() || !(output << digest << '\t' << body << '\n').flush()) {
        return false;
    }
    checkpoint.digest.swap(digest);
    ++checkpoint.count;
    return true;
}

bool verify_evidence(std::istream& input, const EvidenceCheckpoint& expected) {
    if (!valid_digest(expected.digest)) {
        return false;
    }
    EvidenceCheckpoint actual;
    std::string line;
    char character{};
    while (input.get(character)) {
        if (character != '\n') {
            if (line.size() == max_line_length) {
                return false;
            }
            line.push_back(character);
            continue;
        }
        if (actual.count == expected.count || line.size() <= digest_length + 1 ||
            line[digest_length] != '\t') {
            return false;
        }
        const std::string_view record(line);
        auto digest = chain_digest(actual.digest, record.substr(digest_length + 1));
        if (digest.empty() || digest != record.substr(0, digest_length)) {
            return false;
        }
        actual.digest.swap(digest);
        ++actual.count;
        line.clear();
    }
    return input.eof() && !input.bad() && line.empty() &&
        actual.count == expected.count && actual.digest == expected.digest;
}

EvidenceFileWriter::EvidenceFileWriter(const std::filesystem::path& log_path,
                                       const std::filesystem::path& checkpoint_path) {
    namespace fs = std::filesystem;
    const bool log_exists = fs::exists(log_path);
    const bool checkpoint_exists = fs::exists(checkpoint_path);
    if (log_path.empty() || checkpoint_path.empty() ||
        fs::weakly_canonical(log_path) == fs::weakly_canonical(checkpoint_path) ||
        (log_exists && checkpoint_exists && fs::equivalent(log_path, checkpoint_path))) {
        throw std::invalid_argument("evidence and checkpoint require distinct paths");
    }
    if (log_exists != checkpoint_exists) {
        throw std::runtime_error("evidence and checkpoint must both exist");
    }
    if (log_exists) {
        std::ifstream checkpoint_input(checkpoint_path, std::ios::binary);
        std::ifstream log_input(log_path, std::ios::binary);
        if (!checkpoint_input || !log_input) {
            throw std::runtime_error("cannot open existing evidence and checkpoint");
        }
        checkpoint_ = read_checkpoint(checkpoint_input);
        if (!verify_evidence(log_input, checkpoint_)) {
            throw std::runtime_error("evidence does not match the trusted checkpoint");
        }
    }
    log_.open(log_path, std::ios::binary | std::ios::app);
    trusted_.open(checkpoint_path, std::ios::binary | std::ios::app);
    if (!log_ || !trusted_ || fs::equivalent(log_path, checkpoint_path)) {
        throw std::runtime_error("cannot open evidence and checkpoint for append");
    }
}

bool EvidenceFileWriter::append(EvidenceRecord record) {
    if (failed_) {
        return false;
    }
    // A partial write must leave recovery to verification on the next startup.
    failed_ = !append_evidence(log_, checkpoint_, record);
    if (!failed_) {
        failed_ = !(trusted_ << checkpoint_.count << ' ' << checkpoint_.digest << '\n').flush();
    }
    return !failed_;
}

}  // namespace aegisguard
