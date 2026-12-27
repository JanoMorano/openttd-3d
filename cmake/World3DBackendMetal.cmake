# W03-006: macOS/Metal recipe of the World3D backend (ADR-007, ADR-008).
#
# Everything Apple-specific about the backend lives here: the Xcode SDK, the
# arm64/macOS 13 target, the Metal render system and the framework packaging.
# cmake/World3DBackend.cmake stays platform-neutral and includes this file only
# when the resolved backend is 'metal'.
#
# Registered library set (the only one admitted by W02-004): OgreMain, HLMS PBS,
# HLMS Unlit and RenderSystem_Metal, built as shared frameworks. No codec is
# enabled: the locked profile turns off FreeImage, STBI, DDS, PVRTC, ETC, ASTC,
# ZIP and MeshLod, and W02 admitted none. Deferred D3D11/GL3Plus/GLES2/Vulkan
# render systems, the NULL render system, samples, tools, overlay, particle FX,
# atmosphere, terra, paging, volume, planar reflections and scene-format
# components are all switched off by that profile and are verified absent.
#
# OGRE is built as shared macOS frameworks (OGRE_STATIC=OFF,
# OGRE_BUILD_LIBS_AS_FRAMEWORKS=ON) because that is the closure the W02 licence
# and package evidence covers; a static profile is rejected.

include_guard(GLOBAL)
include(ExternalProject)
include(ProcessorCount)
include(World3DDependencies)

function(_world3d_backend_profile_options profile out)
    file(READ "${profile}" text)
    string(JSON count ERROR_VARIABLE error LENGTH "${text}" cmake_options)
    if(error OR count EQUAL 0)
        message(FATAL_ERROR "World3D backend profile ${profile} has no cmake_options object")
    endif()
    math(EXPR last "${count} - 1")
    set(options "")
    foreach(index RANGE ${last})
        string(JSON key MEMBER "${text}" cmake_options ${index})
        string(JSON value GET "${text}" cmake_options "${key}")
        if(NOT key MATCHES "^OGRE_[A-Z0-9_]+$" OR NOT value MATCHES "^(ON|OFF)$")
            message(FATAL_ERROR "World3D backend profile option ${key}=${value} is not an OGRE_* ON/OFF switch")
        endif()
        set(option_${key} "${value}")
        list(APPEND options "-D${key}:BOOL=${value}")
    endforeach()
    if(NOT option_OGRE_STATIC STREQUAL "OFF" OR NOT option_OGRE_BUILD_LIBS_AS_FRAMEWORKS STREQUAL "ON")
        message(FATAL_ERROR "World3D backend profile must build shared frameworks (OGRE_STATIC=OFF, OGRE_BUILD_LIBS_AS_FRAMEWORKS=ON); only that closure is admitted")
    endif()
    if(NOT option_OGRE_BUILD_RENDERSYSTEM_METAL STREQUAL "ON")
        message(FATAL_ERROR "World3D backend profile must enable the Metal render system")
    endif()
    set(${out} "${options}" PARENT_SCOPE)
endfunction()

