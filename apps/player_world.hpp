#pragma once
#include "dve/content_source.hpp"
#include "dve/hdri.hpp"
#include "dve/render_environment.hpp"
#if defined(DVE_PLAYER_HAVE_CYCLES)
#include "../src/player/cycles/cycles_renderer.hpp"
#endif
#include <cmath>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace dve::player {
struct WorldOptions {
    std::string file;
    std::optional<float> strength, rotation;
    std::optional<bool> sun;
    bool specified() const { return !file.empty() || strength || rotation || sun; }
};

struct PlayerWorld {
    std::shared_ptr<const Hdri> map;
    bool sun=true;

    void apply(RenderEnvironment& e) const {
        if (!map) return;
        e.hdri=map;
        e.skyMode=SkyMode::Colors;
        e.studioLamps=e.jewelLamps=e.lightBox=false;
        // The colour sky's default fill gain would dim surfaces on DVE CPU
        // and Vulkan a second time relative to the measured world radiance.
        static const float defaultFill=RenderEnvironment{}.globalIlluminationIntensity;
        if (e.globalIlluminationIntensity==defaultFill) e.globalIlluminationIntensity=1;
        // Hemisphere fallback for effects without a directional sky lookup.
        e.skyColor=map->diffuse({0,1,0});
        e.groundColor=map->diffuse({0,-1,0});
        if (!sun) {
            e.sunIntensity=0;
            e.sunColor={};
            e.sunDisc=0;
            if (e.lightKind==RenderEnvironment::LightKind::Sunlight ||
                e.lightKind==RenderEnvironment::LightKind::Moonlight) e.lightKind=RenderEnvironment::LightKind::Scene;
        }
    }

    static PlayerWorld load(const ContentSource& content,const WorldOptions& opt) {
        constexpr std::uint64_t limit=512ULL*1024*1024;
        std::string path=opt.file;
        float strength=1,rotation=0;
        bool sun=true;
        std::vector<std::byte> data;
        if (!path.empty()) {
            // Only an explicit CLI path may refer outside the content source.
            std::ifstream file(std::filesystem::u8path(path),std::ios::binary|std::ios::ate);
            const auto length=file.tellg();
            if (!file || length<=0 || std::uint64_t(length)>limit)
                throw std::runtime_error("Cannot open panorama or size exceeds 512 MiB: "+path);
            data.resize(std::size_t(length));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size())))
                throw std::runtime_error("Cannot read panorama: "+path);
        } else if (content.exists("world.dveworld")) {
            const auto text=content.read_text("world.dveworld",nullptr,4096);
            if (!text) throw std::runtime_error("Cannot read world.dveworld");
            std::istringstream in(*text);
            std::string magic,toggle,extra;
            int version=0;
            if (!(in>>magic>>version>>std::quoted(path)>>strength>>rotation>>toggle) ||
                magic!="DVE_WORLD" || version!=1 || path.empty() || strength<0 ||
                !std::isfinite(strength) || !std::isfinite(rotation) ||
                (toggle!="on" && toggle!="off") || in>>extra)
                throw std::runtime_error("Expected DVE_WORLD 1 quoted-path strength rotation-degrees sun-on-or-off");
            sun=toggle=="on";
            auto bytes=content.read(path,nullptr,limit);
            if (!bytes) throw std::runtime_error("Cannot read panorama from game content: "+path);
            data=std::move(*bytes);
        } else {
            if (opt.specified()) throw std::runtime_error("HDR settings require --hdri or world.dveworld");
            return {};
        }

        EnvironmentImage2D image;
        if (data.size()>=4 && data[0]==std::byte{0x76} && data[1]==std::byte{0x2f} &&
            data[2]==std::byte{0x31} && data[3]==std::byte{0x01}) {
#if defined(DVE_PLAYER_HAVE_CYCLES)
            image=read_world_exr(data);
#else
            throw std::runtime_error("EXR panorama requires the Windows Cycles plugin. Use Radiance .hdr here.");
#endif
        } else image=read_radiance_hdr(data);
        return {Hdri::make(std::move(image),opt.strength.value_or(strength),opt.rotation.value_or(rotation)),
                opt.sun.value_or(sun)};
    }
};
} // namespace dve::player
