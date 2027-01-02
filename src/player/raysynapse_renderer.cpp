#include "env_switch.hpp"
#include "raysynapse_renderer.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/render/atmosphere.hpp"
#include "dve/transform.hpp"

#include <engine/device/pipeline.hpp>
#include <engine/materials/sky.hpp>
#include <engine/materials/environment.hpp>
#include <numbers>
#include <glm/gtc/quaternion.hpp>
#include <png.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <random>
#include <cmath>

namespace dve::player {
namespace {
namespace rs = engine::render;
namespace gpu = engine::gpu;

glm::vec3 vec(Float3 v) { return {v.x,v.y,v.z}; }
glm::vec4 vec(Float4 v) { return {v.x,v.y,v.z,v.w}; }

glm::mat4 model(const RigidTransform& transform, Float3 scale) {
    const auto& q = transform.rotation;
    auto matrix = glm::mat4_cast(glm::normalize(glm::quat(q.w, q.x, q.y, q.z)));
    matrix[0] *= scale.x;
    matrix[1] *= scale.y;
    matrix[2] *= scale.z;
    matrix[3] = glm::vec4(vec(transform.position), 1);
    return matrix;
}

rs::Vertex vertex(const PolygonVertex& v, Float3 tint, bool uv1) {
    glm::vec3 n = vec(v.normal);
    n = glm::dot(n,n) > 1e-12F ? glm::normalize(n) : glm::vec3(0,1,0);
    glm::vec3 t = glm::vec3(vec(v.tangent));
    t -= n * glm::dot(n,t);
    if (glm::dot(t,t) < 1e-12F)
        t = glm::cross(n, std::abs(n.y) < 0.9F ? glm::vec3(0,1,0) : glm::vec3(1,0,0));
    const auto uv = uv1 ? v.texcoord1 : v.texcoord;
    return {vec(v.position), n, {uv.x,uv.y}, {glm::normalize(t), v.tangent.w < 0 ? -1.0F : 1.0F},
            glm::clamp(vec(v.color) * glm::vec4(vec(tint),1), 0.0F, 1.0F)};
}

// RaySynapse's stock surface takes one UV set and one ORM map. Keep glTF's
// linear channels separate from the sRGB albedo and respect AO strength.
const PolygonImage* image(const CookedPolygonAsset& mesh, const PolygonTextureBinding& binding) {
    if (!binding.texture) return nullptr;
    return &mesh.images.at(mesh.textures.at(*binding.texture).imageIndex);
}

int texture(rs::Scene& scene, const PolygonImage& image, rs::Format format) {
    const auto index = static_cast<int>(scene.textures.size());
    scene.textures.push_back({image.name, image.width, image.height, 1, format, image.rgba8});
    return index;
}

int orm(rs::Scene& scene, const CookedPolygonAsset& mesh, const PolygonMaterialBinding& binding) {
    const auto* mr = image(mesh, binding.metallicRoughness);
    const auto* ao = image(mesh, binding.occlusion);
    if (!mr && !ao) return -1;
    if (!ao && binding.ormOcclusionStrength > 0) ao = mr;
    auto map = mr ? *mr : *ao;
    for (std::size_t i = 0; i < map.rgba8.size(); i += 4) {
        if (!mr) { map.rgba8[i+1] = 255; map.rgba8[i+2] = 255; }
        float red = 255;
        if (ao) {
            const auto x = (i/4) % map.width, y = (i/4) / map.width;
            const auto pixel = (y * ao->height / map.height) * ao->width + x * ao->width / map.width;
            red = static_cast<float>(ao->rgba8[pixel*4]);
        }
        map.rgba8[i] = static_cast<std::uint8_t>(std::lround(255 + (red-255)*binding.ormOcclusionStrength));
    }
    return texture(scene, map, rs::Format::rgba8);
}

rs::Material material(rs::Scene& scene, const CookedPolygonAsset& mesh, std::size_t index) {
    const auto& m = mesh.materials[index];
    const auto& b = mesh.materialBindings[index];
    rs::Material result;
    result.name = m.name;
    result.base = glm::clamp(vec(m.baseColor), 0.0F, 1.0F);
    result.emissive = glm::clamp(vec(m.emissive), 0.0F, 65504.0F);
    result.roughness = m.roughness;
    result.metallic = m.metallic;
    result.normalScale = b.normalScale;
    result.cutoff = m.blendMode == MaterialBlendMode::Masked ? b.alphaCutoff : 0;
    result.blend = m.blendMode == MaterialBlendMode::Translucent || m.transmission > 0;
    result.doubleSided = b.doubleSided;
    if (const auto* color = image(mesh, b.baseColor)) result.albedo = texture(scene, *color, rs::Format::srgb8);
    if (const auto* normal = image(mesh, b.normal)) result.normal = texture(scene, *normal, rs::Format::rgba8);
    result.orm = orm(scene, mesh, b);
    return result;
}

struct Object {
    std::uint64_t hash{}, pose{};
    std::uint32_t node{}, vertex{}, draw{}, count{};
    bool uv1{}, shared{};
};

class RaySynapseRenderer final : public IPlayerRenderer {
    using Clock = std::chrono::steady_clock;
    using Range = rs::SceneEdit::Range;
    gpu::Config config_{};
    rs::Scene scene_;
    std::unique_ptr<gpu::Pipeline> pipeline_;
    engine::materials::Environment environment_;
    engine::materials::SkyPicture sky_;
    // An entity may submit several rigid parts and a posed mesh under
    // one id. Give each occurrence its own persistent draw and pose.
    using Part = std::pair<std::uint64_t, std::uint32_t>;
    std::map<Part, Object> objects_;
    std::unordered_map<std::uint64_t, std::uint32_t> occurrences_;
    std::map<std::uint64_t, Object> shared_;
    struct VoxelCache {
        CookedPolygonAsset mesh;
        const VoxelObject* source{};
        std::uint64_t revision{};
    };
    std::map<Part, VoxelCache> voxels_;
    std::vector<Range> editedVertices_, editedDraws_;
    std::span<const StreamPlacement> placements_;
    bool aa_{}, capture_{}, rendered_{}, dxr_{}, rayShadows_{}, directOnly_{};
    unsigned reported_{};
    rs::ViewInput lastView_{};
    gpu::Lighting lastLight_{};
    gpu::Effects lastEffects_{};
    PlayerRenderStats stats_{};
    mutable Rgba8Image frame_;
    mutable std::filesystem::path captureDir_;

