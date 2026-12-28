#include "dve/game_scene_loader.hpp"

#include <algorithm>
#include <exception>
#include <utility>
#include <unordered_map>

#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rigged_model.hpp"
#include "dve/game_save.hpp"
#include "dve/solid_graph_asset.hpp"

namespace dve {
namespace {

[[nodiscard]] RuntimeSceneErrorCode scene_code_for(ContentErrorCode code, bool manifest) noexcept {
    switch (code) {
    case ContentErrorCode::InvalidPath: return RuntimeSceneErrorCode::PathEscape;
    case ContentErrorCode::NotFound: return manifest ? RuntimeSceneErrorCode::Io : RuntimeSceneErrorCode::MissingAsset;
    case ContentErrorCode::LimitExceeded: return RuntimeSceneErrorCode::LimitExceeded;
    case ContentErrorCode::IntegrityFailure:
        return manifest ? RuntimeSceneErrorCode::Io : RuntimeSceneErrorCode::DvoxReadFailed;
    case ContentErrorCode::Io:
    case ContentErrorCode::NoError: break;
    }
    return RuntimeSceneErrorCode::Io;
}

struct StagedObject {
    RuntimeSceneObjectMetadata metadata;
    std::string assetPath;
    std::uint64_t contentHash{};
    std::optional<CookedVoxelAsset> asset;
    std::shared_ptr<const GameWorld::SharedPolygon> polygon;
    std::shared_ptr<const RiggedModelAsset> rig;
};

} // namespace

GameSceneLoadResult load_scene_into_game_world(
    const ContentSource& content,
    std::string_view sceneManifestPath,
    GameWorld& world,
    const GameSceneLoadOptions& options) {
    GameSceneLoadResult result;
    const auto failContent = [&](const ContentError& contentError, bool manifest, std::optional<std::uint64_t> objectId,
                                 std::string_view what) {
        result.contentError = contentError;
        result.error = {scene_code_for(contentError.code, manifest),
                        std::string(what) + " (" + content.describe() + "): " +
                            (contentError.message.empty() ? to_string(contentError.code) : contentError.message),
                        contentError.path, objectId};
        return result;
    };

    std::string pathError;
    const auto manifestPath = normalize_content_path(sceneManifestPath, &pathError);
    if (!manifestPath) {
        return failContent({ContentErrorCode::InvalidPath, pathError, std::string(sceneManifestPath)}, true,
                           std::nullopt, "invalid scene path");
    }
    result.manifestPath = *manifestPath;

    ContentError readError;
    const auto text = content.read_text(*manifestPath, &readError, options.limits.maximumManifestBytes);
    if (!text) return failContent(readError, true, std::nullopt, "could not read scene manifest");

    RuntimeSceneError parseError;
    auto manifest = parse_dvoxscene_manifest(*text, options.limits, &parseError);
    if (!manifest) {
        if (parseError.path.empty()) parseError.path = *manifestPath;
        result.error = std::move(parseError);
        return result;
    }
    result.sceneName = manifest->name;

    // Stage: read + decode + validate every asset before creating any object.
    std::vector<StagedObject> staged;
    staged.reserve(manifest->objects.size());
    // Hashes accelerate lookup. Match the serialized bytes too, including
    // embedded textures and material overrides, before sharing a shape.
    struct MeshEntry {
        std::vector<std::byte> bytes;
        std::shared_ptr<const GameWorld::SharedPolygon> geometry;
        std::string lodPath;
    };
    std::unordered_map<std::uint64_t, std::vector<MeshEntry>> meshes;
    for (RuntimeSceneObjectMetadata& metadata : manifest->objects) {
        StagedObject item;
        const auto assetPath = resolve_content_sibling(*manifestPath, metadata.relativeFile.generic_string(), &pathError);
        if (!assetPath) {
            return failContent({ContentErrorCode::InvalidPath, pathError, metadata.relativeFile.generic_string()}, false,
                               metadata.id, "invalid object asset path");
        }
        item.assetPath = *assetPath;
        const bool solidGraph = is_solid_graph_source(item.assetPath);
        auto bytes = content.read(item.assetPath, &readError,
                                  solidGraph ? std::min<std::uint64_t>(options.limits.maximumDvoxBytesPerObject, kMaximumSolidGraphTextBytes)
                                             : options.limits.maximumDvoxBytesPerObject);
        if (!bytes) return failContent(readError, false, metadata.id, "could not read DVOX asset for '" + metadata.name + "'");
        item.contentHash = solidGraph ? solid_graph_content_hash(*bytes) : game_save_content_hash(*bytes);
        if (solidGraph) {
            const SolidGraphSource source{item.assetPath,
                                          metadata.geometry == RuntimeSceneGeometry::Polygon ? SolidGraphOutput::Polygons
                                                                                             : SolidGraphOutput::Voxels,
                                          metadata.graph, metadata.id};
            SolidGraphCookResult cooked = cook_solid_graph(
                {reinterpret_cast<const char*>(bytes->data()), bytes->size()}, source.use, source.output, source.objectId);
            if (!cooked) {
                result.error = {RuntimeSceneErrorCode::DvoxReadFailed, "solid graph failed: " + cooked.error, item.assetPath, metadata.id};
                return result;
            }
            if (cooked.voxels) {
                RuntimeSceneError assetError = validate_dvoxscene_asset(metadata, *cooked.voxels, options.limits, item.assetPath);
                if (assetError) {
                    result.error = std::move(assetError);
                    return result;
                }
            }
            item.asset = std::move(cooked.voxels);
            if (cooked.polygons) {
                std::string error;
                item.polygon = GameWorld::prepare_polygon(std::move(*cooked.polygons), &error);
                if (!item.polygon) {
                    result.error = {RuntimeSceneErrorCode::DvoxReadFailed, error, item.assetPath, metadata.id};
                    return result;
                }
            }
            item.assetPath = format_solid_graph_source(source); // lets a save make the same thing again
        } else if (metadata.geometry == RuntimeSceneGeometry::Polygon && item.assetPath.ends_with(".dverig")) {
            RiggedModelReadResult rig = read_dverig(*bytes, options.limits.maximumDvoxBytesPerObject);
            if (!rig) {
                result.error = {RuntimeSceneErrorCode::DvoxReadFailed, "DVERIG load failed: " + rig.error, item.assetPath, metadata.id};
                return result;
            }
            item.rig = std::make_shared<const RiggedModelAsset>(std::move(rig.asset));
        } else if (metadata.geometry == RuntimeSceneGeometry::Polygon) {
            auto& entries = meshes[item.contentHash];
            // A LOD family is explicitly selected by the .lod0.dmesh suffix.
            // Identical base meshes in different directories can have different companions.
            const auto lodPath = item.assetPath.ends_with(".lod0.dmesh") ? item.assetPath : std::string{};
            const auto match = std::find_if(entries.begin(), entries.end(),
                [&](const MeshEntry& entry) { return entry.lodPath == lodPath && entry.bytes == *bytes; });
            if (match != entries.end()) {
                item.polygon = match->geometry;
            } else {
                auto polygon = read_dmesh(*bytes, options.limits.maximumDvoxBytesPerObject);
                std::vector<CookedPolygonAsset> levels;
                if (polygon && !lodPath.empty()) {
                    for (const auto* suffix : {"1.dmesh","2.dmesh"}) {
                        const auto path = lodPath.substr(0, lodPath.size()-7) + suffix;
                        const auto data = content.read(path, &readError, options.limits.maximumDvoxBytesPerObject);
                        if (!data) return failContent(readError, false, metadata.id, "missing polygon LOD");
                        auto level = read_dmesh(*data, options.limits.maximumDvoxBytesPerObject);
                        if (!level) {
                            result.error = {RuntimeSceneErrorCode::DvoxReadFailed,level.error,path,metadata.id};
                            return result;
                        }
                        levels.push_back(std::move(level.asset));
                    }
                }
                if (polygon) item.polygon = GameWorld::prepare_polygon(std::move(polygon.asset), &polygon.error,
                                                                        std::move(levels));
                if (!item.polygon) {
                    result.error = {RuntimeSceneErrorCode::DvoxReadFailed, "DMESH load failed: " + polygon.error,
                                    item.assetPath, metadata.id};
                    return result;
                }
                entries.push_back({std::move(*bytes), item.polygon, lodPath});
            }
        } else {
            DvoxReadResult read = read_dvox(*bytes, options.limits.maximumDvoxBytesPerObject);
            if (!read.success) {
                result.error = {RuntimeSceneErrorCode::DvoxReadFailed, "DVOX load failed: " + read.error, item.assetPath, metadata.id};
                return result;
            }
            RuntimeSceneError assetError = validate_dvoxscene_asset(metadata, read.asset, options.limits, item.assetPath);
            if (assetError) {
                result.error = std::move(assetError);
                return result;
            }
            item.asset.emplace(std::move(read.asset));
        }
        if(const auto* marker=find_component_by_type(std::span<const Component>(metadata.components),"dve.marker");marker&&marker->enabled){
            if(item.polygon||!item.asset||item.asset->object.occupied_voxel_count()!=0){result.error={RuntimeSceneErrorCode::InvalidManifest,"Runtime marker contains geometry",item.assetPath,metadata.id};return result;}
            item.asset.reset();
        }
        item.metadata = std::move(metadata);
        staged.push_back(std::move(item));
    }

    // Publish.
    const auto rollback = [&] {
        for (auto it = result.objects.rbegin(); it != result.objects.rend(); ++it) {
            if (it->gameObjectId != kInvalidGameObjectId) (void)world.destroy_object(it->gameObjectId);
        }
        result.objects.clear();
    };
    try {
        result.objects.reserve(staged.size());
        // Which objects become GameWorld attachments (decided up front: it forces the child
        // dynamic, so it must be known before the body is created).
        std::vector<bool> attach(staged.size(), false);
        for (std::size_t i = 0; i < staged.size(); ++i) {
            const RuntimeSceneObjectMetadata& metadata = staged[i].metadata;
            if (!metadata.parentIndex) continue;
            if (metadata.attachment) {
                attach[i] = true;
            } else if (options.attachChildrenToParents) {
                const RuntimeSceneObjectMetadata& parent = staged[*metadata.parentIndex].metadata;
                const bool staticParent = parent.anchored && parent.generateCollision;
                attach[i] = !(staticParent && metadata.anchored);
            }
        }
        for (std::size_t stagedIndex = 0; stagedIndex < staged.size(); ++stagedIndex) {
            StagedObject& item = staged[stagedIndex];
            const RuntimeSceneObjectMetadata& metadata = item.metadata;
            GameSceneLoadedObject loaded;
            loaded.index = metadata.index;
            loaded.sceneObjectId = metadata.id;
            loaded.name = metadata.name;
            loaded.assetPath = item.assetPath;
            loaded.anchored = metadata.anchored;
            loaded.collision = metadata.generateCollision;
            loaded.attached = attach[stagedIndex];
            loaded.geometry = metadata.geometry;
            const bool dynamic = !metadata.anchored || loaded.attached;
            std::string spawnError;
            if (item.rig) {
                loaded.gameObjectId = world.spawn_rigged_asset(
                    std::move(item.rig), metadata.name, metadata.worldTransform, dynamic, metadata.structural,
                    !metadata.generateCollision, &spawnError);
            } else if (item.polygon) {
                loaded.gameObjectId = world.spawn_shared_polygon(
                    std::move(item.polygon), metadata.name, metadata.worldTransform, dynamic, metadata.structural,
                    !metadata.generateCollision, &spawnError);
            } else if (item.asset && !metadata.generateCollision) {
                loaded.gameObjectId = world.spawn_visual_asset(
                    std::move(*item.asset), metadata.name, metadata.worldTransform, &spawnError);
            } else if (item.asset) {
                loaded.gameObjectId = world.spawn_cooked_asset(
                    std::move(*item.asset), metadata.name, metadata.worldTransform, dynamic, metadata.structural, &spawnError);
            } else {
                GameObjectDesc desc;
                desc.name = metadata.name;
                desc.transform = metadata.worldTransform;
                desc.dynamic = false;
                desc.structural = metadata.structural;
                loaded.gameObjectId = world.create_object(std::move(desc), &spawnError);
            }
            if (loaded.gameObjectId == kInvalidGameObjectId) {
                rollback();
                result.error = {RuntimeSceneErrorCode::PhysicsPublicationFailure,
                                "could not create runtime object '" + metadata.name + "': " + spawnError,
                                item.assetPath, metadata.id};
                return result;
            }
            // Save games store destruction as a delta against this asset (dve/game_save.hpp).
            (void)world.set_object_source(loaded.gameObjectId, GameObjectSource{item.assetPath, item.contentHash, false});
            result.objects.push_back(std::move(loaded));
            GameSceneLoadedObject& published = result.objects.back();
            for (const Component& component : metadata.components) {
                std::string componentError;
                if (!world.add_component(published.gameObjectId, component, &componentError)) {
                    rollback();
                    result.error = {RuntimeSceneErrorCode::InvalidManifest,
                                    "could not add component '" + component.type + "' to '" + metadata.name +
                                        "': " + componentError,
                                    item.assetPath, metadata.id};
                    return result;
                }
                ++published.componentCount;
            }
        }
        for (std::size_t i = 0; i < staged.size(); ++i) {
            if (!staged[i].metadata.parentIndex) continue;
            GameSceneLoadedObject& child = result.objects[i];
            child.parentGameObjectId = result.objects[*staged[i].metadata.parentIndex].gameObjectId;
            if (!child.attached) continue;
            std::string attachError;
            const RuntimeSceneAttachment attachment = staged[i].metadata.attachment.value_or(RuntimeSceneAttachment{});
            if (!world.attach_object(child.gameObjectId, *child.parentGameObjectId, true, attachment.socket,
                                     attachment.inheritPosition, attachment.inheritRotation, &attachError)) {
                const std::string name = child.name;
                const std::uint64_t id = child.sceneObjectId;
                rollback();
                result.error = {RuntimeSceneErrorCode::InvalidParent,
                                "could not attach '" + name + "' to its parent: " + attachError, {}, id};
                return result;
            }
        }
    } catch (const std::exception& exception) {
        rollback();
        result.error = {RuntimeSceneErrorCode::PhysicsPublicationFailure,
                        std::string("scene publication raised: ") + exception.what(), {}, std::nullopt};
        return result;
    }
    return result;
}

} // namespace dve
