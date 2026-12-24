#include "dve/render/image_denoiser.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace dve::render {
namespace {

bool fail(std::string* error, std::string why) { if (error != nullptr) *error = std::move(why); return false; }

// The part of the C interface of Open Image Denoise 3 that is used here (include/OpenImageDenoise/oidn.h)
using Handle = void*;
enum Format : int { kFloat = 1, kFloat3 = 3 };
constexpr int kDefaultDevice = 0;
struct Api {
    Handle (*newDevice)(int){};
    void (*commitDevice)(Handle){};
    int (*getDeviceError)(Handle, const char**){};
    int (*getDeviceInt)(Handle, const char*){};
    void (*releaseDevice)(Handle){};
    Handle (*newBuffer)(Handle, std::size_t){};
    void (*writeBuffer)(Handle, std::size_t, std::size_t, const void*){};
    void (*readBuffer)(Handle, std::size_t, std::size_t, void*){};
    void (*releaseBuffer)(Handle){};
    Handle (*newFilter)(Handle, const char*){};
    void (*setFilterImage)(Handle, const char*, Handle, int, std::size_t, std::size_t, std::size_t, std::size_t, std::size_t){};
    void (*unsetFilterParam)(Handle, const char*){};
    void (*setFilterBool)(Handle, const char*, bool){};
    void (*setFilterFloat)(Handle, const char*, float){};
    void (*setFilterFloat2)(Handle, const char*, float, float){};
    void (*commitFilter)(Handle){};
    void (*executeFilter)(Handle){};
    void (*releaseFilter)(Handle){};
};

#if defined(_WIN32)
constexpr std::array kNames{"OpenImageDenoise.dll"};
// Only from a full path, so that a file of this name elsewhere is never picked up
void* open_library(const std::filesystem::path& file) {
    constexpr DWORD where = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS; HMODULE library = LoadLibraryExW(file.c_str(), nullptr, where);
    // The library opens its device part itself, but would look for what that needs beside the program: open it first, from its own folder
    if (library != nullptr) (void)LoadLibraryExW((file.parent_path() / L"OpenImageDenoise_device_sycl.dll").c_str(), nullptr, where);
    return reinterpret_cast<void*>(library);
}
void* symbol(void* library, const char* name) { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name)); }
std::filesystem::path program_folder() { std::wstring name(32768U, L'\0'); name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()))); return std::filesystem::path(name).parent_path(); }
#else
constexpr std::array kNames{"libOpenImageDenoise.so.3", "libOpenImageDenoise.so", "libOpenImageDenoise.dylib"};
void* open_library(const std::filesystem::path& file) { return dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL); }
void* symbol(void* library, const char* name) { return dlsym(library, name); }
std::filesystem::path program_folder() { std::error_code ignored; return std::filesystem::read_symlink("/proc/self/exe", ignored).parent_path(); }
#endif

std::string folder_from_environment() {
#if defined(_WIN32)
    char* value = nullptr; std::size_t size = 0; std::string out; if (_dupenv_s(&value, &size, "DVE_OIDN_DIR") == 0 && value != nullptr) out = value; std::free(value); return out;
#else
    const char* value = std::getenv("DVE_OIDN_DIR"); return value != nullptr ? value : "";
#endif
}

} // namespace

struct ImageDenoiser::Impl {
    Api api; Handle device{}; std::string version; double milliseconds{};
    struct Image { const char* name; int channels; };
    // A filter and the memory its images live in; both stay while the size does
    struct Filter { Handle filter{}, memory{}; std::size_t width{}, height{}, outWidth{}, outHeight{}, bytes{}; bool exposed{}; };
    Filter still, moving;

    void drop(Filter& f) { if (f.filter != nullptr) api.releaseFilter(f.filter); if (f.memory != nullptr) api.releaseBuffer(f.memory); f = {}; }
    ~Impl() { if (device != nullptr) { drop(still); drop(moving); api.releaseDevice(device); } } // the library itself stays loaded: its threads may still be ending

    bool fine(std::string* error) { const char* text = nullptr; if (api.getDeviceError(device, &text) == 0) return true; return fail(error, std::string("Open Image Denoise: ") + (text != nullptr ? text : "unknown problem")); }