    void add(Part id, const CookedPolygonAsset& mesh, const glm::mat4& matrix, Float3 tint) {
        if (mesh.indices.empty()) return;
        const auto hash = mesh.contentHash ? mesh.contentHash : polygon_asset_content_hash(mesh);
        auto& object = objects_[id];
        if (object.hash != hash || (object.shared && mesh.deformation)) {
            // Identical rigid objects have separate nodes and share the same
            // material and index ranges. Pose edits must have their own vertices.
            const bool share = !mesh.deformation && tint.x == 1 && tint.y == 1 && tint.z == 1;
            const auto existing = shared_.find(hash);
            if (share && existing != shared_.end()) {
                object = existing->second;
                const auto first = object.draw;
                object.node = static_cast<std::uint32_t>(scene_.nodes.size());
                object.draw = static_cast<std::uint32_t>(scene_.draws.size());
                scene_.nodes.emplace_back();
                for (std::size_t i = 0; i < object.count; ++i) {
                    auto draw = scene_.draws[first+i];
                    draw.node = object.node;
                    scene_.draws.push_back(draw);
                }
            } else {
                object = {};
                object.hash = hash;
                object.node = static_cast<std::uint32_t>(scene_.nodes.size());
                object.vertex = static_cast<std::uint32_t>(scene_.vertices.size());
                object.draw = static_cast<std::uint32_t>(scene_.draws.size());
                object.count = static_cast<std::uint32_t>(mesh.submeshes.size());
                object.uv1 = !mesh.materialBindings.empty() && mesh.materialBindings.front().baseColor.texcoord == 1;
                scene_.nodes.emplace_back();
                for (const auto& v : mesh.vertices) scene_.vertices.push_back(vertex(v,tint,object.uv1));
                const auto start = static_cast<std::uint32_t>(scene_.indices.size());
                for (auto idx : mesh.indices) scene_.indices.push_back(object.vertex + idx);
                const auto materialStart = static_cast<std::uint32_t>(scene_.materials.size());
                const auto* surfaces = &mesh;
                CookedPolygonAsset bound;
                if (std::any_of(mesh.materials.begin(), mesh.materials.end(), [](const auto& m) {
                    return m.baseColorMap || m.normalMap || m.ormMap;
                })) {
                    bound = mesh;
                    if (render::bind_voxel_texture_maps(bound)) surfaces = &bound;
                }
                for (std::size_t i = 0; i < mesh.materials.size(); ++i)
                    scene_.materials.push_back(material(scene_,*surfaces,i));
                for (const auto& part : mesh.submeshes)
                    scene_.draws.push_back({object.node, materialStart+part.materialIndex,
                        start+part.firstIndex, part.indexCount, vec(mesh.bounds.minimum), vec(mesh.bounds.maximum)});
                object.shared = share;
                if (share) shared_[hash] = object;
            }
        } else if (object.pose != mesh.deformation) {
            for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
                scene_.vertices[object.vertex+i] = vertex(mesh.vertices[i],tint,object.uv1);
            for (std::size_t i = 0; i < object.count; ++i) {
                auto& draw = scene_.draws[object.draw+i];
                draw.minimum = vec(mesh.bounds.minimum);
                draw.maximum = vec(mesh.bounds.maximum);
            }
            editedVertices_.push_back({object.vertex,static_cast<std::uint32_t>(mesh.vertices.size())});
            editedDraws_.push_back({object.draw,object.count});
        }
        object.pose = mesh.deformation;
        auto& node = scene_.nodes[object.node];
        node.local = matrix;
        node.visible = true;
        stats_.objectDraws += object.count;
        stats_.polygons.submittedTriangles += mesh.indices.size()/3;
    }

