#include "dve/rigged_model.hpp"
#include "dve/job_system.hpp"

#include <algorithm>
#include <limits>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>
#include <stdexcept>
#include <utility>

namespace dve {
namespace {

constexpr std::array<char, 8> kMagic{'D', 'V', 'E', 'R', 'I', 'G', '\0', '\1'};
constexpr std::uint32_t kVersion = 1U;
constexpr std::size_t kHeaderBytes = 8U + 4U + 8U;
constexpr std::uint32_t kMaximumClips = 4096U;
constexpr std::uint32_t kMaximumParts = 4096U;
constexpr std::uint32_t kMaximumKeys = 1000000U;
constexpr std::uint32_t kMaximumString = 1024U;
constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

bool finite(float v) noexcept { return std::isfinite(v); }
bool finite(Float3 v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z); }
bool finite(Quaternion v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z) && finite(v.w); }
bool finite(const AffineTransform& v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z) && finite(v.origin); }

Float3 cross(Float3 a, Float3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Float3 mix(Float3 a, Float3 b, float t) noexcept { return add(a, multiply(subtract(b, a), t)); }

Quaternion mix(Quaternion a, Quaternion b, float t) noexcept {
    return interpolate_rigid_transform({{}, a}, {{}, b}, t).rotation;
}

std::uint64_t hash_bytes(std::uint64_t hash, const void* data, std::size_t size) noexcept {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) { hash ^= bytes[i]; hash *= kFnvPrime; }
    return hash;
}
template <typename T> void hash_value(std::uint64_t& hash, const T& value) noexcept { hash = hash_bytes(hash, &value, sizeof(T)); }

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

template <typename Key, typename Value>
Value sample(const std::vector<Key>& keys, float time) noexcept {
    if (time <= keys.front().timeSeconds) return keys.front().value;
    if (time >= keys.back().timeSeconds) return keys.back().value;
    const auto upper = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const Key& k) { return t < k.timeSeconds; });
    const Key& b = *upper;
    const Key& a = *(upper - 1);
    return mix(a.value, b.value, (time - a.timeSeconds) / (b.timeSeconds - a.timeSeconds));
}

// a moves every channel that b moves, so b is invisible under it.
bool covers(const RiggedClip& a, const RiggedClip& b) noexcept {
    for (const BoneAnimationTrack& track : b.clip.tracks) {
        const auto it = std::find_if(a.clip.tracks.begin(), a.clip.tracks.end(), [&](const auto& t) { return t.bone == track.bone; });
        if (it == a.clip.tracks.end() || (it->translations.empty() && !track.translations.empty()) ||
            (it->rotations.empty() && !track.rotations.empty())) return false;
    }
    return std::all_of(b.scales.begin(), b.scales.end(), [&](const BoneScaleTrack& track) {
        return std::any_of(a.scales.begin(), a.scales.end(), [&](const auto& t) { return t.bone == track.bone; });
    });
}

void update_bounds(CookedPolygonAsset& mesh) noexcept {
    if (mesh.vertices.empty()) return;
    Float3 low = mesh.vertices.front().position, high = low;
    for (const PolygonVertex& v : mesh.vertices) {
        low = {std::min(low.x, v.position.x), std::min(low.y, v.position.y), std::min(low.z, v.position.z)};
        high = {std::max(high.x, v.position.x), std::max(high.y, v.position.y), std::max(high.z, v.position.z)};
    }
    mesh.bounds = {low, high};
}

// Cofactors: transform normals the way the inverse transpose does, up to a positive factor.
struct NormalTransform {
    Float3 x, y, z;
    explicit NormalTransform(const AffineTransform& a) noexcept
        : x(cross(a.y, a.z)), y(cross(a.z, a.x)), z(cross(a.x, a.y)) {
        if (affine_determinant(a) < 0.0F) { x = multiply(x, -1.0F); y = multiply(y, -1.0F); z = multiply(z, -1.0F); }
    }
    [[nodiscard]] Float3 operator()(Float3 n) const noexcept {
        return add(add(multiply(x, n.x), multiply(y, n.y)), multiply(z, n.z));
    }
};

PolygonVertex transform_vertex(PolygonVertex v, const AffineTransform& a, const NormalTransform& normals, bool mirrored) noexcept {
    v.position = affine_point(a, v.position);
    v.normal = normalize(normals(v.normal));
    const Float3 t = normalize(affine_vector(a, {v.tangent.x, v.tangent.y, v.tangent.z}));
    v.tangent = {t.x, t.y, t.z, mirrored ? -v.tangent.w : v.tangent.w};
    return v;
}

void transform_mesh(const CookedPolygonAsset& source, const AffineTransform& a, CookedPolygonAsset& output) {
    const NormalTransform normals(a);
    const bool mirrored = affine_determinant(a) < 0.0F;
    output.vertices.resize(source.vertices.size());
    std::transform(source.vertices.begin(), source.vertices.end(), output.vertices.begin(),
                   [&](const PolygonVertex& v) { return transform_vertex(v, a, normals, mirrored); });
    output.indices = source.indices;
    if (mirrored)
        for (std::size_t i = 0; i + 2U < output.indices.size(); i += 3U) std::swap(output.indices[i + 1U], output.indices[i + 2U]);
    update_bounds(output);
    if (mirrored) { output.deformation = 0U; output.contentHash = polygon_asset_content_hash(output); } // other faces than the source
    else mark_polygon_asset_bent(source, output);
}

void skin_mesh(const RiggedSkin& skin, std::span<const AffineTransform> pose, CookedPolygonAsset& output) {
    std::vector<AffineTransform> joints;
    std::vector<NormalTransform> normals;
    for (const RiggedSkinJoint& joint : skin.joints) {
        joints.push_back(compose_affine(pose[joint.bone], joint.inverseBind));
        normals.emplace_back(joints.back());
    }
    output.vertices.resize(skin.mesh.vertices.size());
    const auto bend = [&](std::size_t i) {
        const PolygonVertex& in = skin.mesh.vertices[i];
        const RiggedSkinInfluence& influence = skin.influences[i];
        PolygonVertex out = in;
        out.position = {}; out.normal = {};
        Float3 tangent{};
        for (std::size_t k = 0; k < kMaximumSkinInfluences; ++k) {
            const float w = influence.weights[k];
            if (!(w > 0.0F)) continue;
            const AffineTransform& joint = joints[influence.joints[k]];
            out.position = add(out.position, multiply(affine_point(joint, in.position), w));
            out.normal = add(out.normal, multiply(normalize(normals[influence.joints[k]](in.normal)), w));
            tangent = add(tangent, multiply(affine_vector(joint, {in.tangent.x, in.tangent.y, in.tangent.z}), w));
        }
        out.normal = normalize(out.normal);
        tangent = normalize(tangent);
        out.tangent = {tangent.x, tangent.y, tangent.z, in.tangent.w};
        output.vertices[i] = out;
    };
    // Every corner by itself, so the result does not depend on who does it. A small mesh is quicker done than handed out.
    constexpr std::size_t kBlock = 1024U;
    const std::size_t count = skin.mesh.vertices.size();
    const auto block = [&](std::size_t b) { for (std::size_t i = b * kBlock, end = std::min(count, i + kBlock); i < end; ++i) bend(i); };
    if (count < 4U * kBlock) for (std::size_t b = 0; b * kBlock < count; ++b) block(b);
    else { static JobSystem jobs; jobs.parallel_for((count + kBlock - 1U) / kBlock, block); }
    update_bounds(output);
}

bool near_equal(Float3 a, Float3 b) noexcept { return length_squared(subtract(a, b)) <= 1.0e-12F; }
bool near_equal(const AffineTransform& a, const AffineTransform& b) noexcept {
    return near_equal(a.x, b.x) && near_equal(a.y, b.y) && near_equal(a.z, b.z) && near_equal(a.origin, b.origin);
}

