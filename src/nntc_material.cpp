#include "dve/nntc_material.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <utility>
#include <variant>

namespace dve {
namespace {

bool fail(std::string* error, std::string msg) {
    if (error != nullptr) *error = std::move(msg);
    return false;
}

// Small strict JSON parser matching the repository's zero-dependency pattern.
struct JsonVal {
    using Array = std::vector<JsonVal>;
    using Object = std::map<std::string, JsonVal, std::less<>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data{nullptr};

    [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<Object>(data); }
    [[nodiscard]] bool is_array() const noexcept { return std::holds_alternative<Array>(data); }
    [[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool is_number() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }

    [[nodiscard]] const Object& object() const { return std::get<Object>(data); }
    [[nodiscard]] const Array& array() const { return std::get<Array>(data); }
    [[nodiscard]] const std::string& string() const { return std::get<std::string>(data); }
    [[nodiscard]] double number() const { return std::get<double>(data); }
    [[nodiscard]] bool boolean() const { return std::get<bool>(data); }

    [[nodiscard]] const JsonVal* find(std::string_view key) const noexcept {
        if (!is_object()) return nullptr;
        const auto& obj = object();
        const auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    bool parse(JsonVal& out, std::string* error) {
        skip_ws();
        if (!parse_value(out, error, 0)) return false;
        skip_ws();
        if (pos_ != text_.size()) return fail(error, "NNTC JSON: trailing characters after root value");
        return true;
    }

private:
    static constexpr int kMaxDepth = 32;

    void skip_ws() noexcept {
        while (pos_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[pos_]))) ++pos_;
    }

    bool consume(char ch) noexcept {
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool expect_lit(std::string_view lit) noexcept {
        if (text_.substr(pos_, lit.size()) != lit) return false;
        pos_ += lit.size();
        return true;
    }

    bool parse_string(std::string& out, std::string* error) {
        skip_ws();
        if (pos_ >= text_.size() || text_[pos_] != '"') return fail(error, "NNTC JSON: expected string");
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= text_.size()) return fail(error, "NNTC JSON: truncated escape sequence");
                const char e = text_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > text_.size()) return fail(error, "NNTC JSON: truncated \\u escape");
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = text_[pos_++];
                            code <<= 4U;
                            if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                            else return fail(error, "NNTC JSON: invalid \\u hex digit");
                        }
                        if (code <= 0x7FU) out.push_back(static_cast<char>(code));
                        else out.push_back('?');
                        break;
                    }
                    default: return fail(error, "NNTC JSON: invalid escape character");
                }
            } else {
                out.push_back(c);
            }
        }
        return fail(error, "NNTC JSON: unterminated string");
    }

    bool parse_number(double& out, std::string* error) {
        skip_ws();
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') ++pos_;
        if (pos_ >= text_.size()) return fail(error, "NNTC JSON: expected number");
        if (text_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        } else {
            return fail(error, "NNTC JSON: invalid number");
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                return fail(error, "NNTC JSON: invalid fractional number");
            }
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                return fail(error, "NNTC JSON: invalid exponent");
            }
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        }
        const std::string buf(text_.substr(start, pos_ - start));
        char* endPtr = nullptr;
        out = std::strtod(buf.c_str(), &endPtr);
        if (endPtr == buf.c_str() || !std::isfinite(out)) return fail(error, "NNTC JSON: non-finite number");
        return true;
    }

    bool parse_value(JsonVal& out, std::string* error, int depth) {
        if (depth > kMaxDepth) return fail(error, "NNTC JSON: nesting depth exceeded");
        skip_ws();
        if (pos_ >= text_.size()) return fail(error, "NNTC JSON: unexpected end of input");
        const char ch = text_[pos_];
        if (ch == 'n') {
            if (!expect_lit("null")) return fail(error, "NNTC JSON: invalid literal");
            out.data = nullptr;
            return true;
        }
        if (ch == 't') {
            if (!expect_lit("true")) return fail(error, "NNTC JSON: invalid literal");
            out.data = true;
            return true;
        }
        if (ch == 'f') {
            if (!expect_lit("false")) return fail(error, "NNTC JSON: invalid literal");
            out.data = false;
            return true;
        }
        if (ch == '"') {
            std::string s;
            if (!parse_string(s, error)) return false;
            out.data = std::move(s);
            return true;
        }
        if (ch == '[') {
            ++pos_;
            JsonVal::Array arr;
            if (consume(']')) {
                out.data = std::move(arr);
                return true;
            }
            while (true) {
                JsonVal elem;
                if (!parse_value(elem, error, depth + 1)) return false;
                arr.push_back(std::move(elem));
                if (consume(']')) break;
                if (!consume(',')) return fail(error, "NNTC JSON: expected ',' or ']' in array");
            }
            out.data = std::move(arr);
            return true;
        }
        if (ch == '{') {
            ++pos_;
            JsonVal::Object obj;
            if (consume('}')) {
                out.data = std::move(obj);
                return true;
            }
            while (true) {
                std::string key;
                if (!parse_string(key, error)) return false;
                if (!consume(':')) return fail(error, "NNTC JSON: expected ':' after object key");
                JsonVal val;
                if (!parse_value(val, error, depth + 1)) return false;
                obj.insert_or_assign(std::move(key), std::move(val));
                if (consume('}')) break;
                if (!consume(',')) return fail(error, "NNTC JSON: expected ',' or '}' in object");
            }
            out.data = std::move(obj);
            return true;
        }
        double num = 0.0;
        if (!parse_number(num, error)) return false;
        out.data = num;
        return true;
    }

    std::string_view text_;
    std::size_t pos_{};
};

