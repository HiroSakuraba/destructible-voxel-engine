#pragma once

// Rigged polygon models: machines, doors, props and characters whose parts follow bones.
//
// A model is a skeleton, named clips and geometry. Geometry that follows one bone (nearly all of a
// machine) is stored as one ordinary polygon mesh per bone and drawn through the normal polygon
// path, so shadows, GI and ray tracing need nothing new. Only geometry that really changes shape
// (vertices shared between bones, or a bone that scales) is deformed on the CPU and uploaded again.
//
// See docs/rigged-models.md. `.dverig` files are made by `dve_cook_rig` from glTF.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dve/animation.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/polygon_bvh.hpp"
#include "dve/transform.hpp"

namespace dve {

// Column vectors plus origin: p' = x * p.x + y * p.y + z * p.z + origin. Carries scale and shear.
struct AffineTransform {
    Float3 x{1.0F, 0.0F, 0.0F};
    Float3 y{0.0F, 1.0F, 0.0F};
    Float3 z{0.0F, 0.0F, 1.0F};
    Float3 origin{};
};

[[nodiscard]] AffineTransform make_affine(const RigidTransform& rigid, Float3 scale = {1.0F, 1.0F, 1.0F}) noexcept;
[[nodiscard]] AffineTransform compose_affine(const AffineTransform& parent, const AffineTransform& local) noexcept;
[[nodiscard]] std::optional<AffineTransform> inverse_affine(const AffineTransform& value) noexcept;
[[nodiscard]] Float3 affine_point(const AffineTransform& transform, Float3 point) noexcept;
[[nodiscard]] Float3 affine_vector(const AffineTransform& transform, Float3 vector) noexcept;
[[nodiscard]] float affine_determinant(const AffineTransform& transform) noexcept;
// Rotation and position without scale or shear (the x axis keeps its direction).
[[nodiscard]] RigidTransform affine_rigid_part(const AffineTransform& transform) noexcept;
[[nodiscard]] bool affine_is_rigid(const AffineTransform& transform, float tolerance = 1.0e-4F) noexcept;

struct ScaleKey {
    float timeSeconds{};
    Float3 value{1.0F, 1.0F, 1.0F};
};

struct BoneScaleTrack {
    BoneIndex bone{kInvalidBoneIndex};
    std::vector<ScaleKey> keys;
};

struct RiggedClip {
    AnimationClipAsset clip;               // translation and rotation, only for the bones it moves
    std::vector<BoneScaleTrack> scales;
};

// Geometry that follows one bone. Vertices are in the bone's draw frame: the bone's rest pose with
// its rest scale already applied (so a rig exported at 0.01 scale still draws as a rigid object).
struct RiggedPart {
    std::string name;                      // the bone, or the material/node it was separated by
    BoneIndex bone{kInvalidBoneIndex};
    CookedPolygonAsset mesh;
};

struct RiggedSkinJoint {
    BoneIndex bone{kInvalidBoneIndex};
    AffineTransform inverseBind{};
};

struct RiggedSkinInfluence {
    std::array<std::uint16_t, kMaximumSkinInfluences> joints{};   // into RiggedSkin::joints
    std::array<float, kMaximumSkinInfluences> weights{};          // sum to 1
};

// Smoothly weighted geometry. Vertices are in the skin's bind space.
struct RiggedSkin {
    CookedPolygonAsset mesh;
    std::vector<RiggedSkinJoint> joints;
    std::vector<RiggedSkinInfluence> influences;                  // one per vertex
};

struct RiggedModelAsset {
    SkeletonAsset skeleton;
    std::vector<Float3> bindScales;        // one per bone; multiplies the bone's local axes
    std::vector<RiggedClip> clips;
    std::vector<RiggedPart> parts;
    std::optional<RiggedSkin> skin;
    std::uint64_t contentHash{};
};

struct RiggedModelReadResult {
    RiggedModelAsset asset;
    std::string error;
    [[nodiscard]] explicit operator bool() const noexcept { return error.empty(); }
};

[[nodiscard]] AnimationValidationResult validate_rigged_model(const RiggedModelAsset& asset);
// The hash a .dverig of this model carries in its header; 0 when the model cannot be written.
// A cooked model and the same model read back from its file have the same hash.
[[nodiscard]] std::uint64_t rigged_model_content_hash(const RiggedModelAsset& asset);
[[nodiscard]] std::optional<std::vector<std::byte>> encode_dverig(const RiggedModelAsset& asset, std::string* error = nullptr);
[[nodiscard]] bool write_dverig(const std::filesystem::path& path, const RiggedModelAsset& asset, std::string* error = nullptr);
[[nodiscard]] RiggedModelReadResult read_dverig(std::span<const std::byte> bytes,
                                                std::uint64_t maximumBytes = 1024ULL * 1024ULL * 1024ULL);
[[nodiscard]] RiggedModelReadResult read_dverig(const std::filesystem::path& path,
                                                std::uint64_t maximumBytes = 1024ULL * 1024ULL * 1024ULL);

[[nodiscard]] std::optional<BoneIndex> find_bone(const SkeletonAsset& skeleton, std::string_view name) noexcept;
[[nodiscard]] std::vector<AffineTransform> rigged_rest_pose(const RiggedModelAsset& asset);
// Everything in the rest pose as one untextured mesh: collision shapes, bounds, overlap queries.
[[nodiscard]] CookedPolygonAsset make_rigged_rest_mesh(const RiggedModelAsset& asset);

// Extra motion of one bone in its own axes, on top of the clips: local = clip pose * offset.
struct BoneOffset {
    Float3 translation{};
    Quaternion rotation{};
    Float3 scale{1.0F, 1.0F, 1.0F};
};

// Loose things that swing by themselves: hair, tails, cloth strips, antennae. Each bone of a chain points
// towards where the clips put it, lags when the object moves and hangs under gravity. Cosmetic: not saved.
struct RigSpring {
    float stiffness{90.0F};      // pull back towards the clip's pose, 1/s^2
    float damping{6.0F};         // how fast a swing dies, 1/s
    float gravity{3.0F};         // m/s^2
    float inherit{0.15F};        // 0..1: how much of the object's own movement is left behind
    float flutter{1.0F};         // m/s^2 of restless air at rest; rises with the object's speed
    float limitDegrees{60.0F};   // furthest from the clip's pose
};

struct RigPlayOptions {
    bool loop{};
    float speed{1.0F};         // may be negative or 0 (0 with `time`: hold one moment of the clip)
    float weight{1.0F};
    float fadeSeconds{};       // blend in over this long
    std::optional<float> time; // start here (default: 0, or the end when speed is negative)
};

struct RigMaterialOverride {
    std::optional<Float4> baseColor;
    std::optional<Float3> emissive;
    std::optional<std::string> text;   // drawn as lit segments across the material's 0..1 UVs
    Float3 textColor{1.0F, 1.0F, 1.0F};
};

struct RigLayerState {
    std::string clip;
    float time{};
    float speed{1.0F};
    float weight{1.0F};
    float fade{1.0F};          // current blend, 0..1
    float fadeRate{};          // per second; negative while stopping
    bool loop{};
};

// Everything a game save needs to put a rig back where it was.
struct RigSaveState {
    std::uint64_t modelHash{};
    std::map<BoneIndex, BoneOffset> offsets;
    std::vector<RigLayerState> layers;
    std::map<std::string, RigMaterialOverride, std::less<>> materials;
    std::vector<std::string> hiddenParts;
};

struct RigDrawItem {
    const CookedPolygonAsset* mesh{};  // valid until the next change of the instance
    RigidTransform transform{};        // relative to the object
    // Deformed vertices retain the topology and bindings of this source,
    // including any per-instance material overrides.
    const CookedPolygonAsset* restMesh{};
};

struct RigRayHit {
    float distance{};
    Float3 position{};                 // object space
    Float3 normal{};
    BoneIndex bone{kInvalidBoneIndex};
    std::string_view material;
};

// One placed copy of a model. Several clips can run at once: each only moves the bones it has
// tracks for, and a later one wins where they overlap.
class RigInstance {
public:
    explicit RigInstance(std::shared_ptr<const RiggedModelAsset> model);
    ~RigInstance();
    RigInstance(const RigInstance&) = delete;
    RigInstance& operator=(const RigInstance&) = delete;