# Adds the Metal backend build for one profile below <root> and reports the
# registered targets back to world3d_add_backend().
function(_world3d_backend_metal root profile config)
    if(NOT APPLE)
        message(FATAL_ERROR "The version 1.0 World3D backend is macOS/Metal only (ADR-007)")
    endif()
    world3d_verify_dependency(ogre-next)
    world3d_verify_dependency(rapidjson)
    if(WORLD3D_DEP_OGRE_NEXT_BUILD_PROFILE STREQUAL "")
        message(FATAL_ERROR "The ogre-next lock entry must pin a build_profile")
    endif()
    _world3d_backend_profile_options("${WORLD3D_DEP_OGRE_NEXT_BUILD_PROFILE}" profile_options)

    # W02-004 admitted the backend against an explicit SDK path; resolve it the
    # same way when the parent build leaves CMAKE_OSX_SYSROOT to the default.
    set(sysroot "${CMAKE_OSX_SYSROOT}")
    if(sysroot STREQUAL "" OR NOT IS_DIRECTORY "${sysroot}")
        execute_process(COMMAND xcrun --sdk macosx --show-sdk-path OUTPUT_VARIABLE sysroot OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE sdk_result)
        if(NOT sdk_result EQUAL 0 OR NOT IS_DIRECTORY "${sysroot}")
            message(FATAL_ERROR "The World3D backend could not resolve the macOS SDK with xcrun")
        endif()
    endif()

    set(rapidjson_dir "${root}/${WORLD3D_DEP_RAPIDJSON_ARCHIVE_ROOT}")
    set(ogre_source "${root}/${WORLD3D_DEP_OGRE_NEXT_ARCHIVE_ROOT}")
    set(ogre_build "${root}/ogre-build")
    set(install_dir "${root}/install")
    set(framework_dir "${install_dir}/lib/${config}")
    set(include_dir "${install_dir}/include/OGRE")

    ExternalProject_Add(world3d_backend_rapidjson
        URL "${WORLD3D_DEP_RAPIDJSON_ARCHIVE}"
        URL_HASH "SHA256=${WORLD3D_DEP_RAPIDJSON_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        DOWNLOAD_NO_PROGRESS TRUE
        SOURCE_DIR "${rapidjson_dir}"
        STAMP_DIR "${root}/stamp/rapidjson"
        TMP_DIR "${root}/tmp/rapidjson"
        CONFIGURE_COMMAND ""
        BUILD_COMMAND ""
        INSTALL_COMMAND ""
        EXCLUDE_FROM_ALL TRUE)

    set(patch_command "")
    foreach(patch strip IN ZIP_LISTS WORLD3D_DEP_OGRE_NEXT_PATCHES WORLD3D_DEP_OGRE_NEXT_PATCH_STRIPS)
        if(patch_command STREQUAL "")
            list(APPEND patch_command PATCH_COMMAND)
        else()
            list(APPEND patch_command COMMAND)
        endif()
        list(APPEND patch_command /usr/bin/patch --batch --forward "-p${strip}" -d "${ogre_source}" -i "${patch}")
    endforeach()

    # The backend compiles large translation units, so one job per core can
    # exhaust memory on a machine with little RAM per core and take the whole
    # desktop down with it. The default stays one job per core; a build host
    # that cannot feed them sets WORLD3D_BACKEND_BUILD_JOBS.
    set(WORLD3D_BACKEND_BUILD_JOBS 0 CACHE STRING "Parallel jobs for the World3D backend build (0: one per core)")
    if(NOT WORLD3D_BACKEND_BUILD_JOBS MATCHES "^[0-9]+$")
        message(FATAL_ERROR "WORLD3D_BACKEND_BUILD_JOBS must be a non-negative integer, not '${WORLD3D_BACKEND_BUILD_JOBS}'")
    endif()
    if(WORLD3D_BACKEND_BUILD_JOBS GREATER 0)
        set(jobs ${WORLD3D_BACKEND_BUILD_JOBS})
    else()
        ProcessorCount(jobs)
        if(jobs EQUAL 0)
            set(jobs 1)
        endif()
    endif()
    # The backend configure runs with a scrubbed environment so host package
    # managers, user package registries and inherited CMAKE_* variables cannot
    # enter the closure, matching the W02-004 admission recipe.
    ExternalProject_Add(world3d_backend_ogre_next
        URL "${WORLD3D_DEP_OGRE_NEXT_ARCHIVE}"
        URL_HASH "SHA256=${WORLD3D_DEP_OGRE_NEXT_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        DOWNLOAD_NO_PROGRESS TRUE
        SOURCE_DIR "${ogre_source}"
        BINARY_DIR "${ogre_build}"
        INSTALL_DIR "${install_dir}"
        STAMP_DIR "${root}/stamp/ogre-next"
        TMP_DIR "${root}/tmp/ogre-next"
        DEPENDS world3d_backend_rapidjson
        ${patch_command}
        CONFIGURE_COMMAND /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=${root}/home TMPDIR=${root}/tmp
            "${CMAKE_COMMAND}" -S "${ogre_source}" -B "${ogre_build}" -G "Unix Makefiles"
            "-DCMAKE_BUILD_TYPE=${config}"
            "-DCMAKE_INSTALL_PREFIX=${install_dir}"
            "-DCMAKE_OSX_SYSROOT=${sysroot}"
            -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
            -DCMAKE_OSX_ARCHITECTURES=arm64
            -DCMAKE_DISABLE_FIND_PACKAGE_Freetype=TRUE
            -DCMAKE_FIND_USE_PACKAGE_REGISTRY=FALSE
            -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=FALSE
            -DCMAKE_FIND_PACKAGE_NO_PACKAGE_REGISTRY=TRUE
            -DCMAKE_FIND_PACKAGE_NO_SYSTEM_PACKAGE_REGISTRY=TRUE
            -DOGRE_DEPENDENCIES_DIR=
            "-DRapidjson_HOME=${rapidjson_dir}"
            ${profile_options}
        BUILD_COMMAND "${CMAKE_COMMAND}" --build "${ogre_build}" --parallel ${jobs}
        INSTALL_COMMAND "${CMAKE_COMMAND}" --install "${ogre_build}"
        BUILD_BYPRODUCTS
            "${framework_dir}/Ogre.framework/Versions/3.0/Ogre"
            "${framework_dir}/OgreHlmsPbs.framework/Versions/3.0/OgreHlmsPbs"
            "${framework_dir}/OgreHlmsUnlit.framework/Versions/3.0/OgreHlmsUnlit"
            "${framework_dir}/RenderSystem_Metal.framework/Versions/3.0/RenderSystem_Metal"
        EXCLUDE_FROM_ALL TRUE)
    file(MAKE_DIRECTORY "${root}/home" "${root}/tmp")

    # Imported targets must name include directories that exist at generate
    # time; the backend install fills them before any consumer compiles.
    foreach(directory "${include_dir}" "${include_dir}/Hlms/Common" "${include_dir}/Hlms/Pbs" "${include_dir}/Hlms/Unlit" "${include_dir}/RenderSystems/Metal")
        file(MAKE_DIRECTORY "${directory}")
    endforeach()

    add_library(World3DBackend::OgreMain UNKNOWN IMPORTED GLOBAL)
    set_target_properties(World3DBackend::OgreMain PROPERTIES
        FRAMEWORK TRUE
        IMPORTED_LOCATION "${framework_dir}/Ogre.framework/Versions/3.0/Ogre"
        INTERFACE_INCLUDE_DIRECTORIES "${include_dir}")
    add_library(World3DBackend::HlmsPbs UNKNOWN IMPORTED GLOBAL)
    set_target_properties(World3DBackend::HlmsPbs PROPERTIES
        FRAMEWORK TRUE
        IMPORTED_LOCATION "${framework_dir}/OgreHlmsPbs.framework/Versions/3.0/OgreHlmsPbs"
        INTERFACE_INCLUDE_DIRECTORIES "${include_dir}/Hlms/Common;${include_dir}/Hlms/Pbs"
        INTERFACE_LINK_LIBRARIES World3DBackend::OgreMain)
    add_library(World3DBackend::HlmsUnlit UNKNOWN IMPORTED GLOBAL)
    set_target_properties(World3DBackend::HlmsUnlit PROPERTIES
        FRAMEWORK TRUE
        IMPORTED_LOCATION "${framework_dir}/OgreHlmsUnlit.framework/Versions/3.0/OgreHlmsUnlit"
        INTERFACE_INCLUDE_DIRECTORIES "${include_dir}/Hlms/Common;${include_dir}/Hlms/Unlit"
        INTERFACE_LINK_LIBRARIES World3DBackend::OgreMain)
    add_library(World3DBackend::RenderSystemMetal UNKNOWN IMPORTED GLOBAL)
    set_target_properties(World3DBackend::RenderSystemMetal PROPERTIES
        FRAMEWORK TRUE
        IMPORTED_LOCATION "${framework_dir}/RenderSystem_Metal.framework/Versions/3.0/RenderSystem_Metal"
        INTERFACE_INCLUDE_DIRECTORIES "${include_dir}/RenderSystems/Metal"
        INTERFACE_LINK_LIBRARIES World3DBackend::OgreMain)
    foreach(target OgreMain HlmsPbs HlmsUnlit RenderSystemMetal)
        add_dependencies(World3DBackend::${target} world3d_backend_ogre_next)
    endforeach()

    # W03-007: mandatory shader/HLMS media from the locked profile, copied
    # with its Samples/Media structure, hash-verified, read-only and bound to
    # the lock by a manifest. Versioned by backend version and revision.
    string(SUBSTRING "${WORLD3D_DEP_OGRE_NEXT_REVISION}" 0 12 short_revision)
    set(media_dir "${root}/media/ogre-next-${WORLD3D_DEP_OGRE_NEXT_VERSION}-${short_revision}")
    set(media_manifest "${media_dir}/World3DMedia.manifest")
    add_custom_command(OUTPUT "${media_manifest}"
        COMMAND "${CMAKE_COMMAND}"
            "-DPROFILE=${WORLD3D_DEP_OGRE_NEXT_BUILD_PROFILE}"
            "-DSOURCE=${ogre_source}"
            "-DDESTINATION=${media_dir}"
            "-DLOCK=${WORLD3D_DEPENDENCY_LOCK}"
            "-DVERSION=${WORLD3D_DEP_OGRE_NEXT_VERSION}"
            "-DREVISION=${WORLD3D_DEP_OGRE_NEXT_REVISION}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DStageMedia.cmake"
        DEPENDS world3d_backend_ogre_next
            "${root}/stamp/ogre-next/world3d_backend_ogre_next-done"
            "${WORLD3D_DEP_OGRE_NEXT_BUILD_PROFILE}"
            "${WORLD3D_DEPENDENCY_LOCK}"
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DStageMedia.cmake"
        COMMENT "Staging World3D backend media"
        VERBATIM)
    add_custom_target(world3d_backend_media DEPENDS "${media_manifest}")
    set_property(GLOBAL PROPERTY WORLD3D_BACKEND_METAL_LIBRARY_DIR "${framework_dir}")
    set_property(GLOBAL PROPERTY WORLD3D_BACKEND_METAL_MEDIA_DIR "${media_dir}")

    set(WORLD3D_BACKEND_MEDIA_DIR "${media_dir}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_MEDIA_TARGET world3d_backend_media PARENT_SCOPE)
    set(WORLD3D_BACKEND_LINK_TARGETS "World3DBackend::OgreMain;World3DBackend::HlmsPbs;World3DBackend::HlmsUnlit;World3DBackend::RenderSystemMetal" PARENT_SCOPE)
    set(WORLD3D_BACKEND_BUILD_TARGET world3d_backend_ogre_next PARENT_SCOPE)
    set(WORLD3D_BACKEND_DEFINITIONS "WORLD3D_BACKEND_METAL=1" PARENT_SCOPE)
    set(WORLD3D_BACKEND_INSTALL_DIR "${install_dir}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_LIBRARY_DIR "${framework_dir}" PARENT_SCOPE)
    set(WORLD3D_BACKEND_SUMMARY "OGRE-Next ${WORLD3D_DEP_OGRE_NEXT_VERSION} ${config} shared frameworks in ${framework_dir}" PARENT_SCOPE)
endfunction()

# Installs the four frameworks below <library_destination> and the media tree
# below <resource_destination>/World3D/Media. Media files are installed
# read-only; frameworks keep their symlinked bundle structure.
function(_world3d_install_backend_metal library_destination resource_destination component)
    get_property(library_dir GLOBAL PROPERTY WORLD3D_BACKEND_METAL_LIBRARY_DIR)
    get_property(media_dir GLOBAL PROPERTY WORLD3D_BACKEND_METAL_MEDIA_DIR)
    foreach(framework Ogre OgreHlmsPbs OgreHlmsUnlit RenderSystem_Metal)
        install(DIRECTORY "${library_dir}/${framework}.framework"
            DESTINATION "${library_destination}"
            USE_SOURCE_PERMISSIONS
            COMPONENT "${component}")
    endforeach()
    install(DIRECTORY "${media_dir}/"
        DESTINATION "${resource_destination}/World3D/Media"
        FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
        COMPONENT "${component}")
endfunction()
