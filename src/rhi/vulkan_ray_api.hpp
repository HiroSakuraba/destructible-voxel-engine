#pragma once
// The part of VK_KHR_acceleration_structure, VK_KHR_ray_query and buffer addresses that the renderer uses.
#include "vulkan_loader_api.hpp"

#if defined(_WIN32)
#define DVE_VKAPI_CALL __stdcall
#else
#define DVE_VKAPI_CALL
#endif

namespace dve::rhi::vk {

using AccelerationStructure = std::uint64_t; using DeviceAddress = std::uint64_t;
inline constexpr StructureType StructureTypeMemoryAllocateFlagsInfo = 1000060000, StructureTypePhysicalDeviceFeatures2 = 1000059000, StructureTypePhysicalDeviceProperties2 = 1000059001;
inline constexpr StructureType StructureTypeBufferDeviceAddressInfo = 1000244001, StructureTypeBufferDeviceAddressFeatures = 1000257000, StructureTypeRayQueryFeatures = 1000348013;
inline constexpr StructureType StructureTypeAccelerationBuild = 1000150000, StructureTypeAccelerationAddress = 1000150002, StructureTypeAccelerationInstances = 1000150004, StructureTypeAccelerationTriangles = 1000150005;
inline constexpr StructureType StructureTypeAccelerationGeometry = 1000150006, StructureTypeWriteAcceleration = 1000150007, StructureTypeAccelerationFeatures = 1000150013, StructureTypeAccelerationProperties = 1000150014;
inline constexpr StructureType StructureTypeAccelerationCreate = 1000150017, StructureTypeAccelerationSizes = 1000150020;
inline constexpr BufferUsageFlags BufferUsageDeviceAddressBit = 0x00020000U, BufferUsageAccelerationInputBit = 0x00080000U, BufferUsageAccelerationStorageBit = 0x00100000U;
inline constexpr DescriptorType DescriptorTypeAccelerationStructure = 1000150000;

struct MemoryAllocateFlagsInfo { StructureType sType; const void* pNext; std::uint32_t flags; std::uint32_t deviceMask; };
struct BufferDeviceAddressInfo { StructureType sType; const void* pNext; Buffer buffer; };
struct BufferDeviceAddressFeatures { StructureType sType; void* pNext; Bool32 bufferDeviceAddress; Bool32 captureReplay; Bool32 multiDevice; };
struct AccelerationFeatures { StructureType sType; void* pNext; Bool32 accelerationStructure; Bool32 captureReplay; Bool32 indirectBuild; Bool32 hostCommands; Bool32 updateAfterBind; };
struct RayQueryFeatures { StructureType sType; void* pNext; Bool32 rayQuery; };
struct PhysicalDeviceFeatures2 { StructureType sType; void* pNext; PhysicalDeviceFeatures features; };
struct AccelerationProperties { StructureType sType; void* pNext; std::uint64_t maxGeometryCount, maxInstanceCount, maxPrimitiveCount; std::uint32_t perStage, perStageLater, perSet, perSetLater, scratchAlignment; };
struct PhysicalDeviceProperties2 { StructureType sType; void* pNext; PhysicalDeviceProperties properties; };
struct AccelerationTriangles { StructureType sType; const void* pNext; Format vertexFormat; DeviceAddress vertexData; DeviceSize vertexStride; std::uint32_t maxVertex; IndexType indexType; DeviceAddress indexData; DeviceAddress transformData; };
struct AccelerationInstances { StructureType sType; const void* pNext; Bool32 arrayOfPointers; DeviceAddress data; };
union AccelerationGeometryData { AccelerationTriangles triangles; AccelerationInstances instances; };
struct AccelerationGeometry { StructureType sType; const void* pNext; std::int32_t geometryType; AccelerationGeometryData geometry; std::uint32_t flags; };
struct AccelerationBuild { StructureType sType; const void* pNext; std::int32_t type; std::uint32_t flags; std::int32_t mode; AccelerationStructure source; AccelerationStructure destination; std::uint32_t geometryCount; const AccelerationGeometry* geometries; const AccelerationGeometry* const* geometryPointers; DeviceAddress scratch; };
struct AccelerationRange { std::uint32_t primitiveCount, primitiveOffset, firstVertex, transformOffset; };
struct AccelerationSizes { StructureType sType; void* pNext; DeviceSize structure, updateScratch, buildScratch; };
struct AccelerationCreate { StructureType sType; const void* pNext; std::uint32_t flags; Buffer buffer; DeviceSize offset; DeviceSize size; std::int32_t type; DeviceAddress address; };
struct AccelerationAddress { StructureType sType; const void* pNext; AccelerationStructure structure; };
struct WriteAcceleration { StructureType sType; const void* pNext; std::uint32_t count; const AccelerationStructure* structures; };
struct AccelerationInstance { float rows[12]; std::uint32_t indexAndMask; std::uint32_t recordAndFlags; std::uint64_t structure; };
static_assert(sizeof(AccelerationInstance) == 64U);

using PFN_GetPhysicalDeviceFeatures2 = void (DVE_VKAPI_CALL*)(PhysicalDevice, PhysicalDeviceFeatures2*);
using PFN_GetPhysicalDeviceProperties2 = void (DVE_VKAPI_CALL*)(PhysicalDevice, PhysicalDeviceProperties2*);
using PFN_GetBufferDeviceAddress = DeviceAddress (DVE_VKAPI_CALL*)(Device, const BufferDeviceAddressInfo*);
using PFN_CreateAccelerationStructure = Result (DVE_VKAPI_CALL*)(Device, const AccelerationCreate*, const void*, AccelerationStructure*);
using PFN_DestroyAccelerationStructure = void (DVE_VKAPI_CALL*)(Device, AccelerationStructure, const void*);
using PFN_GetAccelerationStructureBuildSizes = void (DVE_VKAPI_CALL*)(Device, std::int32_t, const AccelerationBuild*, const std::uint32_t*, AccelerationSizes*);
using PFN_GetAccelerationStructureDeviceAddress = DeviceAddress (DVE_VKAPI_CALL*)(Device, const AccelerationAddress*);
using PFN_CmdBuildAccelerationStructures = void (DVE_VKAPI_CALL*)(CommandBuffer, std::uint32_t, const AccelerationBuild*, const AccelerationRange* const*);

} // namespace dve::rhi::vk

#undef DVE_VKAPI_CALL
