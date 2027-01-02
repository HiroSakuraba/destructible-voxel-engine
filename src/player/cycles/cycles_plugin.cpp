// Native Cycles 5.3 reference renderer. Built in the standalone Cycles
// project to keep its build options and dependencies out of the DVE build.
#include "cycles_api.hpp"
#include "device/device.h"
#include "scene/camera.h"
#include "scene/integrator.h"
#include "scene/light.h"
#include "scene/image.h"
#include "scene/image_loader.h"
#include "util/image_metadata.h"
#include <cstring>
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
#include <cstdlib>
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

#include "cycles_nodes.hpp"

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
        // A connected texture overrides this fallback. Respect the blend
        // mode even for a constant colour or when maps are disabled.
        bsdf->set_alpha(m.cutoff < -1.f ? 1.f :
                        m.cutoff < 0.f ? m.alpha : float(m.alpha >= m.cutoff));
        bsdf->set_emission_color(vec(m.emission));
        bsdf->set_emission_strength(1.f);
        textureGraph(scene,*graph,bsdf,source,m);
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
    textureCoordinates(*mesh,source);
    mesh->tag_triangles_modified();
    mesh->tag_shader_modified();
    mesh->tag_smooth_modified();
    return mesh;
}

#include "cycles_session.hpp"
} // namespace

extern "C" __declspec(dllexport) void dve_cycles_destroy_v3(void* handle) {
    delete static_cast<State*>(handle);
}

extern "C" __declspec(dllexport) bool dve_cycles_render_v3(
        void** handle,const dve_cycles::Frame* frame,float* rgba,dve_cycles::Stats* stats,
        char* status,int capacity) {
    try {
        auto* state=static_cast<State*>(*handle);
        if (!state || !state->layout.matches(*frame)) {
            delete state;
            *handle=nullptr;
            *handle=state=new State(*frame);
        } else stats->reused=1;
        state->render(*frame,rgba,*stats);
        std::snprintf(status,capacity,"%s",state->params.device.description.c_str());
        return true;
    } catch (const std::exception& e) {
        std::snprintf(status,capacity,"%s",e.what());
    } catch (...) {
        std::snprintf(status,capacity,"Cycles rendering failed");
    }
    dve_cycles_destroy_v3(*handle);
    *handle=nullptr;
    return false;
}
