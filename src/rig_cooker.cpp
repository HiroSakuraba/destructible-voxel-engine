#include "dve/rig_cooker.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace dve {
namespace {

constexpr float kWholeWeight = 0.9995F;   // a vertex this close to one bone follows only that bone

AffineTransform to_affine(const Matrix4& m) noexcept {
    const auto& v = m.values;
    return {{v[0], v[1], v[2]}, {v[4], v[5], v[6]}, {v[8], v[9], v[10]}, {v[12], v[13], v[14]}};
}

struct NodeTransform { RigidTransform rigid; Float3 scale; };

NodeTransform split_transform(const ImportedNode& node) {
    const AffineTransform a = to_affine(node.localTransform);
    NodeTransform out;
    out.rigid = affine_rigid_part(a);
    out.scale = {length(a.x), length(a.y), length(a.z)};
    if (affine_determinant(a) < 0.0F) out.scale.z = -out.scale.z;
    const AffineTransform back = make_affine(out.rigid, out.scale);
    const float size = std::max({length(a.x), length(a.y), length(a.z), 1.0e-6F});
    if (length(subtract(back.x, a.x)) > size * 1.0e-3F || length(subtract(back.y, a.y)) > size * 1.0e-3F ||
        length(subtract(back.z, a.z)) > size * 1.0e-3F)
        throw std::runtime_error("node '" + node.name + "' has a sheared matrix; bones need translation, rotation and scale");
    return out;
}

ImportedVertex move_vertex(ImportedVertex v, const AffineTransform& a) {
    v.position = affine_point(a, v.position);
    if (length_squared(v.normal) > 1.0e-20F) {
        const auto inverse = inverse_affine(a);
        if (!inverse) throw std::runtime_error("a mesh is squashed flat in the rest pose");
        v.normal = normalize(Float3{dot(inverse->x, v.normal), dot(inverse->y, v.normal), dot(inverse->z, v.normal)});
    }
    return v;
}

// Drops materials, pictures and samplers the mesh does not use: every part carries its own tables.
void compact_tables(CookedPolygonAsset& mesh) {
    const auto remap = [](auto& items, const std::vector<bool>& used) {
        std::vector<std::uint32_t> to(items.size(), 0U);
        std::remove_reference_t<decltype(items)> kept;
        for (std::size_t i = 0; i < items.size(); ++i)
            if (used[i]) { to[i] = static_cast<std::uint32_t>(kept.size()); kept.push_back(std::move(items[i])); }
        items = std::move(kept);
        return to;
    };
    std::vector<bool> used(mesh.materials.size());
    for (const PolygonSubmesh& s : mesh.submeshes) used[s.materialIndex] = true;
    const auto material = remap(mesh.materials, used);
    (void)remap(mesh.materialBindings, used);
    for (PolygonSubmesh& s : mesh.submeshes) s.materialIndex = material[s.materialIndex];
    const auto each_texture = [&](const auto& visit) {
        for (PolygonMaterialBinding& b : mesh.materialBindings)
            for (PolygonTextureBinding* t : {&b.baseColor, &b.metallicRoughness, &b.normal, &b.emissive, &b.opacity, &b.height,
                                             &b.detailBaseColor, &b.detailNormal, &b.detailRoughness, &b.occlusion})
                if (t->texture) visit(*t->texture);
    };
    used.assign(mesh.textures.size(), false);
    each_texture([&](std::uint32_t& t) { used[t] = true; });
    const auto texture = remap(mesh.textures, used);
    each_texture([&](std::uint32_t& t) { t = texture[t]; });
    std::vector<bool> images(mesh.images.size()), samplers(mesh.samplers.size());
    for (const PolygonTexture& t : mesh.textures) { images[t.imageIndex] = true; if (t.samplerIndex) samplers[*t.samplerIndex] = true; }
    const auto image = remap(mesh.images, images);
    const auto sampler = remap(mesh.samplers, samplers);
    for (PolygonTexture& t : mesh.textures) { t.imageIndex = image[t.imageIndex]; if (t.samplerIndex) t.samplerIndex = sampler[*t.samplerIndex]; }
    mesh.contentHash = polygon_asset_content_hash(mesh);
}

// Triangles collected for one part, with their own vertex list.
struct Bucket {
    std::string name;
    ImportedMesh mesh;
    std::vector<RiggedSkinInfluence> influences;   // smooth skin only
    std::map<std::tuple<std::uint32_t, std::uint32_t>, std::uint32_t> vertices;   // (node, vertex) -> index
};

CookedPolygonAsset cook_bucket(const ImportedScene& scene, Bucket& bucket, const RigCookOptions& options) {
    ImportedScene part;
    part.name = bucket.name;
    part.materials = scene.materials;
    part.images = scene.images; part.samplers = scene.samplers; part.textures = scene.textures;
    bucket.mesh.name = bucket.name;
    part.meshes.push_back(std::move(bucket.mesh));
    ImportedNode node;
    node.name = bucket.name;
    node.mesh = 0U;
    part.nodes.push_back(std::move(node));
    part.roots.push_back(0U);
    PolygonCookOptions cook;
    cook.generateTangents = options.generateTangents;
    cook.preserveTextures = options.preserveTextures;
    CookedPolygonAsset out = cook_polygon_scene(part, cook);
    compact_tables(out);
    return out;
}

} // namespace

