#include "rtp_volume_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <thread>

#include "dve/render/atmosphere.hpp"
#include "dve/render/blackbody.hpp"
#include "dve/render/scene_lighting.hpp"

namespace dve::player {
namespace {

constexpr float kMaximumSteps = 128.0F;

RtpFloat4 rgb(Float3 value, float w = 0.0F) noexcept { return {value.x, value.y, value.z, w}; }

std::uint32_t to_half(float value) noexcept {
    value = std::clamp(value, 0.0F, 65504.0F);
    if (value < 6.103515625e-5F) return static_cast<std::uint32_t>(value * 16777216.0F + 0.5F);
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value) + 0x1000U;
    return std::min((bits >> 13U) - (112U << 10U), 0x7BFFU);
}

std::uint32_t to_unorm(float value, float top) noexcept {
    return static_cast<std::uint32_t>(std::clamp(value, 0.0F, 1.0F) * top + 0.5F);
}

struct CellSample { float density{}, flame{}, kelvin{}, sun{}, sky{}; };

CellSample sample_cells(const rtp::RtpVolumeView& v, float x, float y, float z) noexcept {
    const auto axis = [](float position, std::uint32_t size, std::uint32_t& low, std::uint32_t& high) {
        position = std::clamp(position - 0.5F, 0.0F, static_cast<float>(size - 1U));
        low = static_cast<std::uint32_t>(position);
        high = std::min(low + 1U, size - 1U);
        return position - static_cast<float>(low);
    };
    std::array<std::uint32_t, 2> ix{}, iy{}, iz{};
    const float tx = axis(x, v.gridX, ix[0], ix[1]), ty = axis(y, v.gridY, iy[0], iy[1]), tz = axis(z, v.gridZ, iz[0], iz[1]);
    CellSample sum;
    for (std::size_t corner = 0U; corner < 8U; ++corner) {
        const std::size_t cx = corner & 1U, cy = (corner >> 1U) & 1U, cz = corner >> 2U;
        const float weight = (cx != 0U ? tx : 1.0F - tx) * (cy != 0U ? ty : 1.0F - ty) * (cz != 0U ? tz : 1.0F - tz);
        const std::size_t i = (static_cast<std::size_t>(iz[cz]) * v.gridY + iy[cy]) * v.gridX + ix[cx];
        sum.density += weight * v.density[i];
        sum.flame += weight * v.flame[i];
        sum.kelvin += weight * v.tempK[i];
        sum.sun += weight * v.sunLight[i];
        sum.sky += weight * v.skyLight[i];
    }
    return sum;
}

Float3 lookup_blackbody(const RtpVolumeConstants& c, float kelvin) noexcept {
    if (!(kelvin > c.extinction[2])) return {};
    const float position = std::min((kelvin - c.extinction[2]) / c.extinction[3], 1.0F) * 95.0F;
    const std::size_t low = std::min(static_cast<std::size_t>(position), std::size_t{94});
    const float t = position - static_cast<float>(low);
    const RtpFloat4 &a = c.blackbody[low], &b = c.blackbody[low + 1U];
    return {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t)};
}

} // namespace