class Writer {
public:
    template <typename T> void integer(T value) {
        for (std::size_t i = 0; i < sizeof(T); ++i) data.push_back(static_cast<std::byte>((static_cast<std::uint64_t>(value) >> (8U * i)) & 0xFFU));
    }
    void u16(std::uint16_t v) { integer(v); }
    void u32(std::uint32_t v) { integer(v); }
    void u64(std::uint64_t v) { integer(v); }
    void f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
    void float3(Float3 v) { f32(v.x); f32(v.y); f32(v.z); }
    void quaternion(Quaternion v) { f32(v.x); f32(v.y); f32(v.z); f32(v.w); }
    void string(std::string_view s) {
        if (s.size() > kMaximumString) throw std::runtime_error("a rigged model name is too long");
        u32(static_cast<std::uint32_t>(s.size()));
        for (const char c : s) data.push_back(static_cast<std::byte>(c));
    }
    void mesh(const CookedPolygonAsset& mesh) {
        std::string error;
        const auto bytes = encode_dmesh(mesh, &error);
        if (!bytes) throw std::runtime_error("rigged model mesh: " + error);
        u64(bytes->size());
        data.insert(data.end(), bytes->begin(), bytes->end());
    }
    std::vector<std::byte> data;
};

class Reader {
public:
    explicit Reader(std::span<const std::byte> bytes) : data_(bytes) {}
    void require(std::uint64_t n) const { if (n > data_.size() - at_) throw std::runtime_error("truncated DVERIG file"); }
    [[nodiscard]] std::uint64_t integer(std::size_t size) {
        require(size);
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < size; ++i) v |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(data_[at_ + i])) << (8U * i);
        at_ += size;
        return v;
    }
    std::uint16_t u16() { return static_cast<std::uint16_t>(integer(2)); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(integer(4)); }
    std::uint64_t u64() { return integer(8); }
    float f32() {
        const float v = std::bit_cast<float>(u32());
        if (!finite(v)) throw std::runtime_error("DVERIG contains a non-finite number");
        return v;
    }
    Float3 float3() { Float3 v; v.x = f32(); v.y = f32(); v.z = f32(); return v; }
    Quaternion quaternion() { Quaternion v; v.x = f32(); v.y = f32(); v.z = f32(); v.w = f32(); return v; }
    // A count of records that each take at least `recordBytes`, so a bad count cannot ask for huge memory.
    std::uint32_t count(std::uint32_t maximum, std::size_t recordBytes, const char* what) {
        const std::uint32_t n = u32();
        if (n > maximum) throw std::runtime_error(std::string("DVERIG has too many ") + what);
        require(static_cast<std::uint64_t>(n) * recordBytes);
        return n;
    }
    std::string string() {
        const std::uint32_t n = count(kMaximumString, 1U, "characters in a name");
        std::string s(reinterpret_cast<const char*>(data_.data() + at_), n);
        at_ += n;
        return s;
    }
    CookedPolygonAsset mesh() {
        const std::uint64_t size = u64();
        require(size);
        PolygonAssetReadResult result = read_dmesh(data_.subspan(at_, static_cast<std::size_t>(size)));
        if (!result) throw std::runtime_error("DVERIG mesh: " + result.error);
        at_ += static_cast<std::size_t>(size);
        return std::move(result.asset);
    }
    [[nodiscard]] bool finished() const noexcept { return at_ == data_.size(); }
private:
    std::span<const std::byte> data_;
    std::size_t at_{};
};

void write_affine(Writer& w, const AffineTransform& a) { w.float3(a.x); w.float3(a.y); w.float3(a.z); w.float3(a.origin); }
AffineTransform read_affine(Reader& r) { AffineTransform a; a.x = r.float3(); a.y = r.float3(); a.z = r.float3(); a.origin = r.float3(); return a; }

std::vector<std::byte> encode_body(const RiggedModelAsset& asset) {
    Writer w;
    w.string(asset.skeleton.name);
    w.u32(static_cast<std::uint32_t>(asset.skeleton.bones.size()));
    for (std::size_t i = 0; i < asset.skeleton.bones.size(); ++i) {
        const SkeletonBone& bone = asset.skeleton.bones[i];
        w.string(bone.name);
        w.u32(static_cast<std::uint32_t>(bone.parent + 1));
        w.float3(bone.bindLocal.position); w.quaternion(bone.bindLocal.rotation); w.float3(asset.bindScales[i]);
    }
    w.u32(static_cast<std::uint32_t>(asset.skeleton.sockets.size()));
    for (const SkeletalSocket& socket : asset.skeleton.sockets) {
        w.string(socket.name); w.u16(socket.bone);
        w.float3(socket.localTransform.position); w.quaternion(socket.localTransform.rotation);
    }
    w.u32(static_cast<std::uint32_t>(asset.clips.size()));
    for (const RiggedClip& rigged : asset.clips) {
        const AnimationClipAsset& clip = rigged.clip;
        w.string(clip.name); w.f32(clip.durationSeconds); w.u32(clip.looping ? 1U : 0U);
        w.u32(static_cast<std::uint32_t>(clip.tracks.size()));
        for (const BoneAnimationTrack& track : clip.tracks) {
            w.u16(track.bone);
            w.u32(static_cast<std::uint32_t>(track.translations.size()));
            for (const TranslationKey& key : track.translations) { w.f32(key.timeSeconds); w.float3(key.value); }
            w.u32(static_cast<std::uint32_t>(track.rotations.size()));
            for (const RotationKey& key : track.rotations) { w.f32(key.timeSeconds); w.quaternion(key.value); }
        }
        w.u32(static_cast<std::uint32_t>(rigged.scales.size()));
        for (const BoneScaleTrack& track : rigged.scales) {
            w.u16(track.bone);
            w.u32(static_cast<std::uint32_t>(track.keys.size()));
            for (const ScaleKey& key : track.keys) { w.f32(key.timeSeconds); w.float3(key.value); }
        }
        w.u32(static_cast<std::uint32_t>(clip.events.size()));
        for (const AnimationEventKey& event : clip.events) { w.f32(event.timeSeconds); w.string(event.name); }
    }
    w.u32(static_cast<std::uint32_t>(asset.parts.size()));
    for (const RiggedPart& part : asset.parts) { w.string(part.name); w.u16(part.bone); w.mesh(part.mesh); }
    w.u32(asset.skin ? 1U : 0U);
    if (asset.skin) {
        w.mesh(asset.skin->mesh);
        w.u32(static_cast<std::uint32_t>(asset.skin->joints.size()));
        for (const RiggedSkinJoint& joint : asset.skin->joints) { w.u16(joint.bone); write_affine(w, joint.inverseBind); }
        for (const RiggedSkinInfluence& influence : asset.skin->influences) {
            for (const std::uint16_t joint : influence.joints) w.u16(joint);
            for (const float weight : influence.weights) w.f32(weight);
        }
    }
    return std::move(w.data);
}

} // namespace

AffineTransform make_affine(const RigidTransform& rigid, Float3 scale) noexcept {
    const Quaternion q = normalize(rigid.rotation);
    return {rotate(q, {scale.x, 0.0F, 0.0F}), rotate(q, {0.0F, scale.y, 0.0F}), rotate(q, {0.0F, 0.0F, scale.z}), rigid.position};
}

Float3 affine_vector(const AffineTransform& a, Float3 v) noexcept {
    return add(add(multiply(a.x, v.x), multiply(a.y, v.y)), multiply(a.z, v.z));
}
Float3 affine_point(const AffineTransform& a, Float3 p) noexcept { return add(affine_vector(a, p), a.origin); }
float affine_determinant(const AffineTransform& a) noexcept { return dot(a.x, cross(a.y, a.z)); }

AffineTransform compose_affine(const AffineTransform& parent, const AffineTransform& local) noexcept {
    return {affine_vector(parent, local.x), affine_vector(parent, local.y), affine_vector(parent, local.z),
            affine_point(parent, local.origin)};
}

std::optional<AffineTransform> inverse_affine(const AffineTransform& a) noexcept {
    const float determinant = affine_determinant(a);
    const float size = length(a.x) * length(a.y) * length(a.z);
    if (!finite(a) || !(std::abs(determinant) > size * 1.0e-7F) || !(size > 0.0F)) return std::nullopt;
    const float s = 1.0F / determinant;
    const Float3 r0 = multiply(cross(a.y, a.z), s), r1 = multiply(cross(a.z, a.x), s), r2 = multiply(cross(a.x, a.y), s);
    AffineTransform out{{r0.x, r1.x, r2.x}, {r0.y, r1.y, r2.y}, {r0.z, r1.z, r2.z}, {}};
    out.origin = multiply(affine_vector(out, a.origin), -1.0F);
    if (!finite(out)) return std::nullopt;
    return out;
}