    [[nodiscard]] const RiggedModelAsset& model() const noexcept { return *model_; }
    [[nodiscard]] const std::shared_ptr<const RiggedModelAsset>& shared_model() const noexcept { return model_; }

    [[nodiscard]] bool set_bone_offset(BoneIndex bone, const BoneOffset& offset);
    [[nodiscard]] BoneOffset bone_offset(BoneIndex bone) const;

    // Makes this bone and all that hangs on it swing; nullopt stills them.
    [[nodiscard]] bool set_spring(BoneIndex root, const std::optional<RigSpring>& spring);
    [[nodiscard]] std::size_t spring_count() const noexcept { return springs_.size(); }

    [[nodiscard]] bool play(std::string_view clip, const RigPlayOptions& options = {}, std::string* error = nullptr);
    // Stops one clip, or all when the name is empty. Returns how many were playing.
    std::size_t stop(std::string_view clip, float fadeSeconds = 0.0F);
    // The layer running this clip; null when it is not playing. A finished one-shot stays, holding its last frame.
    [[nodiscard]] const RigLayerState* layer(std::string_view clip) const noexcept;

    // The pose the clips and offsets start from (SkeletalAnimationRuntime's); the bind pose until set.
    void set_base_pose(std::span<const RigidTransform> pose);
    void remember_pose();              // call before a tick: drawing blends from here
    void forget_previous_pose() noexcept { previous_.clear(); }
    // `world` is where the object stands; springs feel its movement.
    void tick(float deltaSeconds, const RigidTransform& world = {});
    [[nodiscard]] const std::vector<AffineTransform>& model_pose();