bool read_uint(const JsonVal* val, std::uint32_t& out) noexcept {
    if (val == nullptr || !val->is_number()) return false;
    const double v = val->number();
    if (!(v >= 0.0) || v > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) return false;
    const double r = std::floor(v);
    if (std::abs(v - r) > 1e-9) return false;
    out = static_cast<std::uint32_t>(r);
    return true;
}

bool read_float(const JsonVal* val, float& out) noexcept {
    if (val == nullptr || !val->is_number()) return false;
    const double v = val->number();
    if (!std::isfinite(v)) return false;
    const float f = static_cast<float>(v);
    if (!std::isfinite(f)) return false; // leave out untouched on overflow
    out = f;
    return true;
}

bool parse_terms(std::string_view terms, std::uint32_t& mask, std::string* error) {
    mask = 0U;
    std::vector<std::string_view> tokens;
    std::size_t i = 0;
    while (i < terms.size()) {
        while (i < terms.size() && std::isspace(static_cast<unsigned char>(terms[i]))) ++i;
        const std::size_t start = i;
        while (i < terms.size() && !std::isspace(static_cast<unsigned char>(terms[i]))) ++i;
        if (i > start) tokens.push_back(terms.substr(start, i - start));
    }
    if (tokens.size() != 3U || tokens[0] != "a" || tokens[1] != "b" || tokens[2] != "sc") {
        return fail(error, "NNTC descriptor: decoder.terms must be \"a b sc\"");
    }
    mask = kNntcTermA | kNntcTermB | kNntcTermSC;
    return true;
}

bool is_bc_format(std::uint32_t dxgiId) noexcept {
    return dxgiId == 80U || dxgiId == 81U || dxgiId == 82U || dxgiId == 83U || dxgiId == 84U || dxgiId == 85U;
}

} // namespace