RigidTransform affine_rigid_part(const AffineTransform& a) noexcept {
    const Float3 x = normalize(a.x);
    const Float3 y = normalize(subtract(a.y, multiply(x, dot(x, a.y))));
    if (!(length_squared(x) > 0.5F) || !(length_squared(y) > 0.5F)) return {a.origin, {}};
    const Float3 z = cross(x, y);
    // Rotation matrix with columns x, y, z to a quaternion (largest component first).
    Quaternion q;
    const float trace = x.x + y.y + z.z;
    if (trace > 0.0F) {
        const float s = std::sqrt(trace + 1.0F) * 2.0F;
        q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25F * s};
    } else if (x.x > y.y && x.x > z.z) {
        const float s = std::sqrt(1.0F + x.x - y.y - z.z) * 2.0F;
        q = {0.25F * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (y.y > z.z) {
        const float s = std::sqrt(1.0F + y.y - x.x - z.z) * 2.0F;
        q = {(y.x + x.y) / s, 0.25F * s, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        const float s = std::sqrt(1.0F + z.z - x.x - y.y) * 2.0F;
        q = {(z.x + x.z) / s, (z.y + y.z) / s, 0.25F * s, (x.y - y.x) / s};
    }
    return make_rigid_transform(a.origin, normalize(q));
}

bool affine_is_rigid(const AffineTransform& a, float tolerance) noexcept {
    return std::abs(length_squared(a.x) - 1.0F) <= 2.0F * tolerance && std::abs(length_squared(a.y) - 1.0F) <= 2.0F * tolerance &&
           std::abs(length_squared(a.z) - 1.0F) <= 2.0F * tolerance && std::abs(dot(a.x, a.y)) <= tolerance &&
           std::abs(dot(a.y, a.z)) <= tolerance && std::abs(dot(a.z, a.x)) <= tolerance && affine_determinant(a) > 0.0F;
}

std::optional<BoneIndex> find_bone(const SkeletonAsset& skeleton, std::string_view name) noexcept {
    for (std::size_t i = 0; i < skeleton.bones.size(); ++i)
        if (skeleton.bones[i].name == name) return static_cast<BoneIndex>(i);
    return std::nullopt;
}

std::vector<AffineTransform> rigged_rest_pose(const RiggedModelAsset& asset) {
    std::vector<AffineTransform> pose(asset.skeleton.bones.size());
    for (std::size_t i = 0; i < pose.size(); ++i) {
        const SkeletonBone& bone = asset.skeleton.bones[i];
        const AffineTransform local = make_affine(bone.bindLocal, asset.bindScales[i]);
        pose[i] = bone.parent < 0 ? local : compose_affine(pose[static_cast<std::size_t>(bone.parent)], local);
    }
    return pose;
}

AnimationValidationResult validate_rigged_model(const RiggedModelAsset& asset) {
    const auto invalid = [](std::string message) { return AnimationValidationResult{false, std::move(message)}; };
    if (const auto skeleton = validate_skeleton(asset.skeleton); !skeleton) return skeleton;
    const std::size_t bones = asset.skeleton.bones.size();
    if (asset.bindScales.size() != bones) return invalid("rigged model needs one bind scale per bone");
    for (const Float3 scale : asset.bindScales) if (!finite(scale)) return invalid("rigged model bind scale is not finite");
    const auto rest = rigged_rest_pose(asset);
    for (std::size_t i = 0; i < bones; ++i)
        if (!inverse_affine(rest[i])) return invalid("bone '" + asset.skeleton.bones[i].name + "' has a zero scale in the rest pose");
    if (asset.clips.size() > kMaximumClips) return invalid("rigged model has too many clips");
    std::set<std::string_view> names;
    for (const RiggedClip& rigged : asset.clips) {
        if (const auto clip = validate_animation_clip(rigged.clip, &asset.skeleton); !clip)
            return invalid("clip '" + rigged.clip.name + "': " + clip.message);
        if (!names.insert(rigged.clip.name).second) return invalid("clip name '" + rigged.clip.name + "' is used twice");
        std::set<BoneIndex> scaled;
        for (const BoneScaleTrack& track : rigged.scales) {
            if (track.bone >= bones || track.keys.empty() || track.keys.size() > kMaximumKeys || !scaled.insert(track.bone).second)
                return invalid("clip '" + rigged.clip.name + "' has an invalid scale track");
            float previous = -1.0F;
            for (const ScaleKey& key : track.keys) {
                if (!finite(key.timeSeconds) || key.timeSeconds < 0.0F || key.timeSeconds <= previous ||
                    key.timeSeconds > rigged.clip.durationSeconds || !finite(key.value))
                    return invalid("clip '" + rigged.clip.name + "' has invalid or unordered scale keys");
                previous = key.timeSeconds;
            }
        }
    }
    if (asset.parts.size() > kMaximumParts) return invalid("rigged model has too many parts");
    if (asset.parts.empty() && !asset.skin) return invalid("rigged model has no geometry");
    for (const RiggedPart& part : asset.parts) {
        if (part.bone >= bones) return invalid("part '" + part.name + "' follows an unknown bone");
        if (const auto mesh = validate_polygon_asset(part.mesh); !mesh) return invalid("part '" + part.name + "': " + mesh.message);
    }
    if (asset.skin) {
        const RiggedSkin& skin = *asset.skin;
        if (const auto mesh = validate_polygon_asset(skin.mesh); !mesh) return invalid("skin: " + mesh.message);
        if (skin.joints.empty() || skin.joints.size() > 65535U || skin.influences.size() != skin.mesh.vertices.size())
            return invalid("skin joints or influences do not match its mesh");
        for (const RiggedSkinJoint& joint : skin.joints)
            if (joint.bone >= bones || !finite(joint.inverseBind)) return invalid("skin joint is invalid");
        for (const RiggedSkinInfluence& influence : skin.influences) {
            float sum = 0.0F;
            for (std::size_t k = 0; k < kMaximumSkinInfluences; ++k) {
                if (!finite(influence.weights[k]) || influence.weights[k] < 0.0F || influence.joints[k] >= skin.joints.size())
                    return invalid("skin influence is invalid");
                sum += influence.weights[k];
            }
            if (std::abs(sum - 1.0F) > 1.0e-3F) return invalid("skin weights of a vertex do not add up to 1");
        }
    }
    return {true, {}};
}

std::uint64_t rigged_model_content_hash(const RiggedModelAsset& asset) {
    if (!validate_rigged_model(asset)) return 0U;
    try { const std::vector<std::byte> body = encode_body(asset); return hash_bytes(kFnvOffset, body.data(), body.size()); }
    catch (const std::exception&) { return 0U; }
}

std::optional<std::vector<std::byte>> encode_dverig(const RiggedModelAsset& asset, std::string* error) {
    if (const auto valid = validate_rigged_model(asset); !valid) { fail(error, valid.message); return std::nullopt; }
    try {
        const std::vector<std::byte> body = encode_body(asset);
        Writer w;
        w.data.reserve(kHeaderBytes + body.size());
        for (const char c : kMagic) w.data.push_back(static_cast<std::byte>(c));
        w.u32(kVersion);
        w.u64(hash_bytes(kFnvOffset, body.data(), body.size()));
        w.data.insert(w.data.end(), body.begin(), body.end());
        return std::move(w.data);
    } catch (const std::exception& e) { fail(error, e.what()); return std::nullopt; }
}

bool write_dverig(const std::filesystem::path& path, const RiggedModelAsset& asset, std::string* error) {
    const auto bytes = encode_dverig(asset, error);
    if (!bytes) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return fail(error, "unable to create DVERIG file");
    out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    out.flush();
    return out ? true : fail(error, "unable to write DVERIG file");
}

RiggedModelReadResult read_dverig(std::span<const std::byte> bytes, std::uint64_t maximumBytes) {
    RiggedModelReadResult result;
    try {
        if (bytes.size() > maximumBytes) throw std::runtime_error("DVERIG exceeds the size limit");
        if (bytes.size() < kHeaderBytes || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0)
            throw std::runtime_error("not a DVERIG file");
        Reader header(bytes.subspan(kMagic.size(), kHeaderBytes - kMagic.size()));
        if (header.u32() != kVersion) throw std::runtime_error("unsupported DVERIG version");
        const std::uint64_t hash = header.u64();
        const auto body = bytes.subspan(kHeaderBytes);
        if (hash_bytes(kFnvOffset, body.data(), body.size()) != hash) throw std::runtime_error("DVERIG content hash does not match");
        Reader r(body);
        RiggedModelAsset& asset = result.asset;
        asset.contentHash = hash;
        asset.skeleton.name = r.string();
        const std::uint32_t bones = r.count(static_cast<std::uint32_t>(kMaximumSkeletonBones), 48U, "bones");
        for (std::uint32_t i = 0; i < bones; ++i) {
            SkeletonBone bone;
            bone.name = r.string();
            const std::uint32_t parent = r.u32();
            if (parent > i) throw std::runtime_error("DVERIG bones are out of order");
            bone.parent = static_cast<std::int32_t>(parent) - 1;
            bone.bindLocal.position = r.float3(); bone.bindLocal.rotation = r.quaternion();
            asset.bindScales.push_back(r.float3());
            asset.skeleton.bones.push_back(std::move(bone));
        }
        const std::uint32_t sockets = r.count(4096U, 34U, "sockets");
        for (std::uint32_t i = 0; i < sockets; ++i) {
            SkeletalSocket socket;
            socket.name = r.string(); socket.bone = r.u16();
            socket.localTransform.position = r.float3(); socket.localTransform.rotation = r.quaternion();
            asset.skeleton.sockets.push_back(std::move(socket));
        }
        const std::uint32_t clips = r.count(kMaximumClips, 24U, "clips");
        for (std::uint32_t i = 0; i < clips; ++i) {
            RiggedClip rigged;
            rigged.clip.name = r.string(); rigged.clip.durationSeconds = r.f32(); rigged.clip.looping = r.u32() != 0U;
            const std::uint32_t tracks = r.count(static_cast<std::uint32_t>(kMaximumSkeletonBones), 10U, "tracks");
            for (std::uint32_t t = 0; t < tracks; ++t) {
                BoneAnimationTrack track;
                track.bone = r.u16();
                track.translations.resize(r.count(kMaximumKeys, 16U, "keys"));
                for (TranslationKey& key : track.translations) { key.timeSeconds = r.f32(); key.value = r.float3(); }
                track.rotations.resize(r.count(kMaximumKeys, 20U, "keys"));
                for (RotationKey& key : track.rotations) { key.timeSeconds = r.f32(); key.value = r.quaternion(); }
                rigged.clip.tracks.push_back(std::move(track));
            }
            const std::uint32_t scales = r.count(static_cast<std::uint32_t>(kMaximumSkeletonBones), 6U, "scale tracks");
            for (std::uint32_t t = 0; t < scales; ++t) {
                BoneScaleTrack track;
                track.bone = r.u16();
                track.keys.resize(r.count(kMaximumKeys, 16U, "keys"));
                for (ScaleKey& key : track.keys) { key.timeSeconds = r.f32(); key.value = r.float3(); }
                rigged.scales.push_back(std::move(track));
            }
            rigged.clip.events.resize(r.count(kMaximumKeys, 8U, "events"));
            for (AnimationEventKey& event : rigged.clip.events) { event.timeSeconds = r.f32(); event.name = r.string(); }
            asset.clips.push_back(std::move(rigged));
        }
        const std::uint32_t parts = r.count(kMaximumParts, 14U, "parts");
        for (std::uint32_t i = 0; i < parts; ++i) {
            RiggedPart part;
            part.name = r.string(); part.bone = r.u16(); part.mesh = r.mesh();
            asset.parts.push_back(std::move(part));
        }
        if (r.u32() != 0U) {
            RiggedSkin& skin = asset.skin.emplace();
            skin.mesh = r.mesh();
            skin.joints.resize(r.count(65535U, 50U, "skin joints"));
            for (RiggedSkinJoint& joint : skin.joints) { joint.bone = r.u16(); joint.inverseBind = read_affine(r); }
            r.require(static_cast<std::uint64_t>(skin.mesh.vertices.size()) * 24U);
            skin.influences.resize(skin.mesh.vertices.size());
            for (RiggedSkinInfluence& influence : skin.influences) {
                for (std::uint16_t& joint : influence.joints) joint = r.u16();
                for (float& weight : influence.weights) weight = r.f32();
            }
        }
        if (!r.finished()) throw std::runtime_error("DVERIG has trailing data");
        if (const auto valid = validate_rigged_model(asset); !valid) throw std::runtime_error("DVERIG: " + valid.message);
    } catch (const std::exception& e) { result.error = e.what(); }
    return result;
}

RiggedModelReadResult read_dverig(const std::filesystem::path& path, std::uint64_t maximumBytes) {
    RiggedModelReadResult result;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
    if (size < 0) { result.error = "unable to open DVERIG file"; return result; }
    if (static_cast<std::uint64_t>(size) > maximumBytes) { result.error = "DVERIG exceeds the size limit"; return result; }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), size)) { result.error = "unable to read DVERIG file"; return result; }
    return read_dverig(std::span<const std::byte>(bytes), maximumBytes);
}

