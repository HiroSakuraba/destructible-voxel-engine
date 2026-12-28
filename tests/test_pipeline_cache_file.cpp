#include "dve/rhi/pipeline_cache_file.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace dve::rhi::pso;
namespace {
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
std::vector<std::byte> sample(const Identity& id) {
    std::vector<std::byte> blob(256U);
    write32(blob,0U,32U); // VkPipelineCacheHeaderVersionOne.headerSize
    write32(blob,4U,1U);  // headerVersionOne
    write32(blob,8U,id.vendor);
    write32(blob,12U,id.device);
    for(std::size_t i=0;i<id.uuid.size();++i)
        blob[16U+i]=static_cast<std::byte>(id.uuid[i]);
    for(std::size_t i=32U;i<blob.size();++i)
        blob[i]=static_cast<std::byte>((i*39U+7U)&255U);
    return blob;
}
void test() {
    Identity gpu{0x10deU,0x1234U,0x9988U,0x401000U,{}};
    for(std::size_t i=0;i<gpu.uuid.size();++i)
        gpu.uuid[i]=static_cast<std::uint8_t>(i*13U+9U);
    const auto source=sample(gpu);
    std::vector<std::byte> encoded,decoded,loaded;
    check(encode(gpu,source,encoded),"cannot encode valid cache");
    check(encoded.size()==kEnvelopeBytes+source.size(),"envelope length incorrect");
    check(decode(encoded,gpu,decoded)&&decoded==source,"cache roundtrip failed");
    auto fail=[](const std::vector<std::byte>& bytes,const Identity& id) {
        std::vector<std::byte> output{std::byte{1}};
        check(!decode(bytes,id,output)&&output.empty(),"bad cache accepted or data retained");
    };
    auto mismatch=gpu;++mismatch.vendor;fail(encoded,mismatch);
    mismatch=gpu;++mismatch.device;fail(encoded,mismatch);
    mismatch=gpu;++mismatch.driver;fail(encoded,mismatch);
    mismatch=gpu;++mismatch.api;fail(encoded,mismatch);
    mismatch=gpu;mismatch.uuid[4U]^=0x40U;fail(encoded,mismatch);
    for(const std::size_t cut:{0U,1U,12U,31U,63U,64U,65U,80U,90U,319U}) {
        if(cut<encoded.size())fail({encoded.begin(),encoded.begin()+static_cast<std::ptrdiff_t>(cut)},gpu);
    }
    auto bytes=encoded;bytes[120U]^=std::byte{1};fail(bytes,gpu); // FNV
    bytes=encoded;bytes[8U]^=std::byte{1};fail(bytes,gpu); // envelope version
    bytes=encoded;bytes[56U]^=std::byte{1};fail(bytes,gpu); // reserved
    bytes=encoded;bytes[64U+4U]^=std::byte{1};fail(bytes,gpu); // Vulkan header version
    bytes=encoded;bytes[64U+8U]^=std::byte{1};fail(bytes,gpu); // Vulkan vendor
    bytes=encoded;bytes[64U+16U]^=std::byte{1};fail(bytes,gpu); // Vulkan UUID
    bytes=encoded;write32(bytes,44U,999999U);fail(bytes,gpu);
    bytes=encoded;bytes.push_back(std::byte{1});fail(bytes,gpu);
    bytes.assign(kMaximumDriverCacheBytes+kEnvelopeBytes+1U,std::byte{0});
    fail(bytes,gpu); // oversized hostile input
    bytes=source;write32(bytes,0U,8U);
    check(!encode(gpu,bytes,decoded)&&decoded.empty(),"invalid Vulkan header encoded");
    bytes=source;write32(bytes,4U,2U);
    check(!encode(gpu,bytes,decoded)&&decoded.empty(),"unknown Vulkan header version encoded");
    const auto dir=std::filesystem::temp_directory_path()/
       ("dve-psocache-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto path=dir/"nested"/"cache.bin";
    check(!load(path,gpu,loaded),"nonexistent cache loaded");
    check(save(path,gpu,source),"cannot atomically save cache");
    check(load(path,gpu,loaded)&&loaded==source,"cannot reload exact cache");
    mismatch=gpu;++mismatch.driver;
    check(!load(path,mismatch,loaded)&&loaded.empty(),"driver mismatch loaded from disk");
    // A second save to an existing destination must never corrupt the old
    // cache if the OS doesn't support atomic rename-overwrite.
    check(save(path,gpu,source),"cannot atomically replace an existing valid cache");
    check(load(path,gpu,loaded)&&loaded==source,"second save corrupted the cache");
    std::error_code ec;
    std::filesystem::remove_all(dir,ec);

    // Reading the cache back while another compile lands in it: the fetch is refused for
    // want of room (VK_INCOMPLETE) and must be asked again, not silently save nothing.
    std::vector<std::byte> fetched;
    int asks = 0;
    const auto grows_once = [&](std::size_t* size, std::byte* data) {
        ++asks;
        if (data == nullptr) { *size = asks < 3 ? 64U : 96U; return CacheFetch::Success; }
        if (*size < 96U) { *size = 96U; return CacheFetch::Incomplete; }
        for (std::size_t i = 0; i < 96U; ++i) data[i] = static_cast<std::byte>(i);
        *size = 96U;
        return CacheFetch::Success;
    };
    check(fetch_driver_cache(grows_once, fetched) && fetched.size() == 96U &&
          fetched[95] == static_cast<std::byte>(95), "grown cache was not fetched on the retry");
    const auto shrinks = [](std::size_t* size, std::byte* data) {
        if (data == nullptr) { *size = 128U; return CacheFetch::Success; }
        for (std::size_t i = 0; i < 40U; ++i) data[i] = std::byte{7};
        *size = 40U;
        return CacheFetch::Success;
    };
    check(fetch_driver_cache(shrinks, fetched) && fetched.size() == 40U,
          "cache that shrank while being read was not trimmed");
    int incomplete_fetches = 0;
    const auto always_grows = [&](std::size_t* size, std::byte* data) {
        if (data == nullptr) { *size = 64U; return CacheFetch::Success; }
        ++incomplete_fetches;
        *size = 128U;
        return CacheFetch::Incomplete;
    };
    check(!fetch_driver_cache(always_grows, fetched) && fetched.empty() &&
          incomplete_fetches > 1 && incomplete_fetches <= 4,
          "cache that never stops growing was not given up on, bounded");
    const auto refused = [](std::size_t*, std::byte*) { return CacheFetch::Failed; };
    check(!fetch_driver_cache(refused, fetched) && fetched.empty(), "refused cache fetch accepted");
    const auto oversized = [](std::size_t* size, std::byte*) {
        *size = kMaximumDriverCacheBytes + 1U;
        return CacheFetch::Success;
    };
    check(!fetch_driver_cache(oversized, fetched) && fetched.empty(), "oversized cache fetch accepted");
}
}
int main(){try{test();std::cout<<"PSO-1 cache validation PASS\n";return 0;}
catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
