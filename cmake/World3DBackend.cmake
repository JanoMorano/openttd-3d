# W03-003/W03-006: repository-owned World3D backend module (ADR-009).
#
# Platform-neutral entry point. It resolves the backend chosen by
# cmake/World3DOptions.cmake, enforces the build-tree rules shared by every
# backend and dispatches to exactly one platform recipe (version 1.0: only
# cmake/World3DBackendMetal.cmake). Nothing here names a platform SDK, window
# system or GPU API type, so a deferred port adds a recipe file and one
# dispatch branch without touching consumers.
#
# Consumers link World3DBackend::Renderer, which carries the registered library
# set of the resolved backend plus World3DBackend::Options. It changes no
# directory-scoped or global compile/link state: include paths, definitions and
# link items reach exactly the targets that link World3DBackend::*.
#
# Debug/Release: each build tree builds exactly one backend profile matching
# CMAKE_BUILD_TYPE into its own directory. Multi-config generators are refused
# and a tree that already holds the other profile fails at configure time, so
# Debug and Release objects, libraries and headers can never mix.
#
# No network is used: archives come from WORLD3D_DEPENDENCY_ARCHIVE_DIR after
# their size and SHA-256 are verified against the repository lock.

include_guard(GLOBAL)
include(World3DDependencies)
include(World3DWarnings)

# Adds the resolved backend build and the World3DBackend:: targets. Exports
# WORLD3D_BACKEND_NAME, WORLD3D_BACKEND_PROFILE (debug|release),
# WORLD3D_BACKEND_ROOT, WORLD3D_BACKEND_INSTALL_DIR and the recipe's
# WORLD3D_BACKEND_LIBRARY_DIR to the caller.
function(world3d_add_backend)
    # W03-005: a dedicated server never reaches backend discovery. Options.cmake
    # already forces the renderer switches off; this stops any other path
    # before a lock, archive, SDK or backend source is touched.
    if(OPTION_DEDICATED)
        message(FATAL_ERROR "The World3D backend must never be configured for a dedicated build (OPTION_DEDICATED=ON); configure without -DOPTION_DEDICATED=ON to build the renderer")
    endif()

    # World3DOptions.cmake resolves the switches for the full build; a
    # standalone consumer of this module gets the version 1.0 default.
    if(DEFINED WORLD3D_BACKEND_SELECTED)
        set(backend "${WORLD3D_BACKEND_SELECTED}")
    else()
        set(backend "metal")
    endif()
    if(NOT backend STREQUAL "metal")
        message(FATAL_ERROR "world3d_add_backend() requires the resolved backend 'metal', not '${backend}'")
    endif()

    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi_config)
        message(FATAL_ERROR "The World3D backend needs a single-config generator: one build tree builds exactly one OGRE profile. Use -G \"Unix Makefiles\" and one build directory per CMAKE_BUILD_TYPE.")
    endif()
    string(TOLOWER "${CMAKE_BUILD_TYPE}" profile)
    if(profile STREQUAL "debug")
        set(config Debug)
    elseif(profile STREQUAL "release")
        set(config Release)
    else()
        message(FATAL_ERROR "The World3D backend supports CMAKE_BUILD_TYPE Debug or Release only; '${CMAKE_BUILD_TYPE}' has no admitted OGRE profile")
    endif()
    if(WORLD3D_BACKEND_VALIDATION AND NOT profile STREQUAL "debug")
        message(FATAL_ERROR "WORLD3D_BACKEND_VALIDATION=ON is Debug-only. Use -DCMAKE_BUILD_TYPE=Debug or -DWORLD3D_BACKEND_VALIDATION=OFF.")
    endif()

    file(REAL_PATH "${WORLD3D_DEPENDENCY_LOCK}" lock_real)
    file(REAL_PATH "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/world3d-deps/world3d-dependencies.lock.json" lock_expected)
    if(NOT lock_real STREQUAL lock_expected)
        message(FATAL_ERROR "The World3D backend must use the repository lock ${lock_expected}; WORLD3D_DEPENDENCY_LOCK=${WORLD3D_DEPENDENCY_LOCK} is only for lock verification tests")
    endif()

    set(root "${CMAKE_BINARY_DIR}/world3d-backend")
    set(marker "${root}/profile.txt")
    if(EXISTS "${marker}")
        file(READ "${marker}" previous)
        string(STRIP "${previous}" previous)
        if(NOT previous STREQUAL profile)
            message(FATAL_ERROR "This build tree already holds the '${previous}' World3D backend; a '${profile}' backend needs its own build directory")
        endif()
    else()
        file(MAKE_DIRECTORY "${root}")
        file(WRITE "${marker}" "${profile}\n")
    endif()

    if(backend STREQUAL "metal")
        include(World3DBackendMetal)
        _world3d_backend_metal("${root}" "${profile}" "${config}")
    endif()

    add_custom_target(world3d_backend DEPENDS ${WORLD3D_BACKEND_BUILD_TARGET} ${WORLD3D_BACKEND_MEDIA_TARGET})
    set_property(GLOBAL PROPERTY WORLD3D_BACKEND_NAME "${backend}")

    # Resolved switches for renderer code (W04 consumes them): which backend
    # was built and whether the Debug-only GPU API validation hook is enabled.
    if(WORLD3D_BACKEND_VALIDATION)
        set(validation 1)
    else()
        set(validation 0)
    endif()
    add_library(World3DBackend::Options INTERFACE IMPORTED GLOBAL)
    set_target_properties(World3DBackend::Options PROPERTIES
        INTERFACE_COMPILE_DEFINITIONS "${WORLD3D_BACKEND_DEFINITIONS};WORLD3D_BACKEND_VALIDATION=${validation}")
    add_library(World3DBackend::Renderer INTERFACE IMPORTED GLOBAL)
    set_target_properties(World3DBackend::Renderer PROPERTIES
        INTERFACE_LINK_LIBRARIES "${WORLD3D_BACKEND_LINK_TARGETS};World3DBackend::Options")

    set(WORLD3D_BACKEND_NAME "${backend}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_PROFILE "${profile}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_ROOT "${root}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_INSTALL_DIR "${WORLD3D_BACKEND_INSTALL_DIR}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_LIBRARY_DIR "${WORLD3D_BACKEND_LIBRARY_DIR}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_MEDIA_DIR "${WORLD3D_BACKEND_MEDIA_DIR}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_MEDIA_TARGET "${WORLD3D_BACKEND_MEDIA_TARGET}" PARENT_SCOPE)
    message(STATUS "World3D backend (${backend}): ${WORLD3D_BACKEND_SUMMARY} (build with target world3d_backend); validation hook ${validation}")
