#include "aegisguard/simulation.hpp"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

int main(int argc, char* argv[]) {
    const std::string_view first = argc > 1 ? argv[1] : "";
    const bool check = first == "--check";
    if (argc != (check ? 3 : 2) || (!check && first.starts_with("--"))) {
        std::cerr << "Usage: aegisguard_export_sim_constants [--check] <fixture.json>\n";
        return 2;
    }

    constexpr aegisguard::SimulationConfig config;
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::setprecision(std::numeric_limits<double>::max_digits10)
         << "{\n"
         << "  \"world_width\": " << config.world_width << ",\n"
         << "  \"world_height\": " << config.world_height << ",\n"
         << "  \"max_speed\": " << config.max_speed << ",\n"
         << "  \"fixed_delta_seconds\": " << config.fixed_delta_seconds << "\n"
         << "}\n";
    const auto expected = json.str();
    if (check) {
        std::ifstream fixture(argv[2]);
        std::string actual(expected.size(), '\0');
        fixture.read(actual.data(), static_cast<std::streamsize>(actual.size()));
        if (fixture && actual == expected && fixture.peek() == std::char_traits<char>::eof() &&
            fixture.eof() && !fixture.bad()) {
            return 0;
        }
        std::cerr << "Simulation constants fixture is missing or out of date\n";
        return 1;
    }

    std::ofstream fixture(argv[1], std::ios::binary);
    fixture << expected;
    fixture.close();
    if (!fixture) {
        std::cerr << "Unable to write simulation constants fixture\n";
        return 1;
    }
    return 0;
}
