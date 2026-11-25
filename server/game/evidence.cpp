#include "evidence.h"

#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <istream>
#include <limits>
#include <ostream>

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

}  // namespace aegisguard
