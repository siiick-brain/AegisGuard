#include "evidence.h"

#include <charconv>
#include <fstream>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: evidence-verify LOG TRUSTED_COUNT TRUSTED_DIGEST\n";
        return 2;
    }
    aegisguard::EvidenceCheckpoint checkpoint;
    const std::string_view count(argv[2]);
    const auto end = count.data() + count.size();
    const auto parsed = std::from_chars(count.data(), end, checkpoint.count);
    checkpoint.digest = argv[3];
    std::ifstream input(argv[1], std::ios::binary);
    if (!input || parsed.ec != std::errc{} || parsed.ptr != end ||
        !aegisguard::verify_evidence(input, checkpoint)) {
        std::cout << "FAIL\n";
        return 1;
    }
    std::cout << "OK\n";
    return 0;
}