    [[nodiscard]] bool set_material(std::string_view material, const RigMaterialOverride& change);
    [[nodiscard]] bool set_part_visible(std::string_view part, bool visible);

    void draw_items(float interpolationAlpha, std::vector<RigDrawItem>& output);
    // Exact against the posed parts; the direction need not be normalised. Hidden parts are skipped.
    [[nodiscard]] std::optional<RigRayHit> raycast(Float3 origin, Float3 direction, float maximumDistance);

    // How far to raise the object so the lowest moment of `clip` stands as low as the rest pose does, no lower: the
    // ground for a walk or gallop whose motion dips the feet. One figure for the whole clip, so leaps stay leaps.
    // Negative for a clip that stays clear of it. Nothing without such a clip. Worked out once and remembered.
    [[nodiscard]] std::optional<float> clip_ground(std::string_view clip);

    [[nodiscard]] RigSaveState capture_state() const;
    [[nodiscard]] bool restore_state(const RigSaveState& state, std::string* error = nullptr);
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

private:
    struct PartState;
    struct SpringState {
        RigSpring settings{};
        Float3 tip{}, previous{}, head{};   // world space
        Quaternion turn{};                  // object space, on top of the clips
        bool started{};
    };
    struct SpringStep { float seconds{}; RigidTransform world{}; };
    void evaluate(const SpringStep* step = nullptr);
    [[nodiscard]] Float3 swing(BoneIndex bone, SpringState& state, const AffineTransform& pose, const SpringStep& step);
    void apply_overrides(PartState& part, const CookedPolygonAsset& source);
    void update_skin();
    [[nodiscard]] const RiggedClip* find_clip(std::string_view name) const noexcept;
    [[nodiscard]] float lowest_point();   // of the shown geometry in the current pose, object space

    std::shared_ptr<const RiggedModelAsset> model_;
    LocalPose base_;
    std::map<BoneIndex, BoneOffset> offsets_;
    std::vector<RigLayerState> layers_;
    std::map<BoneIndex, SpringState> springs_;
    float springClock_{};
    std::map<std::string, RigMaterialOverride, std::less<>> materials_;
    std::vector<AffineTransform> restDraw_;      // per bone: draw frame -> bone space
    std::vector<AffineTransform> pose_;          // per bone: bone space -> object
    std::vector<AffineTransform> previous_;
    std::vector<PartState> parts_;               // model parts, then the smooth skin if there is one
    bool dirty_{true};
    std::uint64_t poseRevision_{};
    std::map<std::string, float, std::less<>> grounds_; // clip_ground, until an offset changes
};

// "-12.34" as lit seven-segment digits, white on black, right-aligned. RGBA8, top row first.
[[nodiscard]] std::vector<std::uint8_t> draw_segment_text(std::string_view text, std::uint32_t width, std::uint32_t height);

} // namespace dve