CookedPolygonAsset make_rigged_rest_mesh(const RiggedModelAsset& asset) {
    CookedPolygonAsset out;
    const auto rest = rigged_rest_pose(asset);
    const auto append = [&](const CookedPolygonAsset& mesh, const CookedPolygonAsset& posed) {
        std::vector<std::uint32_t> materials;
        for (const VoxelMaterialDefinition& material : mesh.materials) {
            const auto same = std::find_if(out.materials.begin(), out.materials.end(), [&](const auto& m) { return m.name == material.name; });
            materials.push_back(static_cast<std::uint32_t>(same - out.materials.begin()));
            if (same == out.materials.end()) { out.materials.push_back(material); out.materialBindings.push_back({}); }
        }
        const auto base = static_cast<std::uint32_t>(out.vertices.size());
        const auto first = static_cast<std::uint32_t>(out.indices.size());
        out.vertices.insert(out.vertices.end(), posed.vertices.begin(), posed.vertices.end());
        for (const std::uint32_t index : posed.indices) out.indices.push_back(base + index);
        for (PolygonSubmesh submesh : mesh.submeshes) {
            submesh.firstIndex += first;
            submesh.materialIndex = materials[submesh.materialIndex];
            out.submeshes.push_back(std::move(submesh));
        }
    };
    CookedPolygonAsset posed;
    for (const RiggedPart& part : asset.parts) {
        transform_mesh(part.mesh, make_affine(affine_rigid_part(rest[part.bone])), posed);
        append(part.mesh, posed);
    }
    if (asset.skin) {
        posed.indices = asset.skin->mesh.indices;
        skin_mesh(*asset.skin, rest, posed);
        append(asset.skin->mesh, posed);
    }
    update_bounds(out);
    out.contentHash = polygon_asset_content_hash(out);
    return out;
}

// --- instances ------------------------------------------------------------------------------

struct RigInstance::PartState {
    const std::string* name{};
    BoneIndex bone{kInvalidBoneIndex};             // invalid: the smooth skin
    const CookedPolygonAsset* source{};
    std::unique_ptr<CookedPolygonAsset> own;       // source with this instance's material changes
    std::unique_ptr<CookedPolygonAsset> bent;      // reshaped geometry (scaled bone, or the skin)
    AffineTransform bend{};
    std::uint64_t bentRevision{};
    PolygonBvh bvh;
    std::uint64_t bvhRevision{};
    bool visible{true};
    [[nodiscard]] const CookedPolygonAsset& mesh() const noexcept { return own ? *own : *source; }
    void prepare_deformation() {
        if (bent && bentRevision != 0) return;
        bent = std::make_unique<CookedPolygonAsset>(mesh());
    }
};

