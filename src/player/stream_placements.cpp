#include "dve/player/stream_placements.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

#include "dve/ai/json.hpp"

namespace dve::player {
namespace {
using ai::JsonValue;

const JsonValue& field(const JsonValue& object, const char* key) {
    if (const auto* value = object.find(key)) return *value;
    throw std::runtime_error(std::string("Missing placement field ") + key);
}

template<std::size_t N>
std::array<float, N> vector(const JsonValue& obj, const char* key) {
    const auto& value = field(obj, key);
    if (!value.is_array() || value.as_array().size() != N) throw std::runtime_error(std::string("Invalid ") + key);
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i) {
        const auto& element = value.as_array()[i];
        if (!element.is_number() || !(std::abs(element.as_number()) <= 1.0e6))
            throw std::runtime_error(std::string("Invalid ") + key);
        result[i] = static_cast<float>(element.as_number());
    }
    return result;
}

Float3 xyz(const JsonValue& obj, const char* key) {
    const auto v = vector<3>(obj, key);
    return {v[0], v[1], v[2]};
}
} // namespace

bool load_stream_placements(const std::filesystem::path& path, StreamPlacements& out, std::string* error) {
    try {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (!input || size <= 0 || size > 64 * 1024 * 1024)
            throw std::runtime_error("Cannot read placement file or file exceeds 64 MiB");
        std::string text(static_cast<std::size_t>(size), '\0');
        input.seekg(0);
        if (!input.read(text.data(), size)) throw std::runtime_error("Incomplete placement file");
        const auto parsed = ai::parse_json(text);
        if (!parsed.value) throw std::runtime_error(parsed.error);
        const auto& root = *parsed.value;
        if (field(root, "version").as_number() != 1 || field(root, "units").as_string() != "m" ||
            field(root, "up").as_string() != "Y") throw std::runtime_error("Expected version 1, metres and Y up");
        const auto& entries = field(root, "instances").as_array();
        if (entries.size() > 100000) throw std::runtime_error("Too many placements");
        StreamPlacements result;
        result.instances.reserve(entries.size());
        std::set<std::uint64_t> ids;
        for (const auto& entry : entries) {
            const auto id = field(entry, "id").as_number();
            if (!(id >= 1 && id <= 9007199254740991.0) || id != std::floor(id) ||
                !ids.insert(static_cast<std::uint64_t>(id)).second) throw std::runtime_error("Invalid or duplicate placement ID");
            const std::string shape(field(entry, "shape").as_string());
            if (shape.empty() || shape.size() > 128 ||
                shape.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-") != std::string::npos)
                throw std::runtime_error("Invalid placement prototype name");
            auto [prototype, added] = result.prototypes.try_emplace(shape);
            if (added) {
                auto mesh = read_dmesh(path.parent_path() / (shape + ".dmesh"));
                if (!mesh) throw std::runtime_error(shape + ": " + mesh.error);
                prototype->second = std::move(mesh.asset);
            }
            const auto q = vector<4>(entry, "q_xyzw");
            const float length = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
            if (std::abs(length - 1.0F) > 0.001F) throw std::runtime_error("Placement rotation must be unit length");
            const auto scale = xyz(entry, "scale");
            const auto tint = xyz(entry, "tint");
            if (std::min({scale.x, scale.y, scale.z}) < 0.0001F || std::min({tint.x, tint.y, tint.z}) < 0)
                throw std::runtime_error("Placement scales must be positive and tint nonnegative");
            result.instances.push_back({static_cast<std::uint64_t>(id), &prototype->second,
                {xyz(entry, "p"), {q[0]/length, q[1]/length, q[2]/length, q[3]/length}}, scale, tint});
        }
        std::stable_sort(result.instances.begin(), result.instances.end(), [](const auto& a, const auto& b) {
            return a.prototype->contentHash < b.prototype->contentHash;
        });
        out.prototypes.swap(result.prototypes);
        out.instances.swap(result.instances);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

} // namespace dve::player
