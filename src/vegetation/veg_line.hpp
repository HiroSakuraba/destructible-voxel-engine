#pragma once
#include <map>
#include <string>
#include <string_view>

namespace dve::vegetation {
// One line of a .veg or .presets file: word ["quoted name" | name] key=value key="value with spaces" ... # comment
struct VegLine { int number{}; std::string word, name; std::map<std::string, std::string> options; };
[[nodiscard]] bool split_veg_line(std::string_view text, int number, VegLine& line, std::string& problem);
} // namespace dve::vegetation