bool parse_nntc_descriptor(std::string_view jsonText, NntcMaterialDescriptor& out, std::string* error) {
    if (jsonText.size() > (std::size_t{4} << 20U))
        return fail(error, "NNTC descriptor: JSON larger than 4 MiB");
    JsonVal root;
    JsonParser parser(jsonText);
    if (!parser.parse(root, error)) return false;
    if (!root.is_object()) return fail(error, "NNTC descriptor: root must be a JSON object");

    NntcMaterialDescriptor desc;
    const JsonVal* fmtVal = root.find("format");
    if (fmtVal == nullptr || !fmtVal->is_string()) return fail(error, "NNTC descriptor: missing 'format'");
    desc.format = fmtVal->string();
    if (desc.format == "nntc-dds-1") {
        desc.legacyFormatName = false;
    } else if (desc.format == "ntc-dds-1") {
        desc.legacyFormatName = true;
    } else {
        return fail(error, "NNTC descriptor: unsupported format '" + desc.format + "' (expected 'nntc-dds-1')");
    }

    if (const JsonVal* src = root.find("source"); src != nullptr && src->is_object()) {
        (void)read_uint(src->find("width"), desc.sourceWidth);
        (void)read_uint(src->find("height"), desc.sourceHeight);
        if (const JsonVal* inputs = src->find("inputs"); inputs != nullptr && inputs->is_array()) {
            if (inputs->array().size() > kNntcMaxTextures)
                return fail(error, "NNTC descriptor: source.inputs exceeds 6 textures");
            for (const JsonVal& item : inputs->array()) {
                if (!item.is_object()) continue;
                NntcInputInfo info;
                if (const auto* f = item.find("file"); f && f->is_string()) info.file = f->string();
                if (const auto* t = item.find("type"); t && t->is_string()) info.type = t->string();
                if (const auto* flt = item.find("filter"); flt && flt->is_string()) info.filter = flt->string();
                if (const auto* e = item.find("edge"); e && e->is_string()) info.edge = e->string();
                if (const auto* s = item.find("srgb"); s && s->is_bool()) info.srgb = s->boolean();
                if (const auto* n = item.find("normal_map"); n && n->is_bool()) info.normalMap = n->boolean();
                (void)read_float(item.find("weight"), info.weight);
                if (const auto* rw = item.find("rgb_weights"); rw && rw->is_array() && rw->array().size() == 3U) {
                    for (std::size_t k = 0; k < 3U; ++k) (void)read_float(&rw->array()[k], info.rgbWeights[k]);
                }
                desc.inputs.push_back(std::move(info));
            }
        }
    }

    if (const JsonVal* decObj = root.find("decode"); decObj != nullptr && decObj->is_object()) {
        (void)read_uint(decObj->find("width"), desc.decodeWidth);
        (void)read_uint(decObj->find("height"), desc.decodeHeight);
        std::uint32_t texOut = 1U;
        if (read_uint(decObj->find("textures_out"), texOut)) {
            if (texOut < 1U || texOut > kNntcMaxTextures) {
                return fail(error, "NNTC descriptor: decode.textures_out must be in 1..6");
            }
            desc.texturesOut = texOut;
        }
    }

    std::uint32_t block = 4U;
    if (read_uint(root.find("block"), block)) {
        if (block == 0U || block > 1024U) return fail(error, "NNTC descriptor: block must be in 1..1024");
        desc.block = block;
    }
    float lodBias = desc.block > 1U ? std::log2(static_cast<float>(desc.block)) : 0.0F;
    (void)read_float(root.find("lod_bias_level1"), lodBias);
    desc.lodBiasLevel1 = lodBias;

    const JsonVal* textures = root.find("textures");
    if (textures == nullptr || !textures->is_array() || textures->array().size() != 2U) {
        return fail(error, "NNTC descriptor: 'textures' must contain exactly 2 levels");
    }

    for (std::size_t li = 0; li < 2U; ++li) {
        const JsonVal& lv = textures->array()[li];
        if (!lv.is_object()) return fail(error, "NNTC descriptor: texture entry must be an object");
        std::uint32_t levelIdx = 0U;
        if (!read_uint(lv.find("level"), levelIdx) || levelIdx != static_cast<std::uint32_t>(li)) {
            return fail(error, "NNTC descriptor: texture level must match its array index");
        }
        NntcLevelDescriptor& dst = desc.levels[li];
        dst.level = levelIdx;
        (void)read_uint(lv.find("width"), dst.width);
        (void)read_uint(lv.find("height"), dst.height);
        (void)read_uint(lv.find("mip_count"), dst.mipCount);

        if (!read_uint(lv.find("channels_used"), dst.channelsUsed) ||
            dst.channelsUsed < 1U || dst.channelsUsed > kNntcMaxChannels) {
            return fail(error, "NNTC descriptor: channels_used must be in 1..4");
        }

        if (const JsonVal* filesArr = lv.find("files"); filesArr != nullptr && filesArr->is_array()) {
            if (filesArr->array().empty() || filesArr->array().size() > 2U) {
                return fail(error, "NNTC descriptor: level 'files' must contain 1 or 2 entries");
            }
            for (const JsonVal& fe : filesArr->array()) {
                if (!fe.is_object()) return fail(error, "NNTC descriptor: invalid entry in level 'files'");
                NntcFileEntry entry;
                const auto* name = fe.find("file");
                if (name == nullptr || !name->is_string() || name->string().empty()) {
                    return fail(error, "NNTC descriptor: missing 'file' in level files entry");
                }
                entry.file = name->string();
                if (const auto* df = fe.find("dxgi_format"); df && df->is_string()) entry.dxgiFormat = df->string();
                (void)read_uint(fe.find("dxgi_format_id"), entry.dxgiFormatId);
                (void)read_uint(fe.find("channels_stored"), entry.channelsStored);
                if (is_bc_format(entry.dxgiFormatId)) dst.blockCompressed = true;
                dst.files.push_back(std::move(entry));
            }
        } else {
            const auto* name = lv.find("file");
            if (name == nullptr || !name->is_string() || name->string().empty()) {
                return fail(error, "NNTC descriptor: missing 'file' or 'files' for level");
            }
            NntcFileEntry entry;
            entry.file = name->string();
            if (const auto* df = lv.find("dxgi_format"); df && df->is_string()) entry.dxgiFormat = df->string();
            (void)read_uint(lv.find("dxgi_format_id"), entry.dxgiFormatId);
            (void)read_uint(lv.find("channels_stored"), entry.channelsStored);
            if (is_bc_format(entry.dxgiFormatId)) dst.blockCompressed = true;
            dst.files.push_back(std::move(entry));
        }

        if (const JsonVal* bpc = lv.find("bits_per_channel"); bpc != nullptr && bpc->is_array()) {
            if (bpc->array().size() != dst.channelsUsed)
                return fail(error, "NNTC descriptor: bits_per_channel count must equal channels_used");
            const std::uint32_t minBits = li == 0U ? 1U : 4U;
            for (const JsonVal& b : bpc->array()) {
                std::uint32_t bits = 0U;
                if (!read_uint(&b, bits) || bits < minBits || bits > 8U) {
                    return fail(error, "NNTC descriptor: bits_per_channel out of range");
                }
                dst.bitsPerChannel.push_back(bits);
            }
        }

        if (const JsonVal* mips = lv.find("mip_sizes"); mips != nullptr && mips->is_array()) {
            if (mips->array().size() > 16U)
                return fail(error, "NNTC descriptor: mip_sizes exceeds 16 entries");
            for (const JsonVal& pair : mips->array()) {
                if (!pair.is_array() || pair.array().size() != 2U) continue;
                std::uint32_t mw = 0U, mh = 0U;
                if (read_uint(&pair.array()[0], mw) && read_uint(&pair.array()[1], mh)) {
                    dst.mipSizes.push_back({mw, mh});
                }
            }
        }

        const JsonVal* dq = lv.find("dequantise");
        if (dq == nullptr || !dq->is_object()) {
            return fail(error, "NNTC descriptor: missing 'dequantise' object");
        }
        const JsonVal* lo = dq->find("lo");
        const JsonVal* hi = dq->find("hi");
        if (lo == nullptr || !lo->is_array() || lo->array().size() < dst.channelsUsed ||
            hi == nullptr || !hi->is_array() || hi->array().size() < dst.channelsUsed) {
            return fail(error, "NNTC descriptor: dequantise.lo/hi must have at least channels_used entries");
        }
        for (std::size_t c = 0; c < dst.channelsUsed; ++c) {
            if (!read_float(&lo->array()[c], dst.lo[c]) || !read_float(&hi->array()[c], dst.hi[c]) ||
                !std::isfinite(static_cast<double>(dst.hi[c]) - dst.lo[c]) ||
                std::abs(dst.lo[c]) > 1e30F || std::abs(dst.hi[c]) > 1e30F) {
                return fail(error, "NNTC descriptor: non-finite dequantise range");
            }
        }
    }

    const JsonVal* decoder = root.find("decoder");
    if (decoder == nullptr || !decoder->is_object()) {
        return fail(error, "NNTC descriptor: missing 'decoder' object");
    }
    if (const auto* type = decoder->find("type"); type == nullptr || !type->is_string() || type->string() != "bilinear") {
        return fail(error, "NNTC descriptor: decoder.type must be 'bilinear'");
    }
    if (const auto* hidden = decoder->find("hidden"); hidden != nullptr && (!hidden->is_array() || !hidden->array().empty())) {
        return fail(error, "NNTC descriptor: decoder.hidden must be empty");
    }
    if (const auto* outputMode = decoder->find("output"); outputMode == nullptr || !outputMode->is_string() || outputMode->string() != "identity") {
        return fail(error, "NNTC descriptor: decoder.output must be 'identity'");
    }
    const auto* terms = decoder->find("terms");
    if (terms == nullptr || !terms->is_string() || !parse_terms(terms->string(), desc.termsMask, error)) {
        if (error != nullptr && error->empty()) *error = "NNTC descriptor: missing decoder.terms";
        return false;
    }

    desc.c0 = desc.levels[0].channelsUsed;
    desc.c1 = desc.levels[1].channelsUsed;
    std::uint32_t declC0 = desc.c0, declC1 = desc.c1;
    if (read_uint(decoder->find("C0"), declC0) && declC0 != desc.c0) {
        return fail(error, "NNTC descriptor: decoder.C0 disagrees with level 0 channels_used");
    }
    if (read_uint(decoder->find("C1"), declC1) && declC1 != desc.c1) {
        return fail(error, "NNTC descriptor: decoder.C1 disagrees with level 1 channels_used");
    }

    const std::uint32_t expectedNin = desc.c1 + desc.c0 + desc.c0 * desc.c1;
    if (!read_uint(decoder->find("nin"), desc.nin) || desc.nin != expectedNin || desc.nin > kNntcMaxInputs) {
        return fail(error, "NNTC descriptor: decoder.nin does not match bilinear terms");
    }
    if (!read_uint(decoder->find("nout"), desc.nout) || desc.nout != desc.texturesOut * 3U || desc.nout > kNntcMaxOutputs) {
        return fail(error, "NNTC descriptor: decoder.nout must equal 3 * textures_out (<= 18)");
    }

    const JsonVal* layers = decoder->find("layers");
    if (layers == nullptr || !layers->is_array() || layers->array().size() != 1U || !layers->array()[0].is_object()) {
        return fail(error, "NNTC descriptor: decoder.layers must contain exactly 1 layer");
    }
    const JsonVal& layer = layers->array()[0];
    std::uint32_t rows = 0U, cols = 0U;
    if (!read_uint(layer.find("rows"), rows) || !read_uint(layer.find("cols"), cols) ||
        rows != desc.nout || cols != desc.nin) {
        return fail(error, "NNTC descriptor: layer rows/cols do not match nout/nin");
    }
    const JsonVal* weights = layer.find("weights");
    const JsonVal* bias = layer.find("bias");
    const std::size_t expectedWeights = static_cast<std::size_t>(desc.nout) * static_cast<std::size_t>(desc.nin);
    if (weights == nullptr || !weights->is_array() || weights->array().size() != expectedWeights) {
        return fail(error, "NNTC descriptor: layer.weights count does not match rows * cols");
    }
    if (bias == nullptr || !bias->is_array() || bias->array().size() != desc.nout) {
        return fail(error, "NNTC descriptor: layer.bias count does not match rows");
    }

    desc.weights.resize(expectedWeights);
    for (std::size_t i = 0; i < expectedWeights; ++i) {
        if (!read_float(&weights->array()[i], desc.weights[i])) {
            return fail(error, "NNTC descriptor: non-finite weight value");
        }
    }
    desc.bias.resize(desc.nout);
    for (std::size_t r = 0; r < desc.nout; ++r) {
        if (!read_float(&bias->array()[r], desc.bias[r])) {
            return fail(error, "NNTC descriptor: non-finite bias value");
        }
    }

    out = std::move(desc);
    return true;
}

