// Native Cycles 5.3 reference renderer. Built in the standalone Cycles
// project to keep its build options and dependencies out of the DVE build.
#include "cycles_api.hpp"
#include "device/device.h"
#include "scene/camera.h"
#include "scene/film.h"
#include "scene/background.h"
#include "util/murmurhash.h"
#include <OpenEXR/ImfOutputFile.h>
#include <OpenEXR/ImfInputFile.h>
#include <OpenEXR/ImfIO.h>
#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfFrameBuffer.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfIntAttribute.h>
#include <OpenEXR/ImfFloatAttribute.h>
#include <OpenEXR/ImfStringAttribute.h>
#include <OpenEXR/ImfChromaticitiesAttribute.h>
#include <filesystem>
#include <map>
#include <random>
#include <set>
#include "scene/integrator.h"
#include "scene/light.h"
#include "scene/image.h"
#include "scene/image_loader.h"
#include "util/image_metadata.h"
#include <cstring>
#include "scene/mesh.h"
#include "scene/object.h"
#include "scene/pass.h"
#include "scene/pointcloud.h"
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

#include "cycles_film.hpp"

template<class Node>
void surface(Scene& scene, Shader* shader, unique_ptr<ShaderGraph> graph,
             Node* node, const char* socket) {
    graph->connect(node->output(socket), graph->output()->input("Surface"));
    shader->set_graph(std::move(graph));
    shader->tag_update(&scene);
}

#include "cycles_nodes.hpp"
#include "cycles_gas.hpp"
#include "cycles_particles.hpp"
#include "cycles_principled.hpp"

Mesh* geometry(Scene& scene, const api::Mesh& source, int index, MatteManifest* manifest, bool aovs) {
    auto* mesh = scene.create_node<Mesh>();
    array<Node*> materials;
    for (int i=0; i<source.materialCount; ++i) {
        auto* shader=materialShader(scene,source,source.materials[i],aovs);
        if (manifest) {
            std::string name=source.materialNames ? source.materialNames[i] : "";
            if (name.empty()) name="Material."+std::to_string(index)+"."+std::to_string(i);
            shader->name=ustring(name);
            manifest->names.insert(name);
        }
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

// The content source has already checked the pak entry or loose project path.
class WorldStream final : public exr::IStream {
    const char* bytes_;
    std::uint64_t length_,pos_=0;
public:
    WorldStream(const void* data,std::uint64_t length) : IStream("world.exr"),
        bytes_(static_cast<const char*>(data)),length_(length) {}
    bool read(char* dest,int n) override {
        if (n<0 || std::uint64_t(n)>length_-pos_) throw std::runtime_error("Truncated world EXR");
        std::memcpy(dest,bytes_+pos_,n);
        pos_+=n;
        return pos_<length_;
    }
    std::uint64_t tellg() override { return pos_; }
    std::int64_t size() override { return std::int64_t(length_); }
    void seekg(std::uint64_t pos) override {
        if (pos>length_) throw std::runtime_error("Invalid world EXR offset");
        pos_=pos;
    }
};
} // namespace

// Keep OpenEXR and all its dependencies in the optional DLL. The caller
// probes dimensions, allocates tightly packed RGB, then asks for the pixels.
extern "C" __declspec(dllexport) bool dve_cycles_exr_v9(
        const void* data,std::uint64_t length,int* width,int* height,void* rgb,char* status,int capacity) {
    try {
        WorldStream stream(data,length);
        exr::InputFile file(stream);
        const auto& header=file.header();
        const auto window=header.dataWindow();
        const auto w=std::int64_t(window.max.x)-window.min.x+1;
        const auto h=std::int64_t(window.max.y)-window.min.y+1;
        if (w<4 || h<2 || w>32768 || h>32768 || w*h>67108864)
            throw std::runtime_error("Expected an EXR panorama up to 64 megapixels");
        if (!rgb) {
            *width=int(w); *height=int(h);
            return true;
        }
        if (*width!=w || *height!=h) throw std::runtime_error("EXR changed while loading");
        exr::FrameBuffer buffer;
        const std::string prefix=header.channels().findChannel("R") ? "" : "ViewLayer.Combined.";
        for (int i=0;i<3;++i) {
            const std::string name=prefix+"RGB"[i];
            const auto* c=header.channels().findChannel(name);
            if (!c || c->xSampling!=1 || c->ySampling!=1)
                throw std::runtime_error("Expected full-resolution R, G, B in EXR panorama");
            buffer.insert(name,exr::Slice::Make(exr::FLOAT,static_cast<char*>(rgb)+i*sizeof(float),
                          window,3*sizeof(float),3*w*sizeof(float)));
        }
        file.setFrameBuffer(buffer);
        file.readPixels(window.min.y,window.max.y);
        return true;
    } catch (const std::exception& e) {
        std::snprintf(status,capacity,"%s",e.what());
    } catch (...) {
        std::snprintf(status,capacity,"Cannot read EXR panorama");
    }
    return false;
}

extern "C" __declspec(dllexport) void dve_cycles_destroy_v9(void* handle) {
    delete static_cast<State*>(handle);
}

extern "C" __declspec(dllexport) bool dve_cycles_render_v9(
        void** handle,const dve_cycles::Frame* frame,float* rgba,dve_cycles::Stats* stats,
        char* status,int capacity) {
    try {
        if (frame->particleCount<0 || (frame->particleCount && !frame->particles))
            throw std::runtime_error("Invalid Cycles particle array");
        const auto& gas=frame->gas;
        if (gas.cells ? (gas.x<1 || gas.y<1 || gas.z<1 || gas.x>512 || gas.y>512 || gas.z>512)
                      : (gas.x || gas.y || gas.z))
            throw std::runtime_error("Invalid Cycles gas grid");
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
    dve_cycles_destroy_v9(*handle);
    *handle=nullptr;
    return false;
}
