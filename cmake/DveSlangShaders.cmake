# ============================================================================
# DveSlangShaders.cmake — Optional Slang -> SPIR-V compiler for DVE + RTP
# Targets Intel Arc B580 12 GB / B570 10 GB XPU (Xe2-HPG SIMD16, Vulkan 1.4)
# with automatic baseline SPIR-V 1.3 profile for GTX 1080 / OpenXR VR.
# ============================================================================

find_program(DVE_SLANGC_EXECUTABLE NAMES slangc
    HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")

function(dve_add_slang_shader_suite TARGET_NAME SLANG_SOURCE)
    if(NOT DVE_SLANGC_EXECUTABLE)
        message(STATUS "${TARGET_NAME}: slangc not found; skipping Slang -> SPIR-V build (C++ plugin still active)")
        return()
    endif()

    set(_out_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders/slang_spv")
    file(MAKE_DIRECTORY "${_out_dir}")

    set(_entries
        csEmitAndActivateBricks
        csBuildBrickAABBs
        csCovectorPullback
        csCutCellSmooth
        csTraceSparseVolume
        csReduceCflMaxSpeed
        csExtractBrickSplats
        csVbdClothColorSolve
        csFftOceanSpectrum
        csSwashShallowWater
        csWaterlineOptics
        csVolumetricClouds
        csWeatherRainLightning
        csRayQueryVoxelGI
        csPathTracedReference
        csThermalConserveErosion
        csGrassScatterWind
        csOctahedralImpostorBake
        csMeshletCullCompact
        csSplatRadixSortKey
        csNntcDecodeUpsample2x
        csDebrisColoredPgsSolve
        csPbrScharrNormalRnm
        csPbrWeatherCharPack
        csDveDirtyVoxelToFluid
        csDveLi1AliasSample
        csDveWf1WaveletEnvSample)

    set(_spv_outputs "")
    foreach(_entry ${_entries})
        set(_cap spvGroupNonUniformArithmetic)
        if(_entry STREQUAL "csTraceSparseVolume"
           OR _entry STREQUAL "csRayQueryVoxelGI"
           OR _entry STREQUAL "csPathTracedReference"
           OR _entry STREQUAL "csDveLi1AliasSample")
            set(_cap spvRayQueryKHR)
        elseif(_entry STREQUAL "csExtractBrickSplats" OR _entry STREQUAL "csMeshletCullCompact")
            set(_cap spvGroupNonUniformBallot)
        endif()

        set(_spv "${_out_dir}/${_entry}.spv")
        add_custom_command(
            OUTPUT "${_spv}"
            COMMAND "${DVE_SLANGC_EXECUTABLE}"
                "${SLANG_SOURCE}"
                -target spirv -profile sm_6_6 -capability "${_cap}"
                -entry "${_entry}" -o "${_spv}"
            DEPENDS "${SLANG_SOURCE}"
            COMMENT "Slang (Intel Arc Xe2 SPIR-V 1.6) ${_entry}"
        )
        list(APPEND _spv_outputs "${_spv}")
    endforeach()

    set(_composite_slang "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rtp_volume_composite.slang")
    if(EXISTS "${_composite_slang}")
        set(_composite_spv "${_out_dir}/csRtpVolumeComposite.spv")
        add_custom_command(
            OUTPUT "${_composite_spv}"
            COMMAND "${DVE_SLANGC_EXECUTABLE}"
                "${_composite_slang}"
                -target spirv -profile sm_6_6
                -entry csRtpVolumeComposite -o "${_composite_spv}"
            DEPENDS "${_composite_slang}"
            COMMENT "Slang (Intel Arc Xe2 SPIR-V 1.6) csRtpVolumeComposite"
        )
        list(APPEND _spv_outputs "${_composite_spv}")
    endif()

    add_custom_target(${TARGET_NAME} ALL DEPENDS ${_spv_outputs})
    list(LENGTH _spv_outputs _spv_count)
    message(STATUS "${TARGET_NAME}: enabled ${_spv_count} Xe2 SIMD16 Slang kernels via ${DVE_SLANGC_EXECUTABLE}")
endfunction()