bool load_nntc_descriptor(const std::filesystem::path& path, NntcMaterialDescriptor& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return fail(error, "NNTC descriptor: failed to open '" + path.string() + "'");
    std::ostringstream ss;
    ss << file.rdbuf();
    NntcMaterialDescriptor parsed;
    if (!parse_nntc_descriptor(ss.str(), parsed, error)) return false;
    const std::filesystem::path baseDir = path.parent_path();
    for (auto& level : parsed.levels) {
        for (auto& f : level.files) {
            std::filesystem::path fp(f.file);
            if (fp.is_relative() && !baseDir.empty()) {
                f.file = (baseDir / fp).string();
            }
        }
    }
    out = std::move(parsed);
    return true;
}

bool load_nntc_material_bundle(const std::filesystem::path& descriptorPath,
                               NntcMaterialBundle& out,
                               std::string* error) {
    NntcMaterialBundle bundle;
    if (!load_nntc_descriptor(descriptorPath, bundle.descriptor, error)) return false;
    bundle.gpuConstants = pack_nntc_gpu_constants(bundle.descriptor, 0U);
    bundle.level0Textures.reserve(bundle.descriptor.levels[0].files.size());
    for (const auto& f : bundle.descriptor.levels[0].files) {
        CompressedTextureAsset tex;
        if (!load_compressed_texture(f.file, tex, error)) return false;
        bundle.level0Textures.push_back(std::move(tex));
    }
    if (bundle.descriptor.levels[1].files.empty()) {
        return fail(error, "NNTC bundle: level 1 has no latent texture file");
    }
    if (!load_compressed_texture(bundle.descriptor.levels[1].files[0].file, bundle.level1Texture, error)) {
        return false;
    }
    out = std::move(bundle);
    return true;
}

