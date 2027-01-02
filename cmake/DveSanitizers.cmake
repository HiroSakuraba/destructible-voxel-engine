# Opt-in sanitizers for DVE. Off by default.
#
# DVE_SANITIZE:
#   off                 no instrumentation (default)
#   address             AddressSanitizer + LeakSanitizer
#   undefined           UndefinedBehaviorSanitizer
#   thread              ThreadSanitizer (separate build; cannot mix with ASan)
#   address,undefined   ASan + LSan + UBSan
#
# Historical aliases, kept so existing presets keep working:
#   DVE_ENABLE_SANITIZERS=ON  -> address,undefined
#   DVE_ENABLE_TSAN=ON        -> thread

include_guard(GLOBAL)

option(DVE_ENABLE_TSAN "Enable ThreadSanitizer for race detection" OFF)
# Empty default means "unset": an explicit DVE_SANITIZE (including off) is
# authoritative, and a conflicting historical alias is an error rather than
# being silently dropped. Aliases only decide when DVE_SANITIZE is unset.
set(DVE_SANITIZE "" CACHE STRING "Sanitizer: off, address, undefined, thread, or address,undefined")
set_property(CACHE DVE_SANITIZE PROPERTY STRINGS off address undefined thread "address,undefined")

set(_dve_sanitize "${DVE_SANITIZE}")
string(TOLOWER "${_dve_sanitize}" _dve_sanitize)
string(REPLACE "+" "," _dve_sanitize "${_dve_sanitize}")
string(REPLACE " " "" _dve_sanitize "${_dve_sanitize}")
if(_dve_sanitize STREQUAL "none")
    set(_dve_sanitize "off")
endif()

if(_dve_sanitize STREQUAL "")
    if(DVE_ENABLE_SANITIZERS AND DVE_ENABLE_TSAN)
        message(FATAL_ERROR "ASan and TSan require separate build directories. Enable only one sanitizer mode.")
    elseif(DVE_ENABLE_TSAN)
        set(_dve_sanitize "thread")
    elseif(DVE_ENABLE_SANITIZERS)
        set(_dve_sanitize "address,undefined")
    else()
        set(_dve_sanitize "off")
    endif()
elseif(_dve_sanitize STREQUAL "thread")
    if(DVE_ENABLE_SANITIZERS)
        message(FATAL_ERROR "DVE_SANITIZE=thread conflicts with DVE_ENABLE_SANITIZERS=ON; set only one sanitizer mode.")
    endif()
elseif(_dve_sanitize STREQUAL "off")
    if(DVE_ENABLE_SANITIZERS OR DVE_ENABLE_TSAN)
        message(FATAL_ERROR "DVE_SANITIZE=off conflicts with DVE_ENABLE_SANITIZERS/DVE_ENABLE_TSAN=ON; set only one sanitizer mode.")
    endif()
else()
    if(DVE_ENABLE_TSAN)
        message(FATAL_ERROR "DVE_SANITIZE=${_dve_sanitize} conflicts with DVE_ENABLE_TSAN=ON; TSan cannot be combined with ASan/UBSan and is not silently dropped.")
    endif()
endif()

set(DVE_SANITIZERS_ACTIVE OFF)
set(DVE_SANITIZE_NEEDS_RTTI OFF)
set(DVE_SANITIZER_KIND "off")

if(_dve_sanitize STREQUAL "off")
    return()
endif()

if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|AppleClang|GNU)$")
    message(FATAL_ERROR "DVE sanitizer builds require a GCC or Clang toolchain with sanitizer runtimes.")
endif()

set(_dve_want_address OFF)
set(_dve_want_undefined OFF)
set(_dve_want_thread OFF)
if(_dve_sanitize STREQUAL "address")
    set(_dve_want_address ON)
elseif(_dve_sanitize STREQUAL "undefined")
    set(_dve_want_undefined ON)
elseif(_dve_sanitize STREQUAL "thread")
    set(_dve_want_thread ON)
elseif(_dve_sanitize STREQUAL "address,undefined" OR _dve_sanitize STREQUAL "undefined,address")
    set(_dve_want_address ON)
    set(_dve_want_undefined ON)
else()
    message(FATAL_ERROR "DVE_SANITIZE must be off, address, undefined, thread, or address,undefined (got '${DVE_SANITIZE}')")
endif()

set(_dve_flag_list "")
if(_dve_want_address)
    list(APPEND _dve_flag_list address)
endif()
if(_dve_want_undefined)
    list(APPEND _dve_flag_list undefined)
    set(DVE_SANITIZE_NEEDS_RTTI ON)
endif()
if(_dve_want_thread)
    list(APPEND _dve_flag_list thread)
endif()
list(JOIN _dve_flag_list "," _dve_sanitize_flag)

set(DVE_SANITIZERS_ACTIVE ON)
set(DVE_SANITIZER_KIND "${_dve_sanitize}")
message(STATUS "DVE sanitizers: ${DVE_SANITIZER_KIND} (-fsanitize=${_dve_sanitize_flag})")

function(dve_enable_sanitizers)
    set(flag "-fsanitize=${_dve_sanitize_flag}")
    set(probe "DVE_HAS_SANITIZER_${_dve_sanitize_flag}")
    string(REPLACE "," "_" probe "${probe}")
    string(REPLACE "-" "_" probe "${probe}")

    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "${flag}")
    set(CMAKE_REQUIRED_LINK_OPTIONS "${flag}")
    check_cxx_source_compiles("int main() { return 0; }" ${probe})
    if(NOT ${probe})
        set(_dve_try_log "${CMAKE_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/CMakeError.log")
        if(EXISTS "${_dve_try_log}")
            file(READ "${_dve_try_log}" _dve_try_text)
            message(STATUS "Sanitizer probe log:\n${_dve_try_text}")
        endif()
        message(FATAL_ERROR "Cannot compile and link with ${flag}. Install the compiler sanitizer runtime (for Clang, libclang-rt).")
    endif()

    # Cover standalone libraries and test runners too. Only visit this directory,
    # leaving dependencies from add_subdirectory and FetchContent alone.
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(kind ${target} TYPE)
        if(kind MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
            target_compile_options(${target} PRIVATE ${flag} -fno-omit-frame-pointer)
            if(_dve_want_undefined)
                target_compile_options(${target} PRIVATE -fno-sanitize-recover=undefined)
            endif()
            target_link_options(${target} PUBLIC "$<BUILD_INTERFACE:${flag}>")
        endif()
    endforeach()
endfunction()

# Configure after the final target has been declared.
cmake_language(DEFER CALL dve_enable_sanitizers)
