# W03-004: World3D build switches.
#
#   WITH_WORLD3D                 presentation layer (defined in Options.cmake)
#   WITH_WORLD3D_ENGINE          renderer backend build (defined in Options.cmake)
#   WORLD3D_BACKEND              auto | metal; diagnostic override of the
#                                platform default. d3d11 and gl3plus are named
#                                so that they fail clearly: they are deferred
#                                until after version 1.0 (ADR-007). A Windows
#                                engine build is a trial and resolves to d3d11
#                                by itself (cmake/World3DRendererWindows.cmake).
#   WORLD3D_BACKEND_VALIDATION   GPU API validation hook; Debug builds only.
#
# Every invalid combination stops configure with exactly one error that names
# the offending switch and the -D change that fixes it. Dedicated builds ignore
# all renderer switches; Options.cmake already forces them off.

include_guard(GLOBAL)

function(world3d_check_build_switches)
    set(WORLD3D_BACKEND "auto" CACHE STRING "World3D render backend: auto selects the platform default (metal on macOS); an explicit value is a diagnostic override. d3d11/gl3plus are deferred post-1.0 (ADR-007)")
    set_property(CACHE WORLD3D_BACKEND PROPERTY STRINGS auto metal d3d11 gl3plus)
    option(WORLD3D_BACKEND_VALIDATION "Enable the World3D GPU API validation hook (Debug builds with the engine only)" OFF)

    string(TOLOWER "${WORLD3D_BACKEND}" backend)
    string(TOLOWER "${CMAKE_BUILD_TYPE}" build_type)
    if(OPTION_DEDICATED)
        if(NOT backend STREQUAL "auto" OR WORLD3D_BACKEND_VALIDATION)
            message(STATUS "World3D backend switches ignored for dedicated build")
        endif()
        set(WORLD3D_BACKEND_SELECTED "none" CACHE INTERNAL "Resolved World3D render backend")
        return()
    endif()

    set(problem "")
    if(NOT backend MATCHES "^(auto|metal|d3d11|gl3plus)$")
        set(problem "WORLD3D_BACKEND='${WORLD3D_BACKEND}' is not a World3D backend. Use -DWORLD3D_BACKEND=auto (default) or -DWORLD3D_BACKEND=metal.")
    elseif(backend MATCHES "^(d3d11|gl3plus)$")
        set(problem "WORLD3D_BACKEND=${backend} is deferred until after version 1.0 (ADR-007) and cannot be built. Use -DWORLD3D_BACKEND=auto.")
    elseif(NOT WITH_WORLD3D_ENGINE AND (NOT backend STREQUAL "auto" OR WORLD3D_BACKEND_VALIDATION))
        set(problem "WORLD3D_BACKEND and WORLD3D_BACKEND_VALIDATION apply only to engine builds. Add -DWITH_WORLD3D_ENGINE=ON, or reset them with -DWORLD3D_BACKEND=auto -DWORLD3D_BACKEND_VALIDATION=OFF.")
    elseif(WITH_WORLD3D_ENGINE AND NOT APPLE AND NOT WIN32)
        set(problem "WITH_WORLD3D_ENGINE=ON is supported only on macOS with Metal for version 1.0 (ADR-007). Configure with -DWITH_WORLD3D_ENGINE=OFF.")
    elseif(WORLD3D_BACKEND_VALIDATION AND NOT build_type STREQUAL "debug")
        set(problem "WORLD3D_BACKEND_VALIDATION=ON is Debug-only, but CMAKE_BUILD_TYPE is '${CMAKE_BUILD_TYPE}'. Use -DCMAKE_BUILD_TYPE=Debug or -DWORLD3D_BACKEND_VALIDATION=OFF.")
    endif()
    if(NOT problem STREQUAL "")
        message(FATAL_ERROR "Invalid World3D build switches: ${problem}")
    endif()

    if(WITH_WORLD3D_ENGINE AND WIN32)
        set(selected "d3d11")
    elseif(WITH_WORLD3D_ENGINE)
        set(selected "metal")
    else()
        set(selected "none")
    endif()
    set(WORLD3D_BACKEND_SELECTED "${selected}" CACHE INTERNAL "Resolved World3D render backend")
    message(STATUS "Option World3D Backend - ${selected} (requested ${backend})")
    message(STATUS "Option World3D Backend Validation - ${WORLD3D_BACKEND_VALIDATION}")

    # W03-014: sanitizers cover the non-Metal path; the Metal path uses the
    # backend validation hook above.
    include(World3DSanitizers)
    if(selected STREQUAL "metal")
        world3d_configure_sanitizers(TRUE)
    else()
        world3d_configure_sanitizers(FALSE)
    endif()
endfunction()