NntcGpuConstants pack_nntc_gpu_constants(const NntcMaterialDescriptor& desc,
                                         std::uint32_t defaultTextureIndex) noexcept {
    NntcGpuConstants c{};
    c.lo0 = desc.levels[0].lo;
    c.hi0 = desc.levels[0].hi;
    c.lo1 = desc.levels[1].lo;
    c.hi1 = desc.levels[1].hi;
    c.dims = {
        static_cast<std::int32_t>(desc.c0),
        static_cast<std::int32_t>(desc.c1),
        static_cast<std::int32_t>(desc.nin),
        static_cast<std::int32_t>(desc.nout),
    };
    const std::int32_t lat0Mode = desc.levels[0].files.size() == 2U
        ? 2
        : (desc.levels[0].blockCompressed ? 1 : 0);
    c.sel = {
        static_cast<std::int32_t>(desc.termsMask),
        static_cast<std::int32_t>(defaultTextureIndex),
        lat0Mode,
        0,
    };
    for (std::size_t r = 0; r < desc.nout && r < kNntcMaxOutputs && r < desc.bias.size(); ++r) {
        c.bias[r / 4U][r % 4U] = desc.bias[r];
        for (std::size_t col = 0; col < desc.nin && col < kNntcMaxInputs; ++col) {
            const std::size_t widx = r * static_cast<std::size_t>(desc.nin) + col;
            if (widx < desc.weights.size())
                c.weights[r * 6U + col / 4U][col % 4U] = desc.weights[widx];
        }
    }
    return c;
}