    bool prepare(Filter& f, const char* type, std::span<const Image> images, std::size_t w, std::size_t h, std::size_t ow, std::size_t oh, std::string* error) {
        if (f.filter != nullptr && f.width == w && f.height == h && f.outWidth == ow && f.outHeight == oh) return true;
        drop(f); f.width = w; f.height = h; f.outWidth = ow; f.outHeight = oh; std::size_t at = 0;
        for (const Image& i : images) f.bytes += w * h * static_cast<std::size_t>(i.channels) * sizeof(float);
        f.memory = api.newBuffer(device, f.bytes + ow * oh * sizeof(Float3)); f.filter = api.newFilter(device, type); if (f.memory == nullptr || f.filter == nullptr) { (void)fine(error); drop(f); return false; }
        for (const Image& i : images) { api.setFilterImage(f.filter, i.name, f.memory, i.channels == 3 ? kFloat3 : kFloat, w, h, at, 0U, 0U); at += w * h * static_cast<std::size_t>(i.channels) * sizeof(float); }
        api.setFilterImage(f.filter, "output", f.memory, kFloat3, ow, oh, at, 0U, 0U); return true;
    }
    bool run(Filter& f, float exposure, std::span<Float3> output, std::string* error) {
        if (exposure > 0.0F) { api.setFilterFloat(f.filter, "exposure", exposure); f.exposed = true; } else if (f.exposed) { api.unsetFilterParam(f.filter, "exposure"); f.exposed = false; }
        api.commitFilter(f.filter); if (!fine(error)) { drop(f); return false; }
        const auto start = std::chrono::steady_clock::now(); api.executeFilter(f.filter); milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        api.readBuffer(f.memory, f.bytes, output.size_bytes(), output.data()); if (!fine(error)) { drop(f); return false; } return true;
    }
};

