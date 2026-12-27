# W03-014: sanitizer-compatible World3D build.
#
# WORLD3D_SANITIZERS selects AddressSanitizer and/or UndefinedBehaviorSanitizer
# for the non-Metal path: the renderer-neutral World3D code and its tests. The
# flags apply to the whole build tree, because ASan requires every object and
# the final link to be instrumented. The Metal path uses the backend's GPU API
# validation (WORLD3D_BACKEND_VALIDATION) instead: the OGRE frameworks are not
# instrumented, and mixing instrumented and uninstrumented C++ across that
# boundary gives false reports. The preset "world3d-asan-ubsan" in
# CMakePresets.json selects this configuration.

include_guard(GLOBAL)

# Validates WORLD3D_SANITIZERS and applies it; engine_enabled is the resolved
# renderer-backend switch.
function(world3d_configure_sanitizers engine_enabled)
    set(WORLD3D_SANITIZERS "" CACHE STRING "World3D non-Metal sanitizers: empty, or a list of address and/or undefined")
    set_property(CACHE WORLD3D_SANITIZERS PROPERTY STRINGS "" "address" "undefined" "address;undefined")
    if(WORLD3D_SANITIZERS STREQUAL "")
        return()
    endif()

    set(selected "")
    foreach(sanitizer IN LISTS WORLD3D_SANITIZERS)
        if(NOT sanitizer MATCHES "^(address|undefined)$")
            message(FATAL_ERROR "Invalid World3D build switches: WORLD3D_SANITIZERS entry '${sanitizer}' is not supported. Use -DWORLD3D_SANITIZERS=address;undefined or a subset.")
        endif()
        list(APPEND selected "${sanitizer}")
    endforeach()
    list(REMOVE_DUPLICATES selected)
    if(engine_enabled)
        message(FATAL_ERROR "Invalid World3D build switches: WORLD3D_SANITIZERS covers the non-Metal path only. Use -DWORLD3D_SANITIZERS= with -DWORLD3D_BACKEND_VALIDATION=ON for the Metal path.")
    endif()
    if(MSVC)
        message(FATAL_ERROR "Invalid World3D build switches: WORLD3D_SANITIZERS is supported with Clang and GCC only. Use -DWORLD3D_SANITIZERS=.")
    endif()

    string(REPLACE ";" "," joined "${selected}")
    set(flags "-fsanitize=${joined}" -fno-omit-frame-pointer)
    if("undefined" IN_LIST selected)
        # A UBSan finding must fail the smoke, not just print.
        list(APPEND flags -fno-sanitize-recover=undefined)
    endif()
    add_compile_options(${flags})
    add_link_options(${flags})
    message(STATUS "Option World3D Sanitizers - ${joined}")
endfunction()