std::size_t build_nntc_features(const NntcMaterialDescriptor& desc,
                                const std::array<float, kNntcMaxChannels>& z0,
                                const std::array<float, kNntcMaxChannels>& z1,
                                std::span<float> phi) noexcept {
    const std::size_t c0 = std::min<std::size_t>(desc.c0, kNntcMaxChannels);
    const std::size_t c1 = std::min<std::size_t>(desc.c1, kNntcMaxChannels);
    std::size_t k = 0;
    if ((desc.termsMask & kNntcTermA) != 0U) {
        for (std::size_t j = 0; j < c1 && k < phi.size(); ++j) phi[k++] = z1[j];
    }
    if ((desc.termsMask & kNntcTermB) != 0U) {
        for (std::size_t i = 0; i < c0 && k < phi.size(); ++i) phi[k++] = z0[i];
    }
    if ((desc.termsMask & kNntcTermSC) != 0U) {
        for (std::size_t i = 0; i < c0; ++i) {
            for (std::size_t j = 0; j < c1 && k < phi.size(); ++j) {
                phi[k++] = z0[i] * z1[j];
            }
        }
    }
    return k;
}

bool evaluate_nntc_pixel(const NntcMaterialDescriptor& desc,
                         const std::array<float, kNntcMaxChannels>& lat0Sample,
                         const std::array<float, kNntcMaxChannels>& lat1Sample,
                         std::span<float> outValues,
                         bool renormalizeNormals,
                         std::string* error) {
    if (desc.c0 > kNntcMaxChannels || desc.c1 > kNntcMaxChannels ||
        desc.nin > kNntcMaxInputs || desc.nout > kNntcMaxOutputs ||
        desc.bias.size() < desc.nout ||
        desc.weights.size() < static_cast<std::size_t>(desc.nout) * desc.nin) {
        return fail(error, "NNTC decode: inconsistent descriptor dimensions");
    }
    if (outValues.size() < desc.nout) {
        return fail(error, "NNTC decode: output buffer smaller than decoder.nout");
    }
    for (std::size_t i = 0; i < desc.c0; ++i) {
        if (!std::isfinite(lat0Sample[i])) return fail(error, "NNTC decode: non-finite level-0 sample");
    }
    for (std::size_t j = 0; j < desc.c1; ++j) {
        if (!std::isfinite(lat1Sample[j])) return fail(error, "NNTC decode: non-finite level-1 sample");
    }
    std::array<float, kNntcMaxChannels> z0{};
    std::array<float, kNntcMaxChannels> z1{};
    for (std::size_t i = 0; i < desc.c0; ++i) {
        z0[i] = desc.levels[0].lo[i] + lat0Sample[i] * (desc.levels[0].hi[i] - desc.levels[0].lo[i]);
    }
    for (std::size_t j = 0; j < desc.c1; ++j) {
        z1[j] = desc.levels[1].lo[j] + lat1Sample[j] * (desc.levels[1].hi[j] - desc.levels[1].lo[j]);
    }
    std::array<float, kNntcMaxInputs> phi{};
    const std::size_t written = build_nntc_features(desc, z0, z1, phi);
    if (written != desc.nin) {
        return fail(error, "NNTC decode: feature count mismatch");
    }
    std::array<float, kNntcMaxOutputs> decoded{};
    for (std::size_t r = 0; r < desc.nout; ++r) {
        double acc = desc.bias[r];
        const std::size_t row = r * desc.nin;
        for (std::size_t c = 0; c < desc.nin; ++c) {
            acc += static_cast<double>(desc.weights[row + c]) * phi[c];
        }
        if (!std::isfinite(acc)) return fail(error, "NNTC decode: non-finite output");
        decoded[r] = static_cast<float>(std::clamp(acc, 0.0, 1.0));
    }
    for (std::size_t r = 0; r < desc.nout; ++r) outValues[r] = decoded[r];
    if (renormalizeNormals) {
        for (std::size_t t = 0; t < desc.texturesOut && t * 3U + 2U < desc.nout; ++t) {
            if (t >= desc.inputs.size() || !desc.inputs[t].normalMap) continue;
            float nx = outValues[t * 3U + 0U] * 2.0F - 1.0F;
            float ny = outValues[t * 3U + 1U] * 2.0F - 1.0F;
            float nz = outValues[t * 3U + 2U] * 2.0F - 1.0F;
            const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len > 0.5F && nz > 0.0F) {
                outValues[t * 3U + 0U] = std::clamp((nx / len) * 0.5F + 0.5F, 0.0F, 1.0F);
                outValues[t * 3U + 1U] = std::clamp((ny / len) * 0.5F + 0.5F, 0.0F, 1.0F);
                outValues[t * 3U + 2U] = std::clamp((nz / len) * 0.5F + 0.5F, 0.0F, 1.0F);
            }
        }
    }
    return true;
}

} // namespace dve