ImageDenoiser::ImageDenoiser(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
ImageDenoiser::~ImageDenoiser() = default;
const std::string& ImageDenoiser::version() const noexcept { return impl_->version; }
double ImageDenoiser::last_milliseconds() const noexcept { return impl_->milliseconds; }

std::unique_ptr<ImageDenoiser> ImageDenoiser::create(const std::filesystem::path& folder, std::string* error) {
    static_assert(sizeof(Float3) == 3U * sizeof(float));
    std::vector<std::filesystem::path> places; if (!folder.empty()) places.push_back(folder); else { if (const std::string named = folder_from_environment(); !named.empty()) places.emplace_back(named); places.push_back(program_folder() / "oidn"); }
    void* library = nullptr; std::string looked;
    for (const auto& place : places) for (const char* name : kNames) { std::error_code ignored; const auto file = std::filesystem::absolute(place / name, ignored); if (library == nullptr && std::filesystem::exists(file, ignored)) library = open_library(file); }
    for (const auto& place : places) looked += (looked.empty() ? "" : ", ") + place.string();
    if (library == nullptr) { fail(error, "Open Image Denoise was not found, or did not load, in: " + looked + " (see docs/IMAGE_DENOISER.md)"); return nullptr; }
    auto impl = std::make_unique<Impl>(); Api& a = impl->api; std::string missing;
    const auto get = [&](auto& to, const char* name) { to = reinterpret_cast<std::remove_reference_t<decltype(to)>>(symbol(library, name)); if (to == nullptr && missing.empty()) missing = name; };
    get(a.newDevice, "oidnNewDevice"); get(a.commitDevice, "oidnCommitDevice"); get(a.getDeviceError, "oidnGetDeviceError"); get(a.getDeviceInt, "oidnGetDeviceInt"); get(a.releaseDevice, "oidnReleaseDevice");
    get(a.newBuffer, "oidnNewBuffer"); get(a.writeBuffer, "oidnWriteBuffer"); get(a.readBuffer, "oidnReadBuffer"); get(a.releaseBuffer, "oidnReleaseBuffer"); get(a.newFilter, "oidnNewFilter"); get(a.setFilterImage, "oidnSetFilterImage"); get(a.unsetFilterParam, "oidnUnsetFilterParam");
    get(a.setFilterBool, "oidnSetFilterBool"); get(a.setFilterFloat, "oidnSetFilterFloat"); get(a.setFilterFloat2, "oidnSetFilterFloat2"); get(a.commitFilter, "oidnCommitFilter"); get(a.executeFilter, "oidnExecuteFilter"); get(a.releaseFilter, "oidnReleaseFilter");
    if (!missing.empty()) { fail(error, "this Open Image Denoise has no " + missing + "; version 3 is needed"); return nullptr; }
    impl->device = a.newDevice(kDefaultDevice);
    if (impl->device == nullptr) { const char* text = nullptr; (void)a.getDeviceError(nullptr, &text); fail(error, std::string("Open Image Denoise has no device to run on: ") + (text != nullptr ? text : "unknown problem")); return nullptr; }
    a.commitDevice(impl->device); if (!impl->fine(error)) return nullptr;
    const int major = a.getDeviceInt(impl->device, "versionMajor"); impl->version = std::to_string(major) + '.' + std::to_string(a.getDeviceInt(impl->device, "versionMinor")) + '.' + std::to_string(a.getDeviceInt(impl->device, "versionPatch"));
    if (major != 3) { fail(error, "Open Image Denoise " + impl->version + " was found; version 3 is needed"); return nullptr; }
    return std::unique_ptr<ImageDenoiser>(new ImageDenoiser(std::move(impl)));
}

bool ImageDenoiser::denoise(const DenoiseImages& in, std::span<Float3> output, float exposure, std::string* error) {
    const std::size_t w = in.width, h = in.height, n = w * h; if (n == 0U || in.color.size() != n || in.albedo.size() != n || in.normal.size() != n || output.size() != n) return fail(error, "the images to denoise must all have the size of the picture");
    if (!(exposure >= 0.0F) || !std::isfinite(exposure)) return fail(error, "the exposure for the denoiser must be 0 or more");
    static constexpr std::array<Impl::Image, 3> kImages{{{"color", 3}, {"albedo", 3}, {"normal", 3}}}; auto& f = impl_->still; if (!impl_->prepare(f, "RTViewportSpatialDenoise", kImages, w, h, w, h, error)) return false;
    std::size_t at = 0; for (const auto& image : {in.color, in.albedo, in.normal}) { impl_->api.writeBuffer(f.memory, at, image.size_bytes(), image.data()); at += image.size_bytes(); }
    return impl_->run(f, exposure, output, error);
}

bool ImageDenoiser::denoise(const DenoiseFrame& in, std::span<Float3> output, float exposure, std::string* error) {
    const std::size_t w = in.width, h = in.height, n = w * h, ow = in.outputWidth, oh = in.outputHeight;
    if (n == 0U || in.color.size() != n || in.diffuseAlbedo.size() != n || in.specularAlbedo.size() != n || in.normal.size() != n || in.roughness.size() != n || in.depth.size() != n || in.motion.size() != n || output.size() != ow * oh) return fail(error, "the images to denoise must all have the size of the picture");
    if (ow < w || oh < h || ow > 3U * w || oh > 3U * h) return fail(error, "the denoiser enlarges 1 to 3 times");
    if (!(std::abs(in.jitterX) <= 0.5F) || !(std::abs(in.jitterY) <= 0.5F)) return fail(error, "the camera may be moved by at most half a pixel between frames");
    if (!(exposure >= 0.0F) || !std::isfinite(exposure)) return fail(error, "the exposure for the denoiser must be 0 or more");
    static constexpr std::array<Impl::Image, 7> kImages{{{"color", 3}, {"diffuseAlbedo", 3}, {"specularAlbedo", 3}, {"normal", 3}, {"motion", 3}, {"roughness", 1}, {"depth", 1}}}; auto& f = impl_->moving; if (!impl_->prepare(f, "RTViewportTemporalDenoiseUpscale", kImages, w, h, ow, oh, error)) return false;
    std::size_t at = 0; for (const auto& image : {in.color, in.diffuseAlbedo, in.specularAlbedo, in.normal, in.motion}) { impl_->api.writeBuffer(f.memory, at, image.size_bytes(), image.data()); at += image.size_bytes(); }
    for (const auto& image : {in.roughness, in.depth}) { impl_->api.writeBuffer(f.memory, at, image.size_bytes(), image.data()); at += image.size_bytes(); }
    impl_->api.setFilterFloat2(f.filter, "jitterOffset", in.jitterX, in.jitterY);
    // The filter is kept between frames, so say so every time or a restart would stick
    impl_->api.setFilterBool(f.filter, "resetHistory", in.restart);
    return impl_->run(f, exposure, output, error);
}

} // namespace dve::render