RiggedModelAsset cook_rigged_scene(const ImportedScene& scene, const RigCookOptions& options, std::vector<ImportDiagnostic>* diagnostics) {
    const auto note = [&](ImportDiagnostic::Severity severity, std::string code, std::string message) {
        if (diagnostics) diagnostics->push_back({severity, std::move(code), std::move(message)});
    };
    const std::size_t nodeCount = scene.nodes.size();
    // Which nodes the selected scene reaches (the importer clears the meshes of the others).
    std::vector<bool> reachable(nodeCount), isBone(nodeCount);
    std::vector<std::uint32_t> order;
    const std::function<void(std::uint32_t)> visit = [&](std::uint32_t n) {
        if (reachable[n]) return;
        reachable[n] = true;
        order.push_back(n);
        for (const std::uint32_t child : scene.nodes[n].children) visit(child);
    };
    for (const std::uint32_t root : scene.roots) visit(root);

    // Bones: joints, animated nodes, nodes with rigid meshes, and everything above them, so that
    // a scaled or moved armature node works too.
    const auto mark = [&](std::uint32_t n) {
        for (std::optional<std::uint32_t> at = n; at && !isBone[*at]; at = scene.nodes[*at].parent) isBone[*at] = true;
    };
    for (std::uint32_t n = 0; n < nodeCount; ++n) {
        const ImportedNode& node = scene.nodes[n];
        if (!reachable[n] || !node.mesh) continue;
        if (!node.skin) { mark(n); continue; }
        for (const std::uint32_t joint : scene.skins[*node.skin].joints) {
            if (!reachable[joint]) throw std::runtime_error("joint '" + scene.nodes[joint].name + "' is not part of the scene");
            mark(joint);
        }
        const auto& skin = scene.meshes[*node.mesh].skin;
        if (skin.empty() || std::any_of(skin.begin(), skin.end(), [](const ImportedVertexSkin& v) { return v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3] <= 0.0F; }))
            mark(n);   // some of its triangles have no weights and follow the node itself
    }
    for (const ImportedAnimation& animation : scene.animations)
        for (const ImportedAnimationChannel& channel : animation.channels) if (reachable[channel.node]) mark(channel.node);

    RiggedModelAsset out;
    out.skeleton.name = scene.name.empty() ? "Rig" : scene.name;
    std::vector<BoneIndex> boneOf(nodeCount, kInvalidBoneIndex);
    std::set<std::string> boneNames;
    for (const std::uint32_t n : order) {
        if (!isBone[n]) continue;
        const ImportedNode& node = scene.nodes[n];
        if (out.skeleton.bones.size() >= kMaximumSkeletonBones) throw std::runtime_error("the rig has more than 1024 bones");
        SkeletonBone bone;
        const std::string wanted = node.name.empty() ? "Bone" : node.name.substr(0, 200);
        bone.name = wanted;
        for (int copy = 2; !boneNames.insert(bone.name).second; ++copy) bone.name = wanted + "_" + std::to_string(copy);
        if (bone.name != node.name) note(ImportDiagnostic::Severity::Warning, "RIG_BONE_RENAMED", "Bone '" + node.name + "' is called '" + bone.name + "'.");
        if (node.parent) bone.parent = static_cast<std::int32_t>(boneOf[*node.parent]);
        const NodeTransform local = split_transform(node);
        bone.bindLocal = local.rigid;
        out.bindScales.push_back(local.scale);
        boneOf[n] = static_cast<BoneIndex>(out.skeleton.bones.size());
        out.skeleton.bones.push_back(std::move(bone));
    }
    if (out.skeleton.bones.empty()) throw std::runtime_error("the model has no geometry or bones");

    const std::vector<AffineTransform> rest = rigged_rest_pose(out);
    // Object space at rest -> the bone's draw frame.
    std::vector<AffineTransform> toDraw;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (!inverse_affine(rest[i])) throw std::runtime_error("bone '" + out.skeleton.bones[i].name + "' has a zero scale in the rest pose");
        toDraw.push_back(*inverse_affine(make_affine(affine_rigid_part(rest[i]))));
    }

    const auto wants_own_part = [&](const std::string& name) { return std::find(options.separate.begin(), options.separate.end(), name) != options.separate.end(); };
    std::map<std::pair<BoneIndex, std::string>, Bucket> buckets;
    Bucket smooth;
    std::map<std::pair<std::uint32_t, std::uint16_t>, std::uint16_t> skinJoints;   // (skin, joint) -> palette
    std::vector<RiggedSkinJoint> palette;

    for (const std::uint32_t n : order) {
        const ImportedNode& node = scene.nodes[n];
        if (!node.mesh) continue;
        const ImportedMesh& mesh = scene.meshes[*node.mesh];
        const ImportedSkin* skin = node.skin && !mesh.skin.empty() ? &scene.skins[*node.skin] : nullptr;
        std::vector<AffineTransform> jointToDraw;
        if (skin)
            for (std::size_t j = 0; j < skin->joints.size(); ++j) {
                const BoneIndex bone = boneOf[skin->joints[j]];
                jointToDraw.push_back(compose_affine(toDraw[bone], compose_affine(rest[bone], to_affine(skin->inverseBinds[j]))));
            }
        const AffineTransform nodeToDraw = boneOf[n] == kInvalidBoneIndex ? AffineTransform{} : compose_affine(toDraw[boneOf[n]], rest[boneOf[n]]);
        // The joint a vertex follows alone; -1: the node itself; -2: several joints.
        const auto follows = [&](std::uint32_t v) -> int {
            if (!skin) return -1;
            const ImportedVertexSkin& s = mesh.skin[v];
            std::array<float, 4> total{};
            float sum = 0.0F;
            for (std::size_t k = 0; k < 4U; ++k) {
                sum += s.weights[k];
                for (std::size_t other = 0; other < 4U; ++other) if (s.joints[other] == s.joints[k]) total[k] += s.weights[other];
            }
            if (!(sum > 0.0F)) return -1;
            for (std::size_t k = 0; k < 4U; ++k) if (total[k] >= kWholeWeight) return s.joints[k];
            return -2;
        };
        const std::string separateNode = wants_own_part(node.name) ? node.name : std::string{};
        for (const ImportedTriangle& triangle : mesh.triangles) {
            const int joint = follows(triangle.indices[0]);
            const bool stays = options.whole && joint != -1 && separateNode.empty() && !wants_own_part(scene.materials[triangle.materialIndex].name);
            const bool rigid = !stays && joint != -2 && joint == follows(triangle.indices[1]) && joint == follows(triangle.indices[2]);
            Bucket* bucket = &smooth;
            const AffineTransform* move = nullptr;
            if (rigid) {
                const BoneIndex bone = joint < 0 ? boneOf[n] : boneOf[skin->joints[static_cast<std::size_t>(joint)]];
                move = joint < 0 ? &nodeToDraw : &jointToDraw[static_cast<std::size_t>(joint)];
                const ImportedMaterial& material = scene.materials[triangle.materialIndex];
                const bool glows = material.emissiveFactor.x > 0.0F || material.emissiveFactor.y > 0.0F || material.emissiveFactor.z > 0.0F;
                const std::string separate = !separateNode.empty() ? separateNode : glows || wants_own_part(material.name) ? material.name : std::string{};
                bucket = &buckets[{bone, separate}];
                if (bucket->name.empty()) bucket->name = separate.empty() ? out.skeleton.bones[bone].name : separate;
            }
            ImportedTriangle moved = triangle;
            for (std::uint32_t& index : moved.indices) {
                const auto [at, added] = bucket->vertices.try_emplace({n, index}, static_cast<std::uint32_t>(bucket->mesh.vertices.size()));
                if (added && rigid) bucket->mesh.vertices.push_back(move_vertex(mesh.vertices[index], *move));
                if (added && !rigid) {
                    bucket->mesh.vertices.push_back(mesh.vertices[index]);
                    const ImportedVertexSkin& s = mesh.skin[index];
                    RiggedSkinInfluence influence;
                    for (std::size_t k = 0; k < 4U; ++k) {
                        if (!(s.weights[k] > 0.0F)) continue;
                        const auto [entry, fresh] = skinJoints.try_emplace({*node.skin, s.joints[k]}, static_cast<std::uint16_t>(palette.size()));
                        if (fresh) palette.push_back({boneOf[skin->joints[s.joints[k]]], to_affine(skin->inverseBinds[s.joints[k]])});
                        influence.joints[k] = entry->second;
                        influence.weights[k] = s.weights[k];
                    }
                    if (influence.weights[0] + influence.weights[1] + influence.weights[2] + influence.weights[3] <= 0.0F)
                        throw std::runtime_error("mesh '" + mesh.name + "' joins weighted and unweighted vertices in one triangle");
                    bucket->influences.push_back(influence);
                }
                index = at->second;
            }
            // A mirrored rest pose turns triangles inside out.
            if (rigid && affine_determinant(*move) < 0.0F) std::swap(moved.indices[1], moved.indices[2]);
            bucket->mesh.triangles.push_back(moved);
        }
    }
    for (auto& [key, bucket] : buckets) {
        RiggedPart part;
        part.name = bucket.name;
        part.bone = key.first;
        part.mesh = cook_bucket(scene, bucket, options);
        out.parts.push_back(std::move(part));
    }
    if (!smooth.mesh.triangles.empty()) {
        smooth.name = "skin";
        RiggedSkin& skin = out.skin.emplace();
        skin.mesh = cook_bucket(scene, smooth, options);
        skin.joints = std::move(palette);
        skin.influences = std::move(smooth.influences);
    }

    std::set<std::string> clipNames;
    for (const ImportedAnimation& animation : scene.animations) {
        RiggedClip clip;
        const std::string wanted = animation.name.empty() ? "Clip" : animation.name.substr(0, 200);
        clip.clip.name = wanted;
        for (int copy = 2; !clipNames.insert(clip.clip.name).second; ++copy) clip.clip.name = wanted + "_" + std::to_string(copy);
        clip.clip.looping = false;
        std::map<BoneIndex, BoneAnimationTrack> tracks;
        for (const ImportedAnimationChannel& channel : animation.channels) {
            const BoneIndex bone = boneOf[channel.node];
            if (bone == kInvalidBoneIndex) continue;
            clip.clip.durationSeconds = std::max(clip.clip.durationSeconds, channel.times.back());
            if (channel.path == ImportedAnimationPath::Scale) {
                BoneScaleTrack track{bone, {}};
                for (std::size_t i = 0; i < channel.times.size(); ++i)
                    track.keys.push_back({channel.times[i], {channel.values[i].x, channel.values[i].y, channel.values[i].z}});
                clip.scales.push_back(std::move(track));
                continue;
            }
            BoneAnimationTrack& track = tracks[bone];
            track.bone = bone;
            for (std::size_t i = 0; i < channel.times.size(); ++i) {
                const Float4 v = channel.values[i];
                if (channel.path == ImportedAnimationPath::Translation) track.translations.push_back({channel.times[i], {v.x, v.y, v.z}});
                else track.rotations.push_back({channel.times[i], {v.x, v.y, v.z, v.w}});
            }
        }
        for (auto& [bone, track] : tracks) clip.clip.tracks.push_back(std::move(track));
        if (clip.clip.tracks.empty() && clip.scales.empty()) {
            note(ImportDiagnostic::Severity::Warning, "RIG_EMPTY_CLIP", "Clip '" + clip.clip.name + "' moves nothing and was left out.");
            continue;
        }
        if (!(clip.clip.durationSeconds > 0.0F)) clip.clip.durationSeconds = 1.0F / 60.0F;   // a single pose
        out.clips.push_back(std::move(clip));
    }
    if (const auto valid = validate_rigged_model(out); !valid) throw std::runtime_error("cooked rig is invalid: " + valid.message);
    out.contentHash = rigged_model_content_hash(out); // as if read back from its .dverig, so saves name the same model either way
    return out;
}

RiggedModelAsset cook_rigged_model(const std::filesystem::path& source, const RigCookOptions& options, std::vector<ImportDiagnostic>* diagnostics) {
    ModelImportOptions import;
    import.importSkinning = true;
    ImportedModelResult model = import_model(source, import);
    if (diagnostics) diagnostics->insert(diagnostics->end(), model.diagnostics.begin(), model.diagnostics.end());
    if (!model.success) {
        std::string reason = "model import failed";
        for (const ImportDiagnostic& d : model.diagnostics) if (d.severity == ImportDiagnostic::Severity::Error) reason += ": " + d.message;
        throw std::runtime_error(reason);
    }
    return cook_rigged_scene(model.scene, options, diagnostics);
}

} // namespace dve
