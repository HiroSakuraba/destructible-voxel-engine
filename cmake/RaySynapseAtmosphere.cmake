# Build the DVE variant in the binary tree. Only the D3D12 resolve uses
# these SRVs, independently of ray-query geometry and scene descriptors.
get_target_property(_rs_sources engine-device SOURCES)
get_target_property(_rs_dir engine-device SOURCE_DIR)
set(_rs_original "${_rs_dir}/transport.cpp")
set(_rs_variant "${CMAKE_CURRENT_BINARY_DIR}/dve-rs-transport.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_rs_original}")
file(READ "${_rs_original}" _rs_code)
function(dve_rs_replace anchor replacement)
    string(FIND "${_rs_code}" "${anchor}" first)
    string(FIND "${_rs_code}" "${anchor}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
        message(FATAL_ERROR "Incompatible RaySynapse host transport. See docs/RENDERING_OPTIONS.md for the supported revision.")
    endif()
    string(REPLACE "${anchor}" "${replacement}" patched "${_rs_code}")
    set(_rs_code "${patched}" PARENT_SCOPE)
endfunction()

# The SDK's general-purpose custom geometry resolve requires raster and
# opaque inputs. This program reads completed colour, depth and motion only.
dve_rs_replace([=[if (request.enabled) {
        frame.ambientExposure]=] [=[if (request.enabled || request.parameters[8].w == 46173.f) {
        frame.ambientExposure]=])
# The SDK also checks a generated feature matrix twice. A weather-only
# program never asks for Effects::resolve. Keep the tracing checks active
# and omit the geometry resolve flag only for that exact resource layout.
dve_rs_replace([=[constexpr PictureLayerName layerNames[] = {]=]
[=[bool dveWeather(const Quality& q) {
    const auto* p=q.resolve;
    return p && q.tracing==Tracing::required && p->textures.size()==6 &&
        p->textures[3].width==256 && p->textures[3].height==128 &&
        p->textures[4].width==144 && p->textures[4].height==24 &&
        p->textures[5].width==144 && p->textures[5].height==24 &&
        p->samplers.size()==1 && p->samplers[0]==ResolveSampler::linearRepeat;
}
auto dveOptions(const Quality& q) {
    auto options=detail::rasterOptions(q);
    if (dveWeather(q)) options[detail::Option::Quality_resolve]=false;
    return options;
}
constexpr PictureLayerName layerNames[] = {]=])
dve_rs_replace("preparedOptions = detail::rasterOptions(quality);" "preparedOptions = dveOptions(quality);")
dve_rs_replace("rasterOptions(quality).check();" "dveOptions(quality).check();")
dve_rs_replace([=[if (!quality.photometric || quality.tracing != Tracing::raster || quality.atmosphere)
            throw std::invalid_argument("Custom resolve requires photometric raster without atmosphere");]=]
[=[if (!quality.photometric || (quality.tracing != Tracing::raster && !dveWeather(quality)) || quality.atmosphere)
            throw std::invalid_argument("Custom resolve requires photometric raster without atmosphere");]=])
file(CONFIGURE OUTPUT "${_rs_variant}" CONTENT "${_rs_code}" @ONLY)
list(FIND _rs_sources "transport.cpp" _rs_index)
if(_rs_index EQUAL -1)
    list(FIND _rs_sources "${_rs_original}" _rs_index)
endif()
if(_rs_index EQUAL -1)
    message(FATAL_ERROR "Cannot locate the RaySynapse transport translation unit")
endif()
list(REMOVE_AT _rs_sources ${_rs_index})
list(APPEND _rs_sources "${_rs_variant}")
set_property(TARGET engine-device PROPERTY SOURCES "${_rs_sources}")
set_source_files_properties("${_rs_variant}" TARGET_DIRECTORY engine-device PROPERTIES INCLUDE_DIRECTORIES "${_rs_dir}")
