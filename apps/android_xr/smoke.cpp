#include <android_native_app_glue.h>
#include <android/log.h>
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#include "dve/xr/openxr_vulkan.hpp"
#include "dve/xr/openxr_stereo_renderer.hpp"
#include "dve/xr/openxr_events.hpp"
#include "dve/xr/openxr_configuration.hpp"
#include "dve/xr/projection.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace {
using namespace dve::xr;
constexpr const char* tag = "DVE-XR";
constexpr float nearPlane = 0.05f;

void require(bool succeeded, const std::string& message) {
    if (!succeeded) throw std::runtime_error(message);
}
void xr_check(XrResult result, const char* operation) {
    if (XR_FAILED(result)) throw std::runtime_error(std::string(operation) + " " + std::to_string(result));
}
void vk_check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) throw std::runtime_error(std::string(operation) + " " + std::to_string(result));
}
template<class T>
T resolve(XrInstance instance, const char* name) {
    PFN_xrVoidFunction function{};
    xr_check(xrGetInstanceProcAddr(instance, name, &function), name);
    require(function != nullptr, name);
    return reinterpret_cast<T>(function);
}

struct Smoke final : EyeRenderer {
    XrInstance instance{};
    XrSystemId system{};
    VkInstance vkInstance{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandPool pool{};
    VkCommandBuffer command{};
    VkFence fence{};
    VkRenderPass pass{};
    SessionHandle session;
    XrSpace space{};
    struct Eye {
        SwapchainHandle swapchain;
        std::vector<VkImageView> views;
        std::vector<VkFramebuffer> frames;
    };
    std::array<Eye,2> eyes;
    std::array<EyeTarget,2> targets{};
    unsigned visibleEyes = 3U;
    std::array<EyeBounds,2> bounds{};
    std::array<std::array<float,16>,2> projections{};
    Representation detail = Representation::DetailedMesh;
    std::string error;

    ~Smoke() {
        if (device) vkDeviceWaitIdle(device);
        for (auto& eye : eyes) {
            for (auto framebuffer : eye.frames) vkDestroyFramebuffer(device, framebuffer, nullptr);
            for (auto view : eye.views) vkDestroyImageView(device, view, nullptr);
            if (eye.swapchain.acquired()) {
                if (!eye.swapchain.release(error) && eye.swapchain.wait(0, error) == WaitResult::Ready)
                    eye.swapchain.release(error);
            }
            if (!eye.swapchain.close(error))
                __android_log_print(ANDROID_LOG_ERROR, tag, "%s", error.c_str());
        }
        if (space) xrDestroySpace(space);
        if (!session.close(error)) __android_log_print(ANDROID_LOG_ERROR, tag, "%s", error.c_str());
        if (device) {
            vkDestroyRenderPass(device, pass, nullptr);
            vkDestroyFence(device, fence, nullptr);
            vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (vkInstance) vkDestroyInstance(vkInstance, nullptr);
        if (instance) xrDestroyInstance(instance);
    }

    void initialize(ANativeActivity& activity) {
        XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        loader.applicationVM = activity.vm;
        loader.applicationContext = activity.clazz;
        const auto init = resolve<PFN_xrInitializeLoaderKHR>(XR_NULL_HANDLE, "xrInitializeLoaderKHR");
        xr_check(init(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader)), "initialize loader");
        XrInstanceCreateInfoAndroidKHR android{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
        android.applicationVM = activity.vm;
        android.applicationActivity = activity.clazz;
        const char* extensions[]{XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
                                 XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
        XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
        info.next = &android;
        std::strcpy(info.applicationInfo.applicationName, "DVE Stereo Test");
        info.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,0);
        info.enabledExtensionCount = 2;
        info.enabledExtensionNames = extensions;
        xr_check(xrCreateInstance(&info, &instance), "create instance");
        XrSystemGetInfo hmd{XR_TYPE_SYSTEM_GET_INFO};
        hmd.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        xr_check(xrGetSystem(instance, &hmd, &system), "get HMD");
        const VulkanFunctions functions{
            resolve<PFN_xrGetVulkanGraphicsRequirements2KHR>(instance,"xrGetVulkanGraphicsRequirements2KHR"),
            resolve<PFN_xrCreateVulkanInstanceKHR>(instance,"xrCreateVulkanInstanceKHR"),
            resolve<PFN_xrGetVulkanGraphicsDevice2KHR>(instance,"xrGetVulkanGraphicsDevice2KHR"),
            resolve<PFN_xrCreateVulkanDeviceKHR>(instance,"xrCreateVulkanDeviceKHR")};
        XrGraphicsRequirementsVulkan2KHR requirements{};
        require(vulkan_requirements(instance, system, functions, requirements, error), error);
        constexpr auto version = XR_MAKE_VERSION(1,1,0);
        require(requirements.minApiVersionSupported <= version && requirements.maxApiVersionSupported >= version,
                "Vulkan 1.1 required");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        create.pApplicationInfo = &app;
        require(vulkan_create_instance(instance, system, functions, vkGetInstanceProcAddr,
                                       create, nullptr, vkInstance, error), error);
        VkPhysicalDevice physical{};
        require(vulkan_select_device(instance, system, functions, vkInstance, physical, error), error);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        __android_log_print(ANDROID_LOG_INFO, tag, "GPU %s", properties.deviceName);
        uint32_t count{};
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
        uint32_t family = 0;
        while (family < count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
        require(family < count, "graphics queue unavailable");
        const float priority = 1;
        VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueInfo.queueFamilyIndex = family;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceInfo.queueCreateInfoCount = 1;
        deviceInfo.pQueueCreateInfos = &queueInfo;
        require(vulkan_create_device(instance, system, functions, vkGetInstanceProcAddr,
                                     physical, deviceInfo, nullptr, device, error), error);
        vkGetDeviceQueue(device, family, 0, &queue);
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = family;
        vk_check(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "command pool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = pool;
        allocate.commandBufferCount = 1;
        vk_check(vkAllocateCommandBuffers(device, &allocate, &command), "command buffer");
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vk_check(vkCreateFence(device, &fenceInfo, nullptr, &fence), "fence");
        XrGraphicsBindingVulkan2KHR binding{};
        require(vulkan_graphics_binding(vkInstance, physical, device, family, 0, binding, error), error);
        require(session.create(instance, system, &binding, {xrCreateSession, xrDestroySession}, error), error);
        XrReferenceSpaceCreateInfo local{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        local.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        local.poseInReferenceSpace.orientation.w = 1;
        xr_check(xrCreateReferenceSpace(session.get(), &local, &space), "local space");
        setup_targets();
    }

    void setup_targets() {
        std::array<XrViewConfigurationView,2> configs{};
        require(query_stereo_view_configuration(instance, system, xrEnumerateViewConfigurationViews,
                                                configs, error), error);
        int64_t selected{};
        require(choose_swapchain_format(session.get(), xrEnumerateSwapchainFormats,
            {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM},
            selected, error), error);
        const auto format = static_cast<VkFormat>(selected);
        VkAttachmentDescription color{};
        color.format = format;
        color.samples = VK_SAMPLE_COUNT_1_BIT;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference attachment{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &attachment;
        VkRenderPassCreateInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        render.attachmentCount = 1;
        render.pAttachments = &color;
        render.subpassCount = 1;
        render.pSubpasses = &subpass;
        vk_check(vkCreateRenderPass(device, &render, nullptr, &pass), "render pass");
        for (size_t i = 0; i < eyes.size(); ++i) {
            auto& eye = eyes[i];
            XrSwapchainCreateInfo swap{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            swap.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
            swap.format = selected;
            swap.width = configs[i].recommendedImageRectWidth;
            swap.height = configs[i].recommendedImageRectHeight;
            swap.arraySize = swap.faceCount = swap.mipCount = swap.sampleCount = 1;
            require(eye.swapchain.create(session.get(), swap, {xrCreateSwapchain, xrDestroySwapchain,
                xrAcquireSwapchainImage, xrWaitSwapchainImage, xrReleaseSwapchainImage}, error), error);
            targets[i] = {&eye.swapchain, {{0,0},{int32_t(swap.width),int32_t(swap.height)}},0};
            std::vector<XrSwapchainImageVulkan2KHR> images;
            require(vulkan_swapchain_images(eye.swapchain.get(), xrEnumerateSwapchainImages, images, error), error);
            __android_log_print(ANDROID_LOG_INFO, tag, "eye %zu %ux%u format %d images %zu",
                                i, swap.width, swap.height, int(format), images.size());
            eye.views.reserve(images.size());
            eye.frames.reserve(images.size());
            for (const auto& image : images) {
                VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                view.image = image.image;
                view.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view.format = format;
                view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
                VkImageView handle{};
                vk_check(vkCreateImageView(device, &view, nullptr, &handle), "image view");
                eye.views.push_back(handle);
                VkFramebufferCreateInfo frame{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
                frame.renderPass = pass;
                frame.attachmentCount = 1;
                frame.pAttachments = &handle;
                frame.width = swap.width;
                frame.height = swap.height;
                frame.layers = 1;
                VkFramebuffer framebuffer{};
                vk_check(vkCreateFramebuffer(device, &frame, nullptr, &framebuffer), "framebuffer");
                eye.frames.push_back(framebuffer);
            }
        }
    }
    bool prepare_stereo(const StereoViews& stereo, const std::array<EyeTarget,2>& output,
                        std::string& message) override {
        const std::array<XrExtent2Di,2> sizes{output[0].imageRect.extent,output[1].imageRect.extent};
        if (!stereo_bounds(stereo.views, sizes, {0,0,-2}, 0.15f, bounds)) {
            message = "invalid eye pose";
            return false;
        }
        for (size_t i = 0; i < eyes.size(); ++i)
            if (!vulkan_projection(stereo.views[i].fov, nearPlane, 100, projections[i], message))
                return false;
        visibleEyes = stereo_visibility(bounds, nearPlane, 100);
        if (!visibleEyes) return true;
        // The marker uses two screen patterns to expose the shared LOD state.
        const Candidate coarse{Representation::MeshLod, 0.001f, true};
        detail = select_representation(bounds, nearPlane, &coarse, 1, detail);
        return true;
    }

    void draw_marker(uint32_t eye, VkExtent2D size) {
        const auto& p = bounds[eye].center;
        const auto& m = projections[eye];
        if (p.z >= -nearPlane) return;
        const float x = (m[0]*p.x + m[8]*p.z)/-p.z;
        const float y = (m[5]*p.y + m[9]*p.z)/-p.z;
        if (std::abs(x)>1 || std::abs(y)>1) return;
        const int cx = int((x+1)*0.5f*size.width);
        const int cy = int((y+1)*0.5f*size.height);
        const int r = int(std::clamp(0.05f*m[0]*size.width/-p.z, 2.f, 256.f));
        auto rectangle = [&](int halfWidth, int halfHeight, VkClearColorValue color) {
            const int l = std::max(0,cx-halfWidth);
            const int t = std::max(0,cy-halfHeight);
            const int w = std::min(int(size.width),cx+halfWidth)-l;
            const int h = std::min(int(size.height),cy+halfHeight)-t;
            if (w <= 0 || h <= 0) return;
            VkClearAttachment clear{};
            clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            clear.clearValue.color = color;
            VkClearRect rect{{{l,t},{uint32_t(w),uint32_t(h)}},0,1};
            vkCmdClearAttachments(command,1,&clear,1,&rect);
        };
        rectangle(r,r,{{0.03f,0.7f,0.5f,1}});
        if (detail == Representation::DetailedMesh) {
            rectangle(r,2,{{1,1,1,1}});
            rectangle(2,r,{{1,1,1,1}});
        }
    }

    bool draw_eye(uint32_t eye, uint32_t index, const XrView&, const EyeTarget& target,
                  std::string& message) override {
        if (index >= eyes[eye].frames.size()) {
            message = "swapchain image out of range";
            return false;
        }
        try {
            vk_check(vkResetCommandBuffer(command,0), "reset command");
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vk_check(vkBeginCommandBuffer(command,&begin), "begin command");
            VkClearValue background{};
            background.color = {{0.015f,0.04f,0.09f,1}};
            VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            render.renderPass = pass;
            render.framebuffer = eyes[eye].frames[index];
            const auto size = target.imageRect.extent;
            render.renderArea.extent = {uint32_t(size.width),uint32_t(size.height)};
            render.clearValueCount = 1;
            render.pClearValues = &background;
            vkCmdBeginRenderPass(command,&render,VK_SUBPASS_CONTENTS_INLINE);
            if (visibleEyes & (1U << eye)) draw_marker(eye, render.renderArea.extent);
            vkCmdEndRenderPass(command);
            vk_check(vkEndCommandBuffer(command), "end command");
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &command;
            vk_check(vkResetFences(device,1,&fence), "reset fence");
            vk_check(vkQueueSubmit(queue,1,&submit,fence), "submit eye");
            vk_check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX), "wait eye");
            return true;
        } catch (const std::exception& failure) {
            message = failure.what();
            return false;
        }
    }

    void run(android_app& app) {
        StereoRenderer stereo(session.get(), space, xrLocateViews, targets, *this);
        OpenXrDriver driver(session.get(), {xrBeginSession,xrEndSession,xrWaitFrame,xrBeginFrame,xrEndFrame},
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, XR_ENVIRONMENT_BLEND_MODE_OPAQUE, stereo);
        SessionLoop loop(driver);
        unsigned frames = 0;
        while (!app.destroyRequested && !loop.terminal()) {
            android_poll_source* source = nullptr;
            if (ALooper_pollOnce(loop.running() ? 0 : 20, nullptr, nullptr,
                                reinterpret_cast<void**>(&source)) >= 0 && source)
                source->process(&app,source);
            if (app.destroyRequested) break;
            EventReport events;
            require(pump_openxr_events(instance,session.get(),xrPollEvent,loop,32,events,error),error);
            if (events.budgetExhausted || !loop.running()) continue;
            const auto outcome = loop.frame(error);
            if (outcome == FrameOutcome::Failed) {
                if (stereo.tracking_unavailable() && error == "OpenXR stereo tracking unavailable") continue;
                throw std::runtime_error(error);
            }
            if (outcome == FrameOutcome::Submitted && ++frames % 120 == 0)
                __android_log_print(ANDROID_LOG_INFO,tag,"submitted %u stereo frames, detail %d",
                                    frames,int(detail));
        }
    }
};
}

void android_main(android_app* app) {
    try {
        Smoke smoke;
        smoke.initialize(*app->activity);
        smoke.run(*app);
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR,tag,"%s",e.what());
    }
    ANativeActivity_finish(app->activity);
    while (!app->destroyRequested) {
        android_poll_source* source = nullptr;
        if (ALooper_pollOnce(-1,nullptr,nullptr,reinterpret_cast<void**>(&source)) >= 0 && source)
            source->process(app,source);
    }
}