RtpVolumeConstants make_rtp_volume_constants(const rtp::RtpVolumeView& volume, const RenderEnvironment& environment) {
    RtpVolumeConstants c;
    const float cell = (volume.worldMax[0] - volume.worldMin[0]) / static_cast<float>(std::max(volume.gridX, 1U));
    c.cameraPosition[3] = kMaximumSteps;
    c.boundsMinimumCell = {volume.worldMin[0], volume.worldMin[1], volume.worldMin[2], cell};
    c.boundsMaximumEmission = {volume.worldMax[0], volume.worldMax[1], volume.worldMax[2],
                               volume.combustionEnabled ? volume.emissionScale : 0.0F};
    const std::size_t lights = volume.receiveFlameLight ? std::min(volume.lights.size(), rtp::kMaximumFlameLights) : 0U;
    c.gridLights = {volume.gridX, volume.gridY, volume.gridZ, static_cast<std::uint32_t>(lights)};
    c.extinction = {volume.smokeExtinction, volume.flameExtinction, render::kBlackbodyTableMinimumKelvin,
                    render::kBlackbodyTableMaximumKelvin - render::kBlackbodyTableMinimumKelvin};
    c.smokeAlbedo = {volume.smokeAlbedo[0], volume.smokeAlbedo[1], volume.smokeAlbedo[2], 0.0F};
    c.flameGlow = {volume.flameGlow[0], volume.flameGlow[1], volume.flameGlow[2], 0.0F};
    c.sunRadiance = rgb(render::sun_irradiance(environment));
    const float ambient = environment.globalIlluminationMode == GlobalIlluminationMode::Off
        ? 0.0F : environment.globalIlluminationIntensity;
    c.skyRadiance = rgb(multiply(render::sky_irradiance(environment, {0.0F, 1.0F, 0.0F}), ambient));
    c.groundRadiance = rgb(multiply(render::sky_irradiance(environment, {0.0F, -1.0F, 0.0F}), ambient));
    for (std::size_t i = 0U; i < lights; ++i) {
        const rtp::RtpFlameLight& light = volume.lights[i];
        c.lightPositionRadius[i] = {light.position[0], light.position[1], light.position[2], light.radius};
        c.lightIntensity[i] = {light.intensity[0], light.intensity[1], light.intensity[2], -2.0F};
    }
    c.sunDirection=rgb(normalize(environment.sunDirection));
    // Match the scene's linear light units and candle timing. Rank by
    // contribution at the plume. Area emitters use a softened point.
    const Float3 middle{(volume.worldMin[0]+volume.worldMax[0])*.5F,
                        (volume.worldMin[1]+volume.worldMax[1])*.5F,
                        (volume.worldMin[2]+volume.worldMax[2])*.5F};
    std::vector<std::pair<float,const SceneLight*>> candidates;
    if(volume.receiveSceneLight) for(const auto& l:environment.lights) {
        const float rank=l.intensity*std::max({l.color.x,l.color.y,l.color.z})/
                         (.04F+length_squared(subtract(l.positionMeters,middle)));
        if(rank>0) candidates.emplace_back(rank,&l);
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    for(const auto& candidate:candidates) {
        if(c.gridLights[3]>=lights+8U) break;
        const auto& l=*candidate.second;
        const unsigned i=c.gridLights[3]++;
        const bool spot=l.kind==SceneLightKind::Spot;
        const bool area=l.kind==SceneLightKind::Quad || l.kind==SceneLightKind::Disc;
        const float radius=area ? .25F*std::sqrt(length_squared(l.edgeU)+length_squared(l.edgeV)) : .12F;
        c.lightPositionRadius[i]=rgb(l.positionMeters,std::max(radius,.01F));
        c.lightIntensity[i]=rgb(multiply(l.color,l.intensity*render::candle_light_multiplier(l,environment.lightingTimeSeconds)),
                                spot?std::cos(l.outerConeRadians):-2.F);
        if(spot) c.lightAxis[i]=rgb(normalize(l.direction),std::cos(l.innerConeRadians));
    }
    const render::BlackbodyTable& table = render::blackbody_table();
    static_assert(render::kBlackbodyTableSize == 96U);
    for (std::size_t i = 0U; i < table.size(); ++i) c.blackbody[i] = rgb(table[i]);
    return c;
}

void pack_rtp_volume_cells(const rtp::RtpVolumeView& volume, std::vector<std::uint32_t>& words) {
    const std::size_t count = volume.valid() ? volume.density.size() : 0U;
    words.resize(count * 2U);
    for (std::size_t i = 0U; i < count; ++i) {
        words[i * 2U] = to_half(volume.density[i]) | (to_half(volume.flame[i]) << 16U);
        words[i * 2U + 1U] = to_unorm(volume.tempK[i] / 4096.0F, 65535.0F) |
                             (to_unorm(volume.sunLight[i], 255.0F) << 16U) | (to_unorm(volume.skyLight[i], 255.0F) << 24U);
    }
}

void append_rtp_particles(const rtp::RtpVolumeView& volume,const std::array<float,16>& m,
                          unsigned width,unsigned height,RtpVolumeConstants& c,std::vector<std::uint32_t>& words) {
    c.tiles={};
    if(volume.particles.empty() || !width || !height) return;
    using Record=std::array<float,16>;
    std::vector<Record> records;
    const auto project=[&](const std::array<float,3>& p) {
        const auto f=[&](unsigned r){return m[r]*p[0]+m[r+4]*p[1]+m[r+8]*p[2]+m[r+12];};
        const float w=f(3);
        if(!(w>.01F)) return RtpFloat4{};
        return RtpFloat4{(.5F+.5F*f(0)/w)*width,(.5F+.5F*f(1)/w)*height,w,f(2)/w};
    };
    const float focal=.5F*height*std::sqrt(m[1]*m[1]+m[5]*m[5]+m[9]*m[9]);
    for(const auto& p:volume.particles) {
        const auto a=project(p.center),b=project(p.tail);
        if(a[2]<=0 || b[2]<=0 || a[3]<0 || a[3]>1 || p.opacity<=0 || p.radius<=0) continue;
        const float r=std::max(.75F,p.radius*focal/a[2]);
        Float3 d{p.center[0]-c.cameraPosition[0],p.center[1]-c.cameraPosition[1],p.center[2]-c.cameraPosition[2]};
        Record v{a[0],a[1],b[0],b[1],p.center[0],p.center[1],p.center[2],std::sqrt(length_squared(d)),
                 p.color[0],p.color[1],p.color[2],p.opacity,r,p.emission,static_cast<float>(p.kind),p.radius};
        if(std::ranges::all_of(v,[](float x){return std::isfinite(x);})) records.push_back(v);
    }
    if(records.empty()) return;
    std::stable_sort(records.begin(),records.end(),[](const Record& a,const Record& b){return a[7]<b[7];});
    const unsigned nx=(width+15)/16,ny=(height+15)/16;
    std::vector<std::vector<unsigned>> bins(nx*ny);
    for(unsigned i=0;i<records.size();++i) {
        const auto& v=records[i];
        const auto tile=[](float x,unsigned n){return static_cast<unsigned>(std::clamp(std::floor(x/16.F),0.F,float(n)));};
        const unsigned x0=tile(std::min(v[0],v[2])-v[12],nx),x1=tile(std::max(v[0],v[2])+v[12]+16,nx);
        const unsigned y0=tile(std::min(v[1],v[3])-v[12],ny),y1=tile(std::max(v[1],v[3])+v[12]+16,ny);
        for(unsigned y=y0;y<y1;++y) for(unsigned x=x0;x<x1;++x) bins[y*nx+x].push_back(i);
    }
    c.tiles={static_cast<unsigned>(words.size()),nx,0,static_cast<unsigned>(records.size())};
    words.resize(words.size()+2*bins.size());
    for(unsigned i=0;i<bins.size();++i) {
        words[c.tiles[0]+2*i]=static_cast<unsigned>(words.size());
        words[c.tiles[0]+2*i+1]=static_cast<unsigned>(bins[i].size());
        words.insert(words.end(),bins[i].begin(),bins[i].end());
    }
    c.tiles[2]=static_cast<unsigned>(words.size());
    for(const auto& item:records) for(float x:item) words.push_back(std::bit_cast<unsigned>(x));
}

std::uint64_t composite_rtp_volume_hdr(const rtp::RtpVolumeView& volume, const render::PolygonCamera& camera,
                                       const RenderEnvironment& environment, render::PolygonRenderTarget& target,
                                       float metersPerUnit, std::uint32_t threadCount) {
    if (!volume.valid() || !target.valid() || !(metersPerUnit > 0.0F) || !(camera.farPlane > camera.nearPlane)) return 0U;
    const RtpVolumeConstants c = make_rtp_volume_constants(volume, environment);
    const Float3 origin = multiply(camera.position, metersPerUnit);
    const Float3 forward = normalize(subtract(camera.target, camera.position));
    Float3 right = normalize(Float3{forward.y * camera.up.z - forward.z * camera.up.y,
                                    forward.z * camera.up.x - forward.x * camera.up.z,
                                    forward.x * camera.up.y - forward.y * camera.up.x});
    if (!(length(right) > 0.5F)) right = {1.0F, 0.0F, 0.0F};
    const Float3 up{right.y * forward.z - right.z * forward.y, right.z * forward.x - right.x * forward.z,
                    right.x * forward.y - right.y * forward.x};
    const float tanHalf = std::tan(camera.verticalFieldOfViewRadians * 0.5F);
    const float aspect = static_cast<float>(target.width) / static_cast<float>(target.height);
    const float cell = c.boundsMinimumCell[3];

    const auto shade_pixel = [&](std::uint32_t x, std::uint32_t y) -> bool {
        const std::size_t pixel = static_cast<std::size_t>(y) * target.width + x;
        const float nx = (2.0F * (static_cast<float>(x) + 0.5F) / static_cast<float>(target.width) - 1.0F) * tanHalf * aspect;
        const float ny = (1.0F - 2.0F * (static_cast<float>(y) + 0.5F) / static_cast<float>(target.height)) * tanHalf;
        const Float3 direction = normalize(add(forward, add(multiply(right, nx), multiply(up, ny))));
        float enter = 0.0F, leave = 1.0e9F;
        const std::array<float, 3> o{origin.x, origin.y, origin.z}, d{direction.x, direction.y, direction.z};
        for (std::size_t i = 0U; i < 3U; ++i) {
            const float inverse = 1.0F / (std::abs(d[i]) < 1.0e-7F ? 1.0e-7F : d[i]);
            const float a = (volume.worldMin[i] - o[i]) * inverse, b = (volume.worldMax[i] - o[i]) * inverse;
            enter = std::max(enter, std::min(a, b));
            leave = std::min(leave, std::max(a, b));
        }
        if (target.depth[pixel] < 1.0F) {
            const float cameraZ = camera.nearPlane + target.depth[pixel] * (camera.farPlane - camera.nearPlane);
            leave = std::min(leave, cameraZ * std::sqrt(1.0F + nx * nx + ny * ny) * metersPerUnit);
        }
        if (!(leave > enter)) return false;
        const float steps = std::clamp(std::ceil((leave - enter) / (0.75F * cell)), 1.0F, kMaximumSteps);
        const float stride = (leave - enter) / steps;
        float transmittance = 1.0F;
        Float3 light{};
        for (float step = 0.5F; step < steps && transmittance > 0.004F; step += 1.0F) {
            const Float3 p = add(origin, multiply(direction, enter + step * stride));
            const CellSample s = sample_cells(volume, (p.x - volume.worldMin[0]) / cell, (p.y - volume.worldMin[1]) / cell,
                                              (p.z - volume.worldMin[2]) / cell);
            const float smoke = s.density * c.extinction[0], flame = s.flame * c.extinction[1];
            const float extinction = smoke + flame;
            if (extinction < 1.0e-4F) continue;
            // Isotropic single scattering plus two softer octaves standing in for light that
            // scattered more than once, so thick smoke is not black inside.
            const float soft = std::sqrt(s.sun);
            const float sun = 0.25F * (s.sun + 0.5F * soft + 0.25F * std::sqrt(soft));
            Float3 incoming{};
            incoming = add(incoming, multiply({c.sunRadiance[0], c.sunRadiance[1], c.sunRadiance[2]}, sun));
            incoming = add(incoming, multiply({c.skyRadiance[0], c.skyRadiance[1], c.skyRadiance[2]}, 0.5F * s.sky));
            incoming = add(incoming, multiply({c.groundRadiance[0], c.groundRadiance[1], c.groundRadiance[2]}, 0.25F + 0.25F * s.sky));
            for (std::uint32_t i = 0U; i < c.gridLights[3]; ++i) {
                const RtpFloat4& q = c.lightPositionRadius[i];
                const Float3 delta=subtract(p,{q[0],q[1],q[2]});
                const float squared=length_squared(delta)+q[3]*q[3];
                const auto& axis=c.lightAxis[i];
                const float outer=c.lightIntensity[i][3];
                const float cone=outer < -1.F ? 1.F : std::clamp((dot(delta,{axis[0],axis[1],axis[2]})/
                    std::sqrt(std::max(length_squared(delta),1.e-8F))-outer)/std::max(axis[3]-outer,1.e-5F),0.F,1.F);
                incoming = add(incoming, multiply({c.lightIntensity[i][0], c.lightIntensity[i][1], c.lightIntensity[i][2]},
                                                  cone * 0.25F * std::numbers::inv_pi_v<float> / std::max(squared,1.e-8F)));
            }
            const Float3 glow = multiply(lookup_blackbody(c, s.kelvin), c.boundsMaximumEmission[3]);
            const float keep = std::exp(-extinction * stride);
            const float share = transmittance * (1.0F - keep) / extinction;
            // Burning soot also scatters a small fraction of incident light.
            const auto channel = [&](float in, float hot, float albedo, float cold) {
                return share * (smoke * (albedo * in + (1.0F - albedo) * hot) + flame * (hot + cold + .04F * in));
            };
            light.x += channel(incoming.x, glow.x, c.smokeAlbedo[0], c.flameGlow[0]);
            light.y += channel(incoming.y, glow.y, c.smokeAlbedo[1], c.flameGlow[1]);
            light.z += channel(incoming.z, glow.z, c.smokeAlbedo[2], c.flameGlow[2]);
            transmittance *= keep;
        }
        if (transmittance >= 1.0F) return false;
        Float4& colour = target.hdrColor[pixel];
        colour = {colour.x * transmittance + light.x, colour.y * transmittance + light.y,
                  colour.z * transmittance + light.z, colour.w};
        if (render::RenderPassBuffers& passes = target.passes; passes.enabled) {
            for (std::vector<Float3>* pass : {&passes.directDiffuse, &passes.directSpecular, &passes.indirectDiffuse,
                                              &passes.indirectSpecular, &passes.emission, &passes.transmission,
                                              &passes.background, &passes.fog})
                (*pass)[pixel] = multiply((*pass)[pixel], transmittance);
            passes.fog[pixel] = add(passes.fog[pixel], light);
        }
        return true;
    };

    const std::uint32_t threads = std::clamp(threadCount == 0U ? std::max(1U, std::thread::hardware_concurrency()) : threadCount,
                                             1U, std::min(16U, target.height));
    std::vector<std::uint64_t> changed(threads, 0U);
    const auto rows = [&](std::uint32_t worker) {
        // Interleaved rows: a plume rarely covers the frame evenly.
        for (std::uint32_t y = worker; y < target.height; y += threads)
            for (std::uint32_t x = 0U; x < target.width; ++x) changed[worker] += shade_pixel(x, y) ? 1U : 0U;
    };
    std::vector<std::thread> workers;
    for (std::uint32_t i = 1U; i < threads; ++i) workers.emplace_back(rows, i);
    rows(0U);
    for (std::thread& worker : workers) worker.join();
    std::uint64_t total = 0U;
    for (const std::uint64_t count : changed) total += count;
    return total;
}

void append_flame_lights(const rtp::RtpVolumeView& volume, std::vector<SceneLight>& lights) {
    for (const rtp::RtpFlameLight& flame : volume.lights) {
        const float peak = std::max({flame.intensity[0], flame.intensity[1], flame.intensity[2]});
        if (!(peak > 1.0e-4F) || lights.size() >= kMaximumSceneLights) continue;
        SceneLight light;
        light.positionMeters = {flame.position[0], flame.position[1], flame.position[2]};
        light.color = {flame.intensity[0] / peak, flame.intensity[1] / peak, flame.intensity[2] / peak};
        light.intensity = peak;
        lights.push_back(light);
    }
}

} // namespace dve::player