RigInstance::RigInstance(std::shared_ptr<const RiggedModelAsset> model) : model_(std::move(model)) {
    static const std::string skinName = "skin";
    base_ = make_bind_pose(model_->skeleton);
    for (const AffineTransform& rest : rigged_rest_pose(*model_))
        restDraw_.push_back(compose_affine(inverse_affine(rest).value_or(AffineTransform{}), make_affine(affine_rigid_part(rest))));
    parts_.reserve(model_->parts.size() + 1U);
    for (const RiggedPart& part : model_->parts) {
        PartState& state = parts_.emplace_back();
        state.name = &part.name; state.bone = part.bone; state.source = &part.mesh;
        (void)state.bvh.build(part.mesh);
    }
    if (model_->skin) {
        PartState& state = parts_.emplace_back();
        state.name = &skinName; state.source = &model_->skin->mesh;
    }
}

RigInstance::~RigInstance() = default;

const RiggedClip* RigInstance::find_clip(std::string_view name) const noexcept {
    for (const RiggedClip& clip : model_->clips) if (clip.clip.name == name) return &clip;
    return nullptr;
}

bool RigInstance::set_bone_offset(BoneIndex bone, const BoneOffset& offset) {
    grounds_.clear();
    if (bone >= model_->skeleton.bones.size() || !finite(offset.translation) || !finite(offset.rotation) || !finite(offset.scale)) return false;
    BoneOffset value = offset;
    value.rotation = normalize(value.rotation);
    offsets_.insert_or_assign(bone, value);
    dirty_ = true;
    return true;
}

BoneOffset RigInstance::bone_offset(BoneIndex bone) const {
    const auto it = offsets_.find(bone);
    return it == offsets_.end() ? BoneOffset{} : it->second;
}

bool RigInstance::play(std::string_view name, const RigPlayOptions& options, std::string* error) {
    const RiggedClip* clip = find_clip(name);
    if (!clip) return fail(error, "the model has no clip '" + std::string(name) + "'");
    if (!finite(options.speed) || !finite(options.weight) || !finite(options.fadeSeconds) || (options.time && !finite(*options.time)))
        return fail(error, "clip options must be finite numbers");
    RigLayerState layer;
    layer.clip = clip->clip.name;
    layer.speed = options.speed;
    layer.weight = std::clamp(options.weight, 0.0F, 1.0F);
    layer.loop = options.loop;
    layer.time = std::clamp(options.time.value_or(options.speed < 0.0F ? clip->clip.durationSeconds : 0.0F), 0.0F, clip->clip.durationSeconds);
    if (options.fadeSeconds > 0.0F) { layer.fade = 0.0F; layer.fadeRate = 1.0F / options.fadeSeconds; }
    std::erase_if(layers_, [&](const RigLayerState& other) {
        if (other.clip == layer.clip) return true;
        const RiggedClip* below = find_clip(other.clip);
        return layer.fade >= 1.0F && layer.weight >= 1.0F && below && covers(*clip, *below);
    });
    layers_.push_back(std::move(layer));
    dirty_ = true;
    return true;
}

std::size_t RigInstance::stop(std::string_view clip, float fadeSeconds) {
    std::size_t stopped = 0;
    for (RigLayerState& layer : layers_)
        if (clip.empty() || layer.clip == clip) {
            ++stopped;
            layer.fadeRate = fadeSeconds > 0.0F && finite(fadeSeconds) ? -1.0F / fadeSeconds : 0.0F;
            if (layer.fadeRate == 0.0F) layer.fade = -1.0F;
        }
    std::erase_if(layers_, [](const RigLayerState& layer) { return layer.fade < 0.0F; });
    dirty_ = dirty_ || stopped != 0U;
    return stopped;
}

const RigLayerState* RigInstance::layer(std::string_view clip) const noexcept {
    for (const RigLayerState& layer : layers_) if (layer.clip == clip) return &layer;
    return nullptr;
}

void RigInstance::set_base_pose(std::span<const RigidTransform> pose) {
    grounds_.clear();
    if (pose.size() != base_.size() || std::equal(pose.begin(), pose.end(), base_.begin(), [](const RigidTransform& a, const RigidTransform& b) {
            return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z && a.rotation.x == b.rotation.x &&
                   a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w; })) return;
    base_.assign(pose.begin(), pose.end());
    dirty_ = true;
}

void RigInstance::remember_pose() { previous_ = model_pose(); }

bool RigInstance::set_spring(BoneIndex root, const std::optional<RigSpring>& spring) {
    const auto& bones = model_->skeleton.bones;
    if (root >= bones.size()) return false;
    if (spring && !(finite(spring->stiffness) && finite(spring->damping) && finite(spring->gravity) && finite(spring->inherit) &&
                    finite(spring->flutter) && finite(spring->limitDegrees))) return false;
    std::vector<bool> under(bones.size(), false);
    for (std::size_t i = root; i < bones.size(); ++i) {
        const std::int32_t parent = bones[i].parent;
        under[i] = i == root || (parent >= 0 && under[static_cast<std::size_t>(parent)]);
        if (!under[i]) continue;
        const auto bone = static_cast<BoneIndex>(i);
        if (!spring) { springs_.erase(bone); continue; }
        RigSpring& s = springs_[bone].settings;
        s = *spring;
        s.stiffness = std::clamp(s.stiffness, 0.0F, 2000.0F);
        s.damping = std::clamp(s.damping, 0.0F, 100.0F);
        s.gravity = std::clamp(s.gravity, -100.0F, 100.0F);
        s.inherit = std::clamp(s.inherit, 0.0F, 1.0F);
        s.flutter = std::clamp(s.flutter, 0.0F, 100.0F);
        s.limitDegrees = std::clamp(s.limitDegrees, 0.0F, 170.0F);
    }
    dirty_ = true;
    return true;
}

// Moves one spring bone's tip on by a step and gives the turn, in object space, that points the bone at it.
Float3 RigInstance::swing(BoneIndex bone, SpringState& state, const AffineTransform& pose, const SpringStep& step) {
    // The tip lies as far beyond the joint, in the bone's own axes, as the next joint does; for the last bone of a
    // chain, as far again as it lies beyond the joint before.
    const auto& bones = model_->skeleton.bones;
    Float3 reach{};
    for (std::size_t i = bone + 1U; i < bones.size(); ++i)
        if (bones[i].parent == static_cast<std::int32_t>(bone)) { reach = bones[i].bindLocal.position; break; }
    if (!(length(reach) > 1.0e-5F)) {
        const Quaternion own = bones[bone].bindLocal.rotation;
        reach = rotate(Quaternion{-own.x, -own.y, -own.z, own.w}, bones[bone].bindLocal.position);
    }
    const Float3 along = add(add(multiply(pose.x, reach.x), multiply(pose.y, reach.y)), multiply(pose.z, reach.z));
    const float size = length(along);
    if (!(size > 1.0e-5F)) return {};
    const Quaternion facing = step.world.rotation;
    const Float3 head = add(step.world.position, rotate(facing, pose.origin));
    const Float3 rest = add(head, rotate(facing, along));
    const RigSpring& s = state.settings;
    const float h = std::min(step.seconds, 1.0F / 30.0F);
    const Float3 moved = subtract(head, state.head);
    if (!state.started || length(moved) > 5.0F) { // new, or put somewhere else
        state.tip = state.previous = rest;
        state.started = true;
    } else {
        const Float3 carried = multiply(moved, 1.0F - s.inherit);
        state.tip = add(state.tip, carried);
        state.previous = add(state.previous, carried);
        const float speed = length(moved) / h;
        const float gust = s.flutter * (1.0F + std::min(speed, 40.0F) / 8.0F);
        const float phase = 1.7F * static_cast<float>(bone);
        const Float3 air{gust * std::sin(11.0F * springClock_ + phase), gust * 0.6F * std::sin(17.0F * springClock_ + 2.3F * phase),
                         gust * std::sin(13.0F * springClock_ + 3.1F * phase)};
        const Float3 force = add(add(multiply(subtract(rest, state.tip), s.stiffness), {0.0F, -s.gravity, 0.0F}), air);
        const Float3 coast = multiply(subtract(state.tip, state.previous), std::exp(-s.damping * h));
        state.previous = state.tip;
        state.tip = add(add(state.tip, coast), multiply(force, h * h));
    }
    state.head = head;
    const Float3 from = normalize(subtract(rest, head));
    Float3 to = normalize(subtract(state.tip, head));
    const Float3 axis = cross(from, to);
    const float sine = length(axis);
    float angle = std::atan2(sine, from.x * to.x + from.y * to.y + from.z * to.z);
    angle = std::min(angle, s.limitDegrees * 3.14159265358979F / 180.0F);
    const Quaternion world = sine > 1.0e-6F ? quaternion_from_axis_angle(multiply(axis, 1.0F / sine), angle) : Quaternion{};
    state.tip = add(head, multiply(rotate(world, from), size)); // the bone keeps its length
    const Quaternion back{-facing.x, -facing.y, -facing.z, facing.w};
    state.turn = sine > 1.0e-6F ? quaternion_from_axis_angle(rotate(back, multiply(axis, 1.0F / sine)), angle) : Quaternion{};
    return along;
}

