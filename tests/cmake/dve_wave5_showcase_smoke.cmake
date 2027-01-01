# Smoke-tests examples/wave5_showcase via dve_player:
#   1. Always verifies scene loading, .dmesh props, deformable ground, and Wave 5 Lua APIs
#      (camera_rig_*, fireworks_*, cloth_*) using the deterministic CPU backend.
#   2. Also exercises --renderer vulkan --gi restir when a Vulkan adapter is available on the host,
#      asserting the ReSTIR dispatch stats. Whitewater is a default-off diagnostic
#      (DVE_WHITEWATER_FX=1), so its stats must be absent here. A nonzero Vulkan exit is
#      skipped only for an explicitly unavailable adapter/backend, never for render failures.

if(NOT PLAYER OR NOT PROJECT)
    message(FATAL_ERROR "dve_wave5_showcase_smoke.cmake requires -DPLAYER and -DPROJECT")
endif()

execute_process(
    COMMAND "${PLAYER}" --renderer cpu --headless --no-audio --size 160x90 --frames 3 --hash "${PROJECT}"
    RESULT_VARIABLE cpu_rc
    OUTPUT_VARIABLE cpu_out
    ERROR_VARIABLE cpu_err)

if(NOT cpu_rc EQUAL 0)
    message(FATAL_ERROR
        "Wave 5 showcase CPU smoke failed (rc=${cpu_rc}):\nSTDOUT:\n${cpu_out}\nSTDERR:\n${cpu_err}")
endif()

set(cpu_all "${cpu_out}\n${cpu_err}")
foreach(expected IN ITEMS "dve_player: PASS" "objects=9" "Wave 5 Showcase ready:" "framebuffer_fnv=")
    string(FIND "${cpu_all}" "${expected}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR
            "Wave 5 showcase CPU smoke missing '${expected}'.\nSTDOUT:\n${cpu_out}\nSTDERR:\n${cpu_err}")
    endif()
endforeach()

execute_process(
    COMMAND "${PLAYER}" --renderer vulkan --headless --no-audio --size 160x90 --gi restir --frames 3 --hash "${PROJECT}"
    RESULT_VARIABLE vk_rc
    OUTPUT_VARIABLE vk_out
    ERROR_VARIABLE vk_err)

if(vk_rc EQUAL 0)
    set(vk_all "${vk_out}\n${vk_err}")
    foreach(expected IN ITEMS "dve_player: PASS" "restir_samples=" "framebuffer_fnv=")
        string(FIND "${vk_all}" "${expected}" pos)
        if(pos EQUAL -1)
            message(FATAL_ERROR
                "Wave 5 showcase Vulkan ReSTIR smoke missing '${expected}'.\nSTDOUT:\n${vk_out}\nSTDERR:\n${vk_err}")
        endif()
    endforeach()
    string(FIND "${vk_all}" "whitewater_samples=" ww_pos)
    if(NOT ww_pos EQUAL -1)
        message(FATAL_ERROR
            "Wave 5 showcase Vulkan smoke: whitewater dispatched without DVE_WHITEWATER_FX opt-in.\nSTDOUT:\n${vk_out}\nSTDERR:\n${vk_err}")
    endif()
    message(STATUS "Wave 5 showcase smoke: CPU + Vulkan (--gi restir) PASS")
else()
    set(vk_all "${vk_out}\n${vk_err}")
    if(vk_all MATCHES "renderer vulkan unavailable|this build has no Vulkan backend|no compiled Vulkan player shaders")
        message(STATUS "Wave 5 showcase smoke: CPU PASS (Vulkan adapter unavailable on this runner, rc=${vk_rc})")
    else()
        message(FATAL_ERROR
            "Wave 5 showcase Vulkan smoke failed (rc=${vk_rc}):\nSTDOUT:\n${vk_out}\nSTDERR:\n${vk_err}")
    endif()
endif()
