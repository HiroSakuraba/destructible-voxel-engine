#include "xess.hpp"
#if defined(DVE_HAVE_XESS)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan.h>
#include <xess/xess_vk.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#endif

namespace dve::player {
#if defined(DVE_HAVE_XESS)
namespace {
bool check(xess_result_t result, const char* operation, std::string& error) {
    if (result < 0) {
        error = std::string(operation)+" failed with XeSS status "+std::to_string(result);
        return false;
    }
    if (result > 0) std::fprintf(stderr,"%s XeSS warning %d\n",operation,int(result));
    return true;
}

void merge(std::vector<const char*>& extensions, const char* const* names, uint32_t count) {
    for (uint32_t i=0; i<count; ++i)
        if (std::none_of(extensions.begin(),extensions.end(),
            [&](const char* name) {return std::strcmp(name,names[i])==0;})) extensions.push_back(names[i]);
}

xess_vk_image_view_info image(const rhi::VulkanNativeTexture& t, VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT) {
    return {static_cast<VkImageView>(t.imageView),static_cast<VkImage>(t.image),
            {aspect,0,1,0,1},static_cast<VkFormat>(t.vkFormat),t.width,t.height};
}

struct IntelXeSS final : XeSS {
    HMODULE dll{};
    xess_context_handle_t context{};
    xess_quality_settings_t quality{};
    decltype(&xessVKGetRequiredInstanceExtensions) instanceExtensions{};
    decltype(&xessVKGetRequiredDeviceExtensions) deviceExtensions{};
    decltype(&xessVKGetRequiredDeviceFeatures) deviceFeatures{};
    decltype(&xessVKCreateContext) create{};
    decltype(&xessVKInit) initialize{};
    decltype(&xessGetInputResolution) resolution{};
    decltype(&xessVKExecute) dispatch{};
    decltype(&xessDestroyContext) destroy{};

    ~IntelXeSS() override {
        if (context) destroy(context);
        if (dll) FreeLibrary(dll);
    }

    bool load(std::string_view mode, std::string& error) {
        if (mode=="aa") quality=XESS_QUALITY_SETTING_AA;
        else if (mode=="ultra-quality-plus") quality=XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS;
        else if (mode=="ultra-quality") quality=XESS_QUALITY_SETTING_ULTRA_QUALITY;
        else if (mode=="quality") quality=XESS_QUALITY_SETTING_QUALITY;
        else if (mode=="balanced") quality=XESS_QUALITY_SETTING_BALANCED;
        else if (mode=="performance") quality=XESS_QUALITY_SETTING_PERFORMANCE;
        else if (mode=="ultra-performance") quality=XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
        else {error="Unknown XeSS quality"; return false;}
        std::wstring exe(32768,L'\0');
        const DWORD n=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
        if (!n || n>=exe.size()) {error="Cannot locate XeSS runtime directory"; return false;}
        exe.resize(n);
        const auto path=std::filesystem::path(exe).parent_path()/L"xess"/L"libxess.dll";
        dll=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) {
            error="Cannot load xess/libxess.dll beside the player (Windows "+std::to_string(GetLastError())+")";
            return false;
        }
        const auto bind=[&]<typename T>(T& target, const char* name) {
            const auto proc=GetProcAddress(dll,name);
            if (!proc) {error=std::string("XeSS runtime is missing ")+name; return false;}
            static_assert(sizeof(proc)==sizeof(target));
            std::memcpy(&target,&proc,sizeof(proc));
            return true;
        };
        return bind(instanceExtensions,"xessVKGetRequiredInstanceExtensions") &&
               bind(deviceExtensions,"xessVKGetRequiredDeviceExtensions") &&
               bind(deviceFeatures,"xessVKGetRequiredDeviceFeatures") &&
               bind(create,"xessVKCreateContext") && bind(initialize,"xessVKInit") &&
               bind(resolution,"xessGetInputResolution") && bind(dispatch,"xessVKExecute") &&
               bind(destroy,"xessDestroyContext");
    }

    bool instance_requirements(uint32_t& minimum, std::vector<const char*>& list, std::string& error) override {
        const char* const* names{};
        uint32_t count{};
        if (!check(instanceExtensions(&count,&names,&minimum),"xessVKGetRequiredInstanceExtensions",error)) return false;
        merge(list,names,count);
        return true;
    }

    bool device_requirements(void* instance, void* adapter, void*& features,
                             std::vector<const char*>& list, std::string& error) override {
        auto vk=static_cast<VkInstance>(instance);
        auto gpu=static_cast<VkPhysicalDevice>(adapter);
        const char* const* names{};
        uint32_t count{};
        if (!check(deviceExtensions(vk,gpu,&count,&names),"xessVKGetRequiredDeviceExtensions",error)) return false;
        merge(list,names,count);
        return check(deviceFeatures(vk,gpu,&features),"xessVKGetRequiredDeviceFeatures",error);
    }

    bool resize(const rhi::VulkanNativeHandles& handles, unsigned width, unsigned height,
                unsigned& inputWidth, unsigned& inputHeight, std::string& error) override {
        if (!context && !check(create(static_cast<VkInstance>(handles.instance),
            static_cast<VkPhysicalDevice>(handles.physicalDevice),static_cast<VkDevice>(handles.device),
            &context),"xessVKCreateContext",error)) return false;
        xess_vk_init_params_t params{};
        params.outputResolution={width,height};
        params.qualitySetting=quality;
        params.initFlags=XESS_INIT_FLAG_LDR_INPUT_COLOR;
        xess_2d_t input{};
        if (!check(initialize(context,&params),"xessVKInit",error) ||
            !check(resolution(context,&params.outputResolution,quality,&input),"xessGetInputResolution",error))
            return false;
        if (!input.x || !input.y || input.x>width || input.y>height) {
            error="Invalid XeSS input resolution"; return false;
        }
        inputWidth=input.x;
        inputHeight=input.y;
        return true;
    }

    bool execute(void* commands, const XeFrame& frame, std::string& error) override {
        xess_vk_execute_params_t p{};
        p.colorTexture=image(frame.color);
        p.depthTexture=image(frame.depth,VK_IMAGE_ASPECT_DEPTH_BIT);
        p.velocityTexture=image(frame.velocity);
        p.outputTexture=image(frame.output);
        p.inputWidth=frame.color.width;
        p.inputHeight=frame.color.height;
        p.resetHistory=frame.reset;
        p.exposureScale=1.f;
        p.jitterOffsetX=frame.jitter[0];
        p.jitterOffsetY=frame.jitter[1];
        return check(dispatch(context,static_cast<VkCommandBuffer>(commands),&p),"xessVKExecute",error);
    }
};
} // namespace
#endif

std::unique_ptr<XeSS> load_xess(std::string_view quality, std::string& error) {
#if defined(DVE_HAVE_XESS)
    auto sdk=std::make_unique<IntelXeSS>();
    if (sdk->load(quality,error)) return sdk;
#else
    (void)quality;
    error="XeSS requires a Windows Vulkan build configured with DVE_XESS_ROOT";
#endif
    return {};
}
} // namespace dve::player