void RigInstance::tick(float deltaSeconds, const RigidTransform& world) {
    if ((layers_.empty() && springs_.empty()) || !(deltaSeconds > 0.0F) || !finite(deltaSeconds)) return;
    for (RigLayerState& layer : layers_) {
        const RiggedClip* clip = find_clip(layer.clip);
        const float duration = clip->clip.durationSeconds;
        const float time = layer.time;
        const float fade = layer.fade;
        layer.time += deltaSeconds * layer.speed;
        if (layer.loop) {
            layer.time = std::fmod(layer.time, duration);
            if (layer.time < 0.0F) layer.time += duration;
        } else layer.time = std::clamp(layer.time, 0.0F, duration);
        layer.fade = std::min(layer.fade + deltaSeconds * layer.fadeRate, 1.0F);
        dirty_ = dirty_ || time != layer.time || fade != layer.fade;
    }
    std::erase_if(layers_, [](const RigLayerState& layer) { return layer.fade <= 0.0F && layer.fadeRate < 0.0F; });
    // A layer that has fully faded in hides the ones below it that move nothing else.
    for (std::size_t top = layers_.size(); top-- > 1U;) {
        if (layers_[top].fade < 1.0F || layers_[top].weight < 1.0F) continue;
        const RiggedClip* clip = find_clip(layers_[top].clip);
        for (std::size_t below = top; below-- > 0U;)
            if (covers(*clip, *find_clip(layers_[below].clip))) { layers_.erase(layers_.begin() + static_cast<std::ptrdiff_t>(below)); --top; }
    }
    if (!springs_.empty() && finite(world.position) && finite(world.rotation)) {
        springClock_ = std::fmod(springClock_ + deltaSeconds, 628.3185307F);
        const SpringStep step{deltaSeconds, world};
        dirty_ = true;
        evaluate(&step);
    }
}

void RigInstance::evaluate(const SpringStep* step) {
    if (!dirty_) return;
    dirty_ = false;
    ++poseRevision_;
    LocalPose local = base_;
    std::vector<Float3> scales = model_->bindScales;
    for (const RigLayerState& layer : layers_) {
        const RiggedClip* clip = find_clip(layer.clip);
        const float weight = layer.weight * std::clamp(layer.fade, 0.0F, 1.0F);
        for (const BoneAnimationTrack& track : clip->clip.tracks) {
            RigidTransform& bone = local[track.bone];
            if (!track.translations.empty()) bone.position = mix(bone.position, sample<TranslationKey, Float3>(track.translations, layer.time), weight);
            if (!track.rotations.empty()) bone.rotation = mix(bone.rotation, sample<RotationKey, Quaternion>(track.rotations, layer.time), weight);
        }
        for (const BoneScaleTrack& track : clip->scales)
            scales[track.bone] = mix(scales[track.bone], sample<ScaleKey, Float3>(track.keys, layer.time), weight);
    }
    for (const auto& [bone, offset] : offsets_) {
        RigidTransform& pose = local[bone];
        pose.position = add(pose.position, rotate(pose.rotation, offset.translation));
        pose.rotation = normalize(multiply(pose.rotation, offset.rotation));
        scales[bone] = {scales[bone].x * offset.scale.x, scales[bone].y * offset.scale.y, scales[bone].z * offset.scale.z};
    }
    pose_.resize(local.size());
    for (std::size_t i = 0; i < local.size(); ++i) {
        const AffineTransform own = make_affine(local[i], scales[i]);
        const std::int32_t parent = model_->skeleton.bones[i].parent;
        pose_[i] = parent < 0 ? own : compose_affine(pose_[static_cast<std::size_t>(parent)], own);
        if (springs_.empty()) continue;
        const auto spring = springs_.find(static_cast<BoneIndex>(i));
        if (spring == springs_.end()) continue;
        if (step) (void)swing(spring->first, spring->second, pose_[i], *step);
        const Quaternion turn = spring->second.turn;
        pose_[i].x = rotate(turn, pose_[i].x); pose_[i].y = rotate(turn, pose_[i].y); pose_[i].z = rotate(turn, pose_[i].z);
    }
}

const std::vector<AffineTransform>& RigInstance::model_pose() { evaluate(); return pose_; }

void RigInstance::apply_overrides(PartState& part, const CookedPolygonAsset& source) {
    part.own.reset();
    part.bentRevision = 0;
    std::unique_ptr<CookedPolygonAsset> own;
    for (std::size_t m = 0; m < source.materials.size(); ++m) {
        const auto found = materials_.find(source.materials[m].name);
        if (found == materials_.end()) continue;
        if (!own) own = std::make_unique<CookedPolygonAsset>(source);
        const RigMaterialOverride& change = found->second;
        VoxelMaterialDefinition& material = own->materials[m];
        if (change.baseColor) material.baseColor = *change.baseColor;
        if (change.emissive) material.emissive = *change.emissive;
        if (!change.text) continue;
        // The picture has the shape of the surface it is stretched over, so digits keep their proportions.
        float aspect = 2.0F;
        for (const PolygonSubmesh& submesh : own->submeshes) {
            if (submesh.materialIndex != m || submesh.indexCount < 3U) continue;
            const PolygonVertex& a = own->vertices[own->indices[submesh.firstIndex]];
            const PolygonVertex& b = own->vertices[own->indices[submesh.firstIndex + 1U]];
            const PolygonVertex& c = own->vertices[own->indices[submesh.firstIndex + 2U]];
            const Float3 e1 = subtract(b.position, a.position), e2 = subtract(c.position, a.position);
            const float u1 = b.texcoord.x - a.texcoord.x, v1 = b.texcoord.y - a.texcoord.y;
            const float u2 = c.texcoord.x - a.texcoord.x, v2 = c.texcoord.y - a.texcoord.y;
            const float perU = length(subtract(multiply(e1, v2), multiply(e2, v1)));
            const float perV = length(subtract(multiply(e2, u1), multiply(e1, u2)));
            if (perU > 0.0F && perV > 0.0F) aspect = std::clamp(perU / perV, 0.25F, 16.0F);
            break;
        }
        constexpr std::uint32_t height = 64U;
        const auto width = static_cast<std::uint32_t>(std::lround(static_cast<float>(height) * aspect));
        PolygonImage image;
        image.name = "rig text"; image.mimeType = "image/png"; image.width = width; image.height = height;
        image.rgba8 = draw_segment_text(*change.text, width, height);
        PolygonTexture texture;
        texture.name = "rig text"; texture.imageIndex = static_cast<std::uint32_t>(own->images.size());
        own->images.push_back(std::move(image));
        own->materialBindings[m].emissive = {static_cast<std::uint32_t>(own->textures.size()), 0U, PolygonTextureColorSpace::Srgb};
        own->textures.push_back(std::move(texture));
        material.emissive = change.textColor;
        // The same digits in the surface colour, so dark ones show on a pale screen too.
        const auto srgb = [](float v) {
            v = std::clamp(v, 0.0F, 1.0F);
            return v <= 0.0031308F ? 12.92F * v : 1.055F * std::pow(v, 1.0F / 2.4F) - 0.055F;
        };
        const std::array<float, 3> ink{srgb(change.textColor.x), srgb(change.textColor.y), srgb(change.textColor.z)};
        const std::array<float, 3> paper{srgb(material.baseColor.x), srgb(material.baseColor.y), srgb(material.baseColor.z)};
        PolygonImage face = own->images.back();
        face.name = "rig screen";
        for (std::size_t i = 0; i < face.rgba8.size(); ++i) {
            if (i % 4U == 3U) continue;
            const float lit = static_cast<float>(face.rgba8[i]) / 255.0F;
            face.rgba8[i] = static_cast<std::uint8_t>(std::lround(255.0F * (paper[i % 4U] + (ink[i % 4U] - paper[i % 4U]) * lit)));
        }
        PolygonTexture faceTexture;
        faceTexture.name = "rig screen"; faceTexture.imageIndex = static_cast<std::uint32_t>(own->images.size());
        own->images.push_back(std::move(face));
        own->materialBindings[m].baseColor = {static_cast<std::uint32_t>(own->textures.size()), 0U, PolygonTextureColorSpace::Srgb};
        own->textures.push_back(std::move(faceTexture));
        material.baseColor = {1.0F, 1.0F, 1.0F, material.baseColor.w};
    }
    if (own) own->contentHash = polygon_asset_content_hash(*own);
    part.own = std::move(own);
}

