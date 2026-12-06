# Backport of JoltPhysics 5.7.0's fix for MSVC Build Tools 14.52 with /fp:fast.
#
# Jolt 5.5/5.6 negate vector components by XOR-ing with a float constant of -0.0f
# (Quat::operator*, Quat::sMultiplyImaginary, Vec3::FlipSign, Vec4::FlipSign). Jolt compiles
# itself with /fp:fast on MSVC, and the new optimizations in MSVC 14.52 treat -0.0f as 0.0f
# there, so the XOR becomes a no-op: quaternion products and sign flips come out wrong and the
# simulation breaks (no wheel contacts, constraint anchors drifting apart, angular momentum
# blowing up). Jolt 5.7.0 builds the same masks from integer bit patterns (0x80000000) instead.
#
# The replacement produces bit-identical results on every compiler that honours -0.0f, so it is
# applied to the fetched Jolt source on all platforms: Linux and macOS behaviour, replay hashes
# and golden images do not change. The edit is idempotent (it only replaces the exact 5.5/5.6
# lines), so a cached FetchContent checkout that was already patched is left alone.

function(dve_patch_jolt_msvc_sign_masks jolt_source_dir)
    set(_dve_any_change FALSE)

    set(_quat "${jolt_source_dir}/Jolt/Math/Quat.inl")
    if(EXISTS "${_quat}")
        file(READ "${_quat}" _text)
        set(_before "${_text}")
        string(REPLACE
            "m3 = _mm_xor_ps(_mm_set_ps(-0.0f, 0.0f, 0.0f, 0.0f), m3);"
            "m3 = _mm_xor_ps(_mm_castsi128_ps(_mm_set_epi32(int(0x80000000), 0, 0, 0)), m3);"
            _text "${_text}")
        if(NOT _text STREQUAL _before)
            file(WRITE "${_quat}" "${_text}")
            set(_dve_any_change TRUE)
        endif()
    endif()

    set(_vec3 "${jolt_source_dir}/Jolt/Math/Vec3.inl")
    if(EXISTS "${_vec3}")
        file(READ "${_vec3}" _text)
        set(_before "${_text}")
        string(REPLACE
            "return Vec3::sXor(*this, Vec3(X > 0? 0.0f : -0.0f, Y > 0? 0.0f : -0.0f, Z > 0? 0.0f : -0.0f));"
            "return Vec3::sXor(*this, Vec3(UVec4(X > 0? 0 : 0x80000000, Y > 0? 0 : 0x80000000, Z > 0? 0 : 0x80000000, Z > 0? 0 : 0x80000000).ReinterpretAsFloat()));"
            _text "${_text}")
        if(NOT _text STREQUAL _before)
            file(WRITE "${_vec3}" "${_text}")
            set(_dve_any_change TRUE)
        endif()
    endif()

    set(_vec4 "${jolt_source_dir}/Jolt/Math/Vec4.inl")
    if(EXISTS "${_vec4}")
        file(READ "${_vec4}" _text)
        set(_before "${_text}")
        string(REPLACE
            "return Vec4::sXor(*this, Vec4(X > 0? 0.0f : -0.0f, Y > 0? 0.0f : -0.0f, Z > 0? 0.0f : -0.0f, W > 0? 0.0f : -0.0f));"
            "return Vec4::sXor(*this, UVec4(X > 0? 0 : 0x80000000, Y > 0? 0 : 0x80000000, Z > 0? 0 : 0x80000000, W > 0? 0 : 0x80000000).ReinterpretAsFloat());"
            _text "${_text}")
        if(NOT _text STREQUAL _before)
            file(WRITE "${_vec4}" "${_text}")
            set(_dve_any_change TRUE)
        endif()
    endif()

    # Fail loudly if a future pin still carries the -0.0f masks in a form this script misses.
    foreach(_file IN ITEMS "${_quat}" "${_vec3}" "${_vec4}")
        if(EXISTS "${_file}")
            file(READ "${_file}" _text)
            if(_text MATCHES "_mm_set_ps\\(-0\\.0f, 0\\.0f, 0\\.0f, 0\\.0f\\)" OR
               _text MATCHES "\\? 0\\.0f : -0\\.0f")
                message(FATAL_ERROR "Jolt sign-mask backport did not apply to ${_file}; "
                                    "update cmake/DveJoltMsvcSignFix.cmake for this Jolt version")
            endif()
        endif()
    endforeach()

    if(_dve_any_change)
        message(STATUS "Jolt: applied the MSVC 14.52 /fp:fast sign-mask fix (Jolt 5.7.0 backport)")
    endif()
endfunction()

# For Jolt checkouts DVE must not edit (DVE_JOLT_SOURCE_DIR): on MSVC 14.52+ an unpatched 5.5/5.6
# source compiled with /fp:fast is broken, so stop with a clear message instead of producing a
# build whose physics silently misbehaves.
function(dve_check_jolt_msvc_sign_masks jolt_source_dir)
    if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR MSVC_VERSION LESS 1952)
        return()
    endif()
    file(READ "${jolt_source_dir}/Jolt/Math/Vec4.inl" _text)
    if(_text MATCHES "\\? 0\\.0f : -0\\.0f")
        message(FATAL_ERROR
            "MSVC ${MSVC_VERSION} miscompiles Jolt ${DVE_JOLT_VERSION_STRING} under /fp:fast (sign masks built "
            "from -0.0f are dropped, which breaks the simulation). Use Jolt 5.7.0+, apply the fix in "
            "cmake/DveJoltMsvcSignFix.cmake to ${jolt_source_dir}, or build with DVE_FETCH_JOLT=ON.")
    endif()
endfunction()
