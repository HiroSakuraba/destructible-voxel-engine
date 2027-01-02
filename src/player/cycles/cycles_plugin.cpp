// Native Cycles 5.3 reference renderer. Built in the standalone Cycles
// project to keep its build options and dependencies out of the DVE build.
#include "cycles_api.hpp"
#include "device/device.h"
#include "scene/camera.h"
#include "scene/integrator.h"
#include "scene/light.h"
#include "scene/mesh.h"
#include "scene/object.h"
#include "scene/pass.h"
#include "scene/scene.h"
#include "scene/shader.h"
#include "scene/shader_graph.h"
#include "scene/shader_nodes.h"
#include "session/buffers.h"
#include "session/output_driver.h"
#include "session/session.h"
#include "util/path.h"
#include "util/version.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

static_assert(CYCLES_VERSION_MAJOR == 5 && CYCLES_VERSION_MINOR == 3);
namespace {
using namespace ccl;
namespace api = dve_cycles;
float3 vec(api::Vec v) { return make_float3(v.x, v.y, v.z); }

Transform basis(float3 x, float3 y, float3 z, float3 p) {
    return make_transform(x.x,y.x,z.x,p.x, x.y,y.y,z.y,p.y, x.z,y.z,z.z,p.z);
}

struct Output final : OutputDriver {
    float* data;
    bool ready = false;
    explicit Output(float* pixels) : data(pixels) {}
    void write_render_tile(const Tile& tile) override {
        if (tile.size == tile.full_size)
            ready = tile.get_pass_pixels("Combined", 4, data);
    }
};

template<class Node>
void surface(Scene& scene, Shader* shader, unique_ptr<ShaderGraph> graph,
             Node* node, const char* socket) {
    graph->connect(node->output(socket), graph->output()->input("Surface"));
    shader->set_graph(std::move(graph));
    shader->tag_update(&scene);
}

Mesh* geometry(Scene& scene, const api::Mesh& source) {
    auto* mesh = scene.create_node<Mesh>();
    array<Node*> materials;
    for (int i=0; i<source.materialCount; ++i) {
        const auto& m = source.materials[i];
        auto graph = make_unique<ShaderGraph>();
        auto* bsdf = graph->create_node<PrincipledBsdfNode>();
        bsdf->set_base_color(vec(m.color));
        bsdf->set_metallic(m.metallic);
        bsdf->set_roughness(m.roughness);
        bsdf->set_alpha(m.alpha);
        bsdf->set_emission_color(vec(m.emission));
        bsdf->set_emission_strength(1.f);
        auto* shader = scene.create_node<Shader>();
        surface(scene, shader, std::move(graph), bsdf, "BSDF");
        materials.push_back_slow(shader);
    }
    mesh->set_used_shaders(materials);
    mesh->resize_mesh(source.vertexCount, source.triangleCount);
    auto* positions = mesh->get_position_for_write();
    bool smooth = true;
    for (int i=0; i<source.vertexCount; ++i) {
        positions[i] = vec(source.vertices[i].position);
        smooth &= len_squared(vec(source.vertices[i].normal)) > 1.e-10f;
    }
    if (smooth) {
        auto* normals = mesh->attributes.add(ATTR_STD_VERTEX_NORMAL)->data_for_write<packed_normal>();
        for (int i=0; i<source.vertexCount; ++i)
            normals[i] = packed_normal(normalize(vec(source.vertices[i].normal)));
    }
    std::copy_n(source.indices, 3*source.triangleCount, mesh->get_triangles().data());
    std::copy_n(source.shaders, source.triangleCount, mesh->get_shader().data());
    std::ranges::fill(mesh->get_smooth(), smooth);
    mesh->tag_triangles_modified();
    mesh->tag_shader_modified();
    mesh->tag_smooth_modified();
    return mesh;
}

void populate(Scene& scene, const api::Frame& f) {
    auto* camera = scene.camera;
    camera->set_full_width(f.width);
    camera->set_full_height(f.height);
    camera->set_nearclip(f.nearClip);
    camera->set_farclip(f.farClip);
    const auto forward = normalize(vec(f.target)-vec(f.eye));
    const auto right = normalize(cross(forward,vec(f.up)));
    if (len_squared(right)<.5f) throw std::runtime_error("Degenerate Cycles camera");
    camera->set_matrix(basis(right,cross(right,forward),forward,vec(f.eye)));
    camera->set_fov(f.width >= f.height ? f.fov :
        2.f*std::atan(std::tan(.5f*f.fov)*float(f.width)/f.height));
    camera->compute_auto_viewplane();
    scene.integrator->set_max_bounce(f.bounces);
    scene.integrator->set_use_denoise(f.denoise);
    scene.integrator->set_denoiser_type(DENOISER_OPENIMAGEDENOISE);
    scene.integrator->set_denoise_use_gpu(!f.cpu);
    auto world = make_unique<ShaderGraph>();
    auto* bg = world->create_node<BackgroundNode>();
    bg->set_color(vec(f.sky));
    bg->set_strength(1.f);
    surface(scene,scene.default_background,std::move(world),bg,"Background");
    if (len_squared(vec(f.irradiance)) > 0.f) {
        auto graph = make_unique<ShaderGraph>();
        auto* emit = graph->create_node<EmissionNode>();
        emit->set_color(make_float3(1.f,1.f,1.f));
        emit->set_strength(1.f);
        auto* shader = scene.create_node<Shader>();
        surface(scene,shader,std::move(graph),emit,"Emission");
        auto* light = scene.create_node<SunLight>();
        array<Node*> shaders;
        shaders.push_back_slow(shader);
        light->set_used_shaders(shaders);
        light->set_strength(vec(f.irradiance));
        light->set_angle(f.sunAngle);
        auto* obj = scene.create_node<Object>();
        obj->set_geometry(light);
        const auto z = normalize(vec(f.sun));
        const auto x = normalize(cross(z, std::abs(z.y)<.95f ?
            make_float3(0,1,0) : make_float3(1,0,0)));
        obj->set_tfm(basis(x,cross(z,x),z,zero_float3()));
    }
    std::vector<Mesh*> meshes;
    for (int i=0; i<f.meshCount; ++i) meshes.push_back(geometry(scene,f.meshes[i]));
    for (int i=0; i<f.instanceCount; ++i) {
        const auto& inst = f.instances[i];
        auto* object = scene.create_node<Object>();
        object->set_geometry(meshes.at(inst.mesh));
        object->set_tfm(basis(vec(inst.right),vec(inst.up),vec(inst.forward),vec(inst.position)));
    }
    auto* pass = scene.create_node<Pass>();
    pass->set_name(ustring("Combined"));
    pass->set_type(PASS_COMBINED);
}

std::string renderFrame(const api::Frame& f, float* rgba) {
    static const bool initialized = [] { path_init(); return true; }();
    (void)initialized;
    SessionParams params;
    params.background = true;
    params.use_auto_tile = false;
    params.samples = f.samples;
    const auto type = f.cpu ? DEVICE_CPU : DEVICE_ONEAPI;
    const auto devices = Device::available_devices(DEVICE_MASK(type));
    auto found = std::find_if(devices.begin(),devices.end(),[](const DeviceInfo& d) {
        return d.description.find("B580") != std::string::npos;
    });
    if (devices.empty()) throw std::runtime_error(f.cpu ? "No Cycles CPU" : "No Cycles oneAPI GPU");
    params.device = found==devices.end() ? devices.front() : *found;
    params.denoise_device = params.device;
    params.headless = true;
    Session session(params, SceneParams{});
    auto output = make_unique<Output>(rgba);
    auto* result = output.get();
    session.set_output_driver(std::move(output));
    populate(*session.scene, f);
    BufferParams buffer;
    buffer.width = buffer.full_width = f.width;
    buffer.height = buffer.full_height = f.height;
    session.reset(params,buffer);
    session.start();
    session.wait();
    if (session.progress.get_error()) throw std::runtime_error(session.progress.get_error_message());
    if (!result->ready) throw std::runtime_error("Cycles returned no Combined pass");
    return params.device.description;
}
} // namespace

extern "C" __declspec(dllexport) bool dve_cycles_render_v2(
        const dve_cycles::Frame* frame, float* rgba, char* status, int capacity) {
    try {
        const auto adapter = renderFrame(*frame, rgba);
        std::snprintf(status,capacity,"%s",adapter.c_str());
        return true;
    } catch (const std::exception& e) {
        std::snprintf(status,capacity,"%s",e.what());
    } catch (...) {
        std::snprintf(status,capacity,"Cycles rendering failed");
    }
    return false;
}