bool RigInstance::set_material(std::string_view name, const RigMaterialOverride& change) {
    const auto uses = [&](const PartState& part) {
        return std::any_of(part.source->materials.begin(), part.source->materials.end(), [&](const auto& m) { return m.name == name; });
    };
    if (!std::any_of(parts_.begin(), parts_.end(), uses)) return false;
    if ((change.emissive && !finite(*change.emissive)) || !finite(change.textColor) ||
        (change.baseColor && !(finite(change.baseColor->x) && finite(change.baseColor->y) && finite(change.baseColor->z) && finite(change.baseColor->w))) ||
        (change.text && change.text->size() > 64U)) return false;
    const auto [it, added] = materials_.try_emplace(std::string(name));
    RigMaterialOverride next = it->second;
    if (change.baseColor) next.baseColor = change.baseColor;
    if (change.emissive) next.emissive = change.emissive;
    if (change.text) { next.text = change.text; next.textColor = change.textColor; }
    const auto same3 = [](Float3 a, Float3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    const auto& old = it->second;
    const bool same = !added && next.text == old.text && same3(next.textColor, old.textColor) &&
        next.emissive.has_value() == old.emissive.has_value() && (!next.emissive || same3(*next.emissive, *old.emissive)) &&
        next.baseColor.has_value() == old.baseColor.has_value() &&
        (!next.baseColor || (next.baseColor->x == old.baseColor->x && next.baseColor->y == old.baseColor->y &&
                             next.baseColor->z == old.baseColor->z && next.baseColor->w == old.baseColor->w));
    if (same) return true;
    it->second = std::move(next);
    for (PartState& part : parts_) if (uses(part)) apply_overrides(part, *part.source);
    return true;
}

bool RigInstance::set_part_visible(std::string_view name, bool visible) {
    grounds_.clear();
    bool found = false;
    for (PartState& part : parts_) if (*part.name == name) { part.visible = visible; found = true; }
    return found;
}

void RigInstance::update_skin() {
    PartState& part = parts_.back();
    if (part.bent && part.bentRevision == poseRevision_) return;
    part.prepare_deformation();
    skin_mesh(*model_->skin, pose_, *part.bent);
    mark_polygon_asset_bent(part.mesh(), *part.bent);
    part.bentRevision = poseRevision_;
}

void RigInstance::draw_items(float alpha, std::vector<RigDrawItem>& output) {
    evaluate();
    const bool blend = previous_.size() == pose_.size() && alpha < 1.0F;
    for (PartState& part : parts_) {
        if (!part.visible) continue;
        if (part.bone == kInvalidBoneIndex) {
            update_skin();
            output.push_back({part.bent.get(), {}, &part.mesh()});
            continue;
        }
        const AffineTransform drawn = compose_affine(pose_[part.bone], restDraw_[part.bone]);
        RigDrawItem item{&part.mesh(), affine_rigid_part(drawn)};
        if (!affine_is_rigid(drawn)) {
            const AffineTransform bend = compose_affine(*inverse_affine(make_affine(item.transform)), drawn);
            if (!part.bent || part.bentRevision == 0U || !near_equal(bend, part.bend)) {
                part.prepare_deformation();
                transform_mesh(part.mesh(), bend, *part.bent);

                part.bend = bend;
                part.bentRevision = poseRevision_;
            }
            item.mesh = part.bent.get();
            item.restMesh = &part.mesh();
        }
        if (blend)
            item.transform = interpolate_rigid_transform(
                affine_rigid_part(compose_affine(previous_[part.bone], restDraw_[part.bone])), item.transform, std::max(alpha, 0.0F));
        output.push_back(item);
    }
}

float RigInstance::lowest_point() {
    evaluate();
    float lowest = std::numeric_limits<float>::max();
    for (const PartState& part : parts_) {
        if (!part.visible) continue;
        if (part.bone != kInvalidBoneIndex) {
            const AffineTransform drawn = compose_affine(pose_[part.bone], restDraw_[part.bone]);
            for (const PolygonVertex& vertex : part.mesh().vertices) lowest = std::min(lowest, affine_point(drawn, vertex.position).y);
            continue;
        }
        const RiggedSkin& skin = *model_->skin;
        std::vector<AffineTransform> joints;
        for (const RiggedSkinJoint& joint : skin.joints) joints.push_back(compose_affine(pose_[joint.bone], joint.inverseBind));
        // Every corner by itself, in blocks handed to all cores.
        constexpr std::size_t kBlock = 4096U;
        const std::size_t count = skin.mesh.vertices.size();
        std::vector<float> floors((count + kBlock - 1U) / kBlock, lowest);
        static JobSystem jobs;
        jobs.parallel_for(floors.size(), [&](std::size_t block) {
            for (std::size_t i = block * kBlock, end = std::min(count, i + kBlock); i < end; ++i) {
                const RiggedSkinInfluence& influence = skin.influences[i];
                float y = 0.0F;
                for (std::size_t k = 0; k < kMaximumSkinInfluences; ++k)
                    if (influence.weights[k] > 0.0F) y += affine_point(joints[influence.joints[k]], skin.mesh.vertices[i].position).y * influence.weights[k];
                floors[block] = std::min(floors[block], y);
            }
        });
        for (const float low : floors) lowest = std::min(lowest, low);
    }
    return lowest;
}

std::optional<float> RigInstance::clip_ground(std::string_view name) {
    const RiggedClip* clip = find_clip(name);
    if (!clip) return std::nullopt;
    if (const auto known = grounds_.find(name); known != grounds_.end()) return known->second;
    // A second copy of the rig, posed without disturbing this one: same offsets and hidden parts, the one clip.
    RigInstance trial(model_);
    trial.base_ = base_;
    trial.offsets_ = offsets_;
    for (std::size_t i = 0; i < parts_.size(); ++i) trial.parts_[i].visible = parts_[i].visible;
    const float rest = trial.lowest_point();
    if (rest == std::numeric_limits<float>::max() || !trial.play(clip->clip.name, {.speed = 0.0F})) return std::nullopt;
    constexpr int kMoments = 32;
    // Evenly spaced moments, and every keyframe moment too: a dip that lives between two even
    // moments (a sharp key) would otherwise be missed and the lift understated.
    std::vector<float> moments;
    for (int i = 0; i <= kMoments; ++i) moments.push_back(clip->clip.durationSeconds * static_cast<float>(i) / static_cast<float>(kMoments));
    for (const BoneAnimationTrack& track : clip->clip.tracks) {
        for (const TranslationKey& key : track.translations) moments.push_back(key.timeSeconds);
        for (const RotationKey& key : track.rotations) moments.push_back(key.timeSeconds);
    }
    std::sort(moments.begin(), moments.end());
    moments.erase(std::unique(moments.begin(), moments.end()), moments.end());
    const std::size_t stride = moments.size() > 512U ? (moments.size() + 511U) / 512U : 1U; // a dense capture stays bounded
    float lowest = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < moments.size(); i += stride) {
        trial.layers_.front().time = std::clamp(moments[i], 0.0F, clip->clip.durationSeconds);
        trial.dirty_ = true;
        lowest = std::min(lowest, trial.lowest_point());
    }
    return grounds_.emplace(std::string(name), rest - lowest).first->second;
}