    void make_sky(const RenderEnvironment& env) {
        constexpr unsigned width = 128, height = 64;
        constexpr float pi = std::numbers::pi_v<float>;
        std::vector<glm::vec3> pixels;
        pixels.reserve(width * height);
        for (unsigned y = 0; y < height; ++y) {
            const float theta = pi * (float(y) + .5F) / height;
            for (unsigned x = 0; x < width; ++x) {
                const float phi = 2 * pi * ((float(x) + .5F) / width - .5F);
                const Float3 direction{std::cos(phi)*std::sin(theta), std::cos(theta), std::sin(phi)*std::sin(theta)};
                pixels.push_back(glm::max(vec(render::sky_radiance(env, direction)), glm::vec3(0)));
            }
        }
        sky_ = engine::materials::makeSkyPicture(width, height, pixels);
        environment_ = engine::materials::bakeEnvironment(width, height, pixels, 32, 32);
    }

    gpu::Quality quality() const {
        gpu::Quality result;
        result.photometric = true;
        result.environment = &environment_;
        if (dxr_) result.tracing=gpu::Tracing::required;
        else {
            // With IBL disabled the sky texture would also be multiplied
            // by zero. Use the same scene clear color as the DXR path.
            if (!directOnly_) result.sky=&sky_;
            result.rayShadows=rayShadows_;
            if (rayShadows_) {
                result.sunCascades=4;
                result.sunDistance=80.0F;
            }
        }
        return result;
    }