endfunction()

# W03-007/W03-010: installs the resolved backend's runtime libraries, its
# read-only media and THIRD_PARTY_WORLD3D.md. Arguments: LIBRARY_DESTINATION, RESOURCE_DESTINATION and optional
# COMPONENT (default World3DBackend); with SBOM_EXECUTABLE (and optional
# SBOM_NAME) an SPDX 2.3 SBOM is generated at install time. Must follow
# world3d_add_backend().
function(world3d_install_backend)
    cmake_parse_arguments(PARSE_ARGV 0 arg "" "LIBRARY_DESTINATION;RESOURCE_DESTINATION;COMPONENT;SBOM_EXECUTABLE;SBOM_NAME" "")
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_LIBRARY_DESTINATION OR NOT arg_RESOURCE_DESTINATION)
        message(FATAL_ERROR "world3d_install_backend(LIBRARY_DESTINATION <dir> RESOURCE_DESTINATION <dir> [COMPONENT <name>] [SBOM_EXECUTABLE <installed executable path> [SBOM_NAME <product>]])")
    endif()
    if(NOT arg_COMPONENT)
        set(arg_COMPONENT World3DBackend)
    endif()
    get_property(backend GLOBAL PROPERTY WORLD3D_BACKEND_NAME)
    # W03-010: the third-party notices travel with every backend package.
    install(FILES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../THIRD_PARTY_WORLD3D.md"
        DESTINATION "${arg_RESOURCE_DESTINATION}/World3D"
        PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
        COMPONENT "${arg_COMPONENT}")
    if(backend STREQUAL "metal")
        _world3d_install_backend_metal("${arg_LIBRARY_DESTINATION}" "${arg_RESOURCE_DESTINATION}" "${arg_COMPONENT}")
    else()
        message(FATAL_ERROR "world3d_install_backend() must follow world3d_add_backend()")
    endif()

    # W03-011: SPDX SBOM written after the executable, libraries, media and
    # notices are installed, so every checksum is of the installed bytes. The
    # executable must be installed by an earlier install() rule.
    if(arg_SBOM_EXECUTABLE)
        if(NOT arg_SBOM_NAME)
            set(arg_SBOM_NAME "${PROJECT_NAME}")
        endif()
        set(module_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
        install(CODE "
            execute_process(COMMAND \"${CMAKE_COMMAND}\"
                \"-DPREFIX=\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\"
                \"-DEXECUTABLE=${arg_SBOM_EXECUTABLE}\"
                \"-DLIBRARY_DIR=${arg_LIBRARY_DESTINATION}\"
                \"-DMEDIA_DIR=${arg_RESOURCE_DESTINATION}/World3D/Media\"
                \"-DNOTICES=${arg_RESOURCE_DESTINATION}/World3D/THIRD_PARTY_WORLD3D.md\"
                \"-DOUTPUT=${arg_RESOURCE_DESTINATION}/World3D/world3d-backend.spdx.json\"
                \"-DLOCK=${WORLD3D_DEPENDENCY_LOCK}\"
                \"-DSPEC=${module_dir}/../tools/world3d/world3d-third-party-notices.json\"
                \"-DNAME=${arg_SBOM_NAME}\"
                -P \"${module_dir}/World3DSbom.cmake\"
                RESULT_VARIABLE world3d_sbom_result)
            if(NOT world3d_sbom_result EQUAL 0)
                message(FATAL_ERROR \"World3D SBOM generation failed\")
            endif()"
            COMPONENT "${arg_COMPONENT}")
    endif()
endfunction()
