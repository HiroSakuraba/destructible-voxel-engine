#pragma once
#include "dve/rhi/vulkan_device.hpp"
#include <array>
#include <memory>
#include <string_view>

namespace dve::player {
struct XeFrame {
    rhi::VulkanNativeTexture color, velocity, depth, output;
    std::array<float,2> jitter;
    bool reset{};
};

struct XeSS : rhi::VulkanRequirements {
    virtual bool resize(const rhi::VulkanNativeHandles&, unsigned width, unsigned height,
                        unsigned& inputWidth, unsigned& inputHeight, std::string& error) = 0;
    virtual bool execute(void* commands, const XeFrame&, std::string& error) = 0;
};
std::unique_ptr<XeSS> load_xess(std::string_view quality, std::string& error);
}