std::optional<RigRayHit> RigInstance::raycast(Float3 origin, Float3 direction, float maximumDistance) {
    direction = normalize(direction);
    if (!(length_squared(direction) > 0.5F) || !(maximumDistance > 0.0F)) return std::nullopt;
    evaluate();
    std::optional<RigRayHit> best;
    for (PartState& part : parts_) {
        if (!part.visible) continue;
        AffineTransform toObject{};
        const CookedPolygonAsset* mesh = &part.mesh();
        if (part.bone == kInvalidBoneIndex) {
            update_skin();
            mesh = part.bent.get();
            if (part.bvhRevision != part.bentRevision) { (void)part.bvh.build(*mesh); part.bvhRevision = part.bentRevision; }
        } else toObject = compose_affine(pose_[part.bone], restDraw_[part.bone]);
        const auto toPart = inverse_affine(toObject);
        if (!toPart) continue;   // squashed flat: nothing to hit
        const Float3 localDirection = affine_vector(*toPart, direction);
        const float stretch = length(localDirection);
        if (!(stretch > 0.0F)) continue;
        const float limit = best ? best->distance : maximumDistance;
        const auto hit = part.bvh.raycast(affine_point(*toPart, origin), multiply(localDirection, 1.0F / stretch), limit * stretch);
        if (!hit || hit->distance / stretch > limit) continue;
        RigRayHit result;
        result.distance = hit->distance / stretch;
        result.position = affine_point(toObject, hit->position);
        result.normal = normalize(NormalTransform(toObject)(hit->normal));
        result.bone = part.bone;
        if (part.bone == kInvalidBoneIndex) {
            const RiggedSkinInfluence& influence = model_->skin->influences[mesh->indices[hit->firstIndex]];
            const auto strongest = std::max_element(influence.weights.begin(), influence.weights.end()) - influence.weights.begin();
            result.bone = model_->skin->joints[influence.joints[static_cast<std::size_t>(strongest)]].bone;
        }
        result.material = part.source->materials[hit->materialIndex].name;
        best = result;
    }
    return best;
}

RigSaveState RigInstance::capture_state() const {
    RigSaveState state;
    state.modelHash = model_->contentHash;
    state.offsets = offsets_;
    state.layers = layers_;
    state.materials = materials_;
    for (const PartState& part : parts_)
        if (!part.visible && std::find(state.hiddenParts.begin(), state.hiddenParts.end(), *part.name) == state.hiddenParts.end())
            state.hiddenParts.push_back(*part.name);
    return state;
}

bool RigInstance::restore_state(const RigSaveState& state, std::string* error) {
    grounds_.clear();
    if (state.modelHash != model_->contentHash) return fail(error, "the rigged model changed since the save");
    for (const auto& [bone, offset] : state.offsets)
        if (bone >= model_->skeleton.bones.size() || !finite(offset.translation) || !finite(offset.rotation) || !finite(offset.scale))
            return fail(error, "saved bone offset is invalid");
    for (const RigLayerState& layer : state.layers) {
        const RiggedClip* clip = find_clip(layer.clip);
        if (!clip || !finite(layer.time) || layer.time < 0.0F || layer.time > clip->clip.durationSeconds || !finite(layer.speed) ||
            !finite(layer.weight) || !finite(layer.fade) || !finite(layer.fadeRate)) return fail(error, "saved clip state is invalid");
    }
    offsets_ = state.offsets;
    for (auto& [bone, spring] : springs_) { spring.started = false; spring.turn = {}; }
    layers_ = state.layers;
    materials_.clear();
    for (PartState& part : parts_) { part.visible = true; apply_overrides(part, *part.source); }
    dirty_ = true;
    previous_.clear();
    for (const auto& [name, change] : state.materials)
        if (!set_material(name, change)) return fail(error, "saved material '" + name + "' is invalid");
    for (const std::string& name : state.hiddenParts) (void)set_part_visible(name, false);
    return true;
}

std::uint64_t RigInstance::state_hash() const noexcept {
    std::uint64_t hash = kFnvOffset;
    hash_value(hash, model_->contentHash);
    for (const auto& [bone, offset] : offsets_) { hash_value(hash, bone); hash_value(hash, offset); }
    for (const RigLayerState& layer : layers_) {
        hash = hash_bytes(hash, layer.clip.data(), layer.clip.size());
        hash_value(hash, layer.time); hash_value(hash, layer.speed); hash_value(hash, layer.weight);
        hash_value(hash, layer.fade); hash_value(hash, layer.fadeRate); hash_value(hash, layer.loop);
    }
    for (const auto& [name, change] : materials_) {
        hash = hash_bytes(hash, name.data(), name.size());
        if (change.baseColor) hash_value(hash, *change.baseColor);
        if (change.emissive) hash_value(hash, *change.emissive);
        if (change.text) { hash = hash_bytes(hash, change.text->data(), change.text->size()); hash_value(hash, change.textColor); }
    }
    for (const PartState& part : parts_) hash_value(hash, part.visible);
    return hash;
}

std::vector<std::uint8_t> draw_segment_text(std::string_view text, std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4U, 0U);
    for (std::size_t i = 3; i < pixels.size(); i += 4U) pixels[i] = 255U;
    // Bits: top, upper right, lower right, bottom, lower left, upper left, middle.
    const auto segments = [](char c) -> unsigned {
        constexpr std::array<unsigned, 10> digits{0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U, 0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU};
        if (c >= '0' && c <= '9') return digits[static_cast<std::size_t>(c - '0')];
        switch (c) {
        case '-': return 0x40U; case '_': return 0x08U;
        case 'A': return 0x77U; case 'b': case 'B': return 0x7CU; case 'C': return 0x39U; case 'c': return 0x58U;
        case 'd': case 'D': return 0x5EU; case 'E': case 'e': return 0x79U; case 'F': case 'f': return 0x71U;
        case 'H': return 0x76U; case 'h': return 0x74U; case 'L': case 'l': return 0x38U; case 'n': case 'N': return 0x54U;
        case 'O': return 0x3FU; case 'o': return 0x5CU; case 'P': case 'p': return 0x73U; case 'r': case 'R': return 0x50U;
        case 'S': case 's': return 0x6DU; case 't': case 'T': return 0x78U; case 'U': return 0x3EU; case 'u': return 0x1CU;
        default: return 0U;
        }
    };
    const auto advance = [](char c) { return c == '.' || c == ':' ? 0.22F : 0.62F; };   // of the digit height
    float total = 0.0F;
    for (const char c : text) total += advance(c);
    if (!(total > 0.0F) || width == 0U || height == 0U) return pixels;
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const float size = std::min(h * 0.76F, w * 0.92F / total);
    const float top = (h - size) * 0.5F, thick = size * 0.115F;
    float x = w * 0.96F - size * total;
    const auto fill = [&](float x0, float y0, float x1, float y1) {
        for (auto py = static_cast<std::uint32_t>(std::max(y0, 0.0F)); py < height && static_cast<float>(py) < y1; ++py)
            for (auto px = static_cast<std::uint32_t>(std::max(x0, 0.0F)); px < width && static_cast<float>(px) < x1; ++px) {
                const std::size_t at = (static_cast<std::size_t>(py) * width + px) * 4U;
                pixels[at] = pixels[at + 1U] = pixels[at + 2U] = 255U;
            }
    };
    for (const char c : text) {
        const float right = x + size * 0.5F, middle = top + size * 0.5F, bottom = top + size;
        const unsigned lit = segments(c);
        const float gap = thick * 0.35F;
        if (lit & 0x01U) fill(x + thick, top, right - thick, top + thick);
        if (lit & 0x02U) fill(right - thick, top + gap, right, middle - gap);
        if (lit & 0x04U) fill(right - thick, middle + gap, right, bottom - gap);
        if (lit & 0x08U) fill(x + thick, bottom - thick, right - thick, bottom);
        if (lit & 0x10U) fill(x, middle + gap, x + thick, bottom - gap);
        if (lit & 0x20U) fill(x, top + gap, x + thick, middle - gap);
        if (lit & 0x40U) fill(x + thick, middle - thick * 0.5F, right - thick, middle + thick * 0.5F);
        if (c == '.') fill(x, bottom - thick * 1.2F, x + thick * 1.2F, bottom);
        if (c == ':') { fill(x, middle - thick * 2.0F, x + thick, middle - thick); fill(x, middle + thick, x + thick, middle + thick * 2.0F); }
        x += size * advance(c);
    }
    return pixels;
}

} // namespace dve