    void update(const PlayerRenderView& view) {
        const bool rays=view.environment.rayTracedShadows;
        const bool dxr=rays && view.environment.pathTraceBounces>0;
        const bool directOnly=view.environment.globalIlluminationMode==GlobalIlluminationMode::Off;
        if (rays!=rayShadows_ || dxr!=dxr_ || directOnly!=directOnly_) pipeline_.reset();
        directOnly_=directOnly;
        rayShadows_=rays;
        dxr_=dxr;
        const auto oldDraws = scene_.draws.size();
        const auto oldVertices = static_cast<std::uint32_t>(scene_.vertices.size());
        const auto oldIndices = static_cast<std::uint32_t>(scene_.indices.size());
        const auto oldTextures = static_cast<std::uint32_t>(scene_.textures.size());
        editedVertices_.clear();
        editedDraws_.clear();
        occurrences_.clear();
        for (auto& node : scene_.nodes) node.visible = false;
        for (const auto& object : view.objects) {
            if (!object.enabled) continue;
            const Part part{object.id, occurrences_[object.id]++};
            const CookedPolygonAsset* mesh = object.polygon;
            if (object.kind == GameGeometryKind::Voxel && object.voxels) {
                auto& cache = voxels_[part];
                if (cache.source != object.voxels || cache.revision != object.voxels->revision()) {
                    const float size = object.voxelSizeMeters > 0 ? object.voxelSizeMeters : kDefaultMetersPerVoxel;
                    render::VoxelSurfaceMeshOptions settings;
                    settings.objectId = object.id;
                    settings.cellSizeMeters = {object.voxelScale.x*size,object.voxelScale.y*size,object.voxelScale.z*size};
                    std::string error;
                    if (!render::build_voxel_surface_mesh(*object.voxels, object.materials, settings, cache.mesh, nullptr, &error))
                        throw std::runtime_error(error);
                    if (render::bind_voxel_texture_maps(cache.mesh)) cache.mesh.contentHash = polygon_asset_content_hash(cache.mesh);
                    cache.source = object.voxels;
                    cache.revision = object.voxels->revision();
                }
                mesh = &cache.mesh;
                ++stats_.voxelInstances;
            } else if (object.kind == GameGeometryKind::Polygon && mesh) {
                ++stats_.polygonInstances;
            } else continue;
            add(part,*mesh,model(object.transform,{1,1,1}),{1,1,1});
        }
        for (const auto& placement : placements_) {
            add({placement.id | (1ULL<<63U),0}, *placement.prototype, model(placement.transform, placement.scale), placement.tint);
            ++stats_.polygonInstances;
        }
        scene_.updateWorld();
        stats_.polygons.submittedInstances = stats_.voxelInstances + stats_.polygonInstances;
        if (!pipeline_) {
            if (!scene_.draws.empty()) {
                scene_.deform.firstVertex = 0;
                scene_.deform.firstDraw = 0;
            }
            make_sky(view.environment);
            pipeline_ = std::make_unique<gpu::Pipeline>(scene_,config_,quality());
            return;
        }
        if (oldDraws == scene_.draws.size() && scene_.deform.firstVertex != UINT32_MAX) {
            if (!editedVertices_.empty()) {
                ++scene_.deform.revision;
                for (const auto& range : editedVertices_) {
                    scene_.deform.record(range.first, range.count);
                    stats_.uploadedBytes += range.count * sizeof(rs::Vertex);
                }
            }
            return;
        }
        std::vector<std::uint32_t> textures;
        std::vector<Range> indices;
        if (oldVertices < scene_.vertices.size())
            editedVertices_.push_back({oldVertices,static_cast<std::uint32_t>(scene_.vertices.size()-oldVertices)});
        if (oldIndices < scene_.indices.size())
            indices.push_back({oldIndices,static_cast<std::uint32_t>(scene_.indices.size()-oldIndices)});
        for (std::uint32_t i = oldTextures; i < scene_.textures.size(); ++i) textures.push_back(i);
        if (oldDraws != scene_.draws.size() || !editedVertices_.empty() || !editedDraws_.empty()) {
            if (!pipeline_->editable()) {
                pipeline_.reset();
                pipeline_=std::make_unique<gpu::Pipeline>(scene_,config_,quality());
                return;
            }
            const auto result = pipeline_->edit({editedVertices_,indices,textures,editedDraws_});
            stats_.uploadedBytes = result.uploaded;
        }
    }

public:
    RaySynapseRenderer(void* window, std::filesystem::path shaders, bool vsync, bool aa, bool capture,
                       std::span<const StreamPlacement> placements) : placements_(placements), aa_(aa), capture_(capture) {
        config_.window = window;
        config_.shaderDirectory = std::move(shaders);
        config_.vsync = vsync;
    }
    ~RaySynapseRenderer() override {
        if (captureDir_.empty()) return;
        std::error_code ignored;
        std::filesystem::remove(captureDir_ / "frame.png", ignored);
        std::filesystem::remove(captureDir_, ignored);
    }
    std::string_view name() const noexcept override { return "raysynapse"; }
    PlayerBenchmarkInfo benchmark_info() const override {
        return {pipeline_->adapter(), bool(pipeline_->tracing()),
                pipeline_->shadowTechnique()==gpu::ShadowTechnique::rayTraced};
    }
    bool resize(std::uint32_t width, std::uint32_t height, std::string* error) override {
        try {
            config_.width = width;
            config_.height = height;
            if (pipeline_) pipeline_->resize(width,height);
            return true;
        } catch (const std::exception& e) { if (error) *error=e.what(); return false; }
    }
    void window_resized(std::uint32_t width, std::uint32_t height) override {
        if (width && height) resize(width,height,nullptr);
    }
    bool render(const PlayerRenderView& view, std::string* error) override {
        const auto start = Clock::now();
        stats_ = {};
        rendered_ = false;
        try {
            update(view);
            const auto updated=Clock::now();
            const auto& camera = view.camera;
            const auto direction = glm::normalize(vec(camera.target)-vec(camera.position));
            rs::ViewInput input{};
            input.width = config_.width;
            input.height = config_.height;
            input.camera = {vec(camera.position),direction,camera.verticalFieldOfViewRadians,
                float(input.width)/float(input.height),camera.nearPlane,camera.farPlane};
            input.sampling = aa_ ? rs::Sampling::temporal : rs::Sampling::single;
            input.time = static_cast<float>(view.weatherSeconds);
            const auto& env = view.environment;
            gpu::Lighting light;
            light.clear = {vec(env.skyColor),1};
            light.ambient = vec(env.skyColor);
            light.direction = glm::normalize(vec(env.sunDirection));
            light.radiance = vec(env.sunColor)*env.sunIntensity;
            light.exposure = env.exposure;
            light.fogColor = vec(env.skyColor);
            light.fogDensity = env.volumetricFogDensityPerMeter;
            gpu::Effects effects;
            effects.shadows=env.shadowMaps || rayShadows_;
            if (directOnly_) {
                effects.indirect=0;
                light.ambient={0,0,0};
            }
            if (rayShadows_) {
                effects.rayShadows.enabled=!dxr_;
                effects.rayShadows.rays=std::max(1U,env.shadowRays);
                effects.samples=std::max(1U,env.pathTraceSamples);
                effects.penumbra=0;
            }
            effects.finish.bloom = 0.12F;
            effects.environmentScale = directOnly_ ? 0.0F : 1.0F;
            pipeline_->draw(input, light, effects);
            if (rayShadows_ && pipeline_->shadowTechnique()!=gpu::ShadowTechnique::rayTraced)
                throw std::runtime_error("RaySynapse shadow fallback: "+std::string(pipeline_->rayShadows().reason));
            if (env_is_one("DVE_RENDER_AUDIT") && (++reported_==1 || reported_==5 || reported_%60==0)) {
                std::fprintf(stderr,"RaySynapse draws=%zu vertices=%zu update_ms=%.3f total_ms=%.3f technique=%s\n",
                    scene_.draws.size(),scene_.vertices.size(),std::chrono::duration<double,std::milli>(updated-start).count(),
                    std::chrono::duration<double,std::milli>(Clock::now()-start).count(),
                    pipeline_->shadowTechnique()==gpu::ShadowTechnique::rayTraced?"rays":"maps");
                const auto c=pipeline_->occlusionCulling();
                std::fprintf(stderr,"RaySynapse adapter=%s tracing=%u rayShadows=%u indirect=%.1f reflections=%.1f occlusion=%u tested=%u hidden=%u reason=%s\n",
                    pipeline_->adapter().c_str(),unsigned(pipeline_->tracing()),unsigned(pipeline_->rayShadows().drawn),
                    effects.indirect,effects.reflections,unsigned(c.technique==gpu::CullingTechnique::occlusion),c.tested,c.hidden,c.reason.c_str());
            }
            if (capture_ && config_.window) {
                lastView_ = input;
                lastLight_ = light;
                lastEffects_ = effects;
            }
            rendered_ = true;
            stats_.renderMilliseconds = std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            return true;
        } catch (const std::exception& e) { if (error) *error=e.what(); return false; }
    }
    bool present(std::string*) override { return rendered_; }
    PlayerRenderStats last_stats() const noexcept override { return stats_; }
    const Rgba8Image* readback() const noexcept override {
        if (!rendered_ || (config_.window && !capture_)) return nullptr;
        try {
            if (captureDir_.empty()) {
                const auto path = std::filesystem::temp_directory_path() / ("dve-ray-" + std::to_string(std::random_device{}()));
                if (!std::filesystem::create_directory(path)) return nullptr;
                captureDir_ = path;
            }
            const auto file = captureDir_ / "frame.png";
            if (config_.window) {
                // RaySynapse's native capture works on offscreen devices. Replay
                // the current pose once, only when a windowed capture is requested.
                auto offscreen = config_;
                offscreen.window = nullptr;
                auto input = lastView_;
                input.sampling = rs::Sampling::single;
                gpu::Pipeline snapshot(const_cast<rs::Scene&>(scene_), offscreen, quality());
                snapshot.draw(input, lastLight_, lastEffects_);
                snapshot.capture(file);
            } else {
                pipeline_->capture(file);
            }
            png_image png{};
            png.version = PNG_IMAGE_VERSION;
            if (!png_image_begin_read_from_file(&png, file.string().c_str())) return nullptr;
            png.format = PNG_FORMAT_RGBA;
            frame_.width = png.width;
            frame_.height = png.height;
            frame_.pixels.resize(PNG_IMAGE_SIZE(png));
            const bool ok = png_image_finish_read(&png, nullptr, frame_.pixels.data(), 0, nullptr) != 0;
            png_image_free(&png);
            return ok ? &frame_ : nullptr;
        } catch (...) { return nullptr; }
    }
};
}

std::unique_ptr<IPlayerRenderer> make_raysynapse_renderer(void* hwnd, std::filesystem::path shaders,
        bool vsync, bool aa, bool capture, std::span<const StreamPlacement> placements) {
    return std::make_unique<RaySynapseRenderer>(hwnd, std::move(shaders), vsync, aa, capture, placements);
}
} // namespace dve::player
