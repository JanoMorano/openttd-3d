# W03-018: the renderer's own build paths, on top of the lock-driven backend.
#
# The OGRE implementation lives only in the candidate bridge, which links
# World3DBackend::Renderer (cmake/World3DBackend.cmake). No OGRE stage, build
# or source directory is named here: the backend builds them from the
# repository lock, and this module only adds the application-side pieces --
# the bridge library, the hash-pinned HLMS disk caches and their manifest, and
# the packaged OpenGFX inputs.

include(World3DOpenGFX)
include(World3DExternalInputRoot)

function(_world3d_required_file path label)
    if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}" OR IS_DIRECTORY "${path}")
        message(FATAL_ERROR "W02 World3D requires regular ${label}: ${path}")
    endif()
endfunction()

function(_world3d_check_cache path expected_size expected_sha label)
    _world3d_required_file("${path}" "${label} cache")
    file(SIZE "${path}" actual_size)
    file(SHA256 "${path}" actual_sha)
    if(NOT actual_size EQUAL expected_size OR NOT actual_sha STREQUAL expected_sha)
        message(FATAL_ERROR "W02 World3D ${label} cache must match the accepted profile-specific bytes and SHA-256")
    endif()
endfunction()

# Parses the hash-pinned HLMS manifest: header, exact 47-entry 11/30/6 closure
# and well-formed entries. The staged media itself is produced by the backend
# build, so its bytes are verified by the world3d_media_contract target below.
function(_world3d_parse_media_manifest manifest)
    _world3d_required_file("${manifest}" "HLMS manifest")
    file(STRINGS "${manifest}" lines)
    list(LENGTH lines line_count)
    if(NOT line_count EQUAL 49)
        message(FATAL_ERROR "W02 World3D requires exactly 47 hash-pinned HLMS media entries")
    endif()
    list(GET lines 0 header)
    list(GET lines 1 count)
    if(NOT header STREQUAL "W02-HLMS-MANIFEST 1" OR NOT count STREQUAL "count 47")
        message(FATAL_ERROR "W02 World3D HLMS manifest header is invalid")
    endif()
    set(common 0)
    set(pbs 0)
    set(unlit 0)
    set(seen "")
    set(WORLD3D_MEDIA_RELATIVE "" PARENT_SCOPE)
    foreach(index RANGE 2 48)
        list(GET lines ${index} entry)
        string(REGEX MATCH "^([^ ]+) ([0-9a-f]+)$" matched "${entry}")
        if(NOT matched)
            message(FATAL_ERROR "W02 World3D HLMS manifest entry is malformed")
        endif()
        set(relative "${CMAKE_MATCH_1}")
        string(LENGTH "${CMAKE_MATCH_2}" hash_length)
        list(FIND seen "${relative}" duplicate_index)
        if(NOT hash_length EQUAL 64 OR duplicate_index GREATER -1 OR NOT "${relative}" MATCHES "^Hlms/(Common|Pbs|Unlit)/")
            message(FATAL_ERROR "W02 World3D HLMS manifest entry is duplicated or outside the accepted closure")
        endif()
        list(APPEND seen "${relative}")
        if(relative MATCHES "^Hlms/Common/")
            math(EXPR common "${common} + 1")
        elseif(relative MATCHES "^Hlms/Pbs/")
            math(EXPR pbs "${pbs} + 1")
        else()
            math(EXPR unlit "${unlit} + 1")
        endif()
        list(APPEND WORLD3D_MEDIA_RELATIVE "${relative}")
    endforeach()
    if(NOT common EQUAL 11 OR NOT pbs EQUAL 30 OR NOT unlit EQUAL 6)
        message(FATAL_ERROR "W02 World3D HLMS closure must be 11 Common, 30 PBS, 6 Unlit")
    endif()
    set(WORLD3D_MEDIA_RELATIVE "${WORLD3D_MEDIA_RELATIVE}" PARENT_SCOPE)
endfunction()

function(add_world3d_renderer)
    if(NOT APPLE OR NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64" OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 13.0)
        message(FATAL_ERROR "W02 World3D candidate bridge requires macOS arm64 with deployment target 13.0 or later")
    endif()
    set(WORLD3D_OPENGFX_SOURCE_DIR "" CACHE PATH "Absolute pinned OpenGFX 8.0 package source")
    set(WORLD3D_CACHE_PROFILE "" CACHE STRING "Required World3D cache profile: debug or release")
    set_property(CACHE WORLD3D_CACHE_PROFILE PROPERTY STRINGS debug release)
    if(NOT WORLD3D_CACHE_PROFILE MATCHES "^(debug|release)$")
        message(FATAL_ERROR "WITH_WORLD3D_ENGINE requires explicit WORLD3D_CACHE_PROFILE=debug or release")
    endif()
    string(TOLOWER "${CMAKE_BUILD_TYPE}" build_profile)
    if(NOT build_profile STREQUAL WORLD3D_CACHE_PROFILE)
        message(FATAL_ERROR "WORLD3D_CACHE_PROFILE must match CMAKE_BUILD_TYPE")
    endif()
    if(NOT TARGET World3DBackend::Renderer)
        message(FATAL_ERROR "add_world3d_renderer() must follow world3d_add_backend()")
    endif()
    if(NOT WORLD3D_BACKEND_PROFILE STREQUAL WORLD3D_CACHE_PROFILE)
        message(FATAL_ERROR "The World3D backend profile '${WORLD3D_BACKEND_PROFILE}' must match WORLD3D_CACHE_PROFILE")
    endif()
    world3d_external_input("${WORLD3D_OPENGFX_SOURCE_DIR}" directory "OpenGFX source")
    world3d_validate_opengfx_source("${WORLD3D_OPENGFX_SOURCE_DIR}")

    set(_cache_root "${CMAKE_SOURCE_DIR}/build/world3d-artifacts/W02-022/cache-${WORLD3D_CACHE_PROFILE}-corrected/run-1")
    if(WORLD3D_CACHE_PROFILE STREQUAL "debug")
        set(_pbs_name hlmsDiskCache-debug-pbs-v1.bin)
        set(_unlit_name hlmsDiskCache-debug-unlit-v1.bin)
        set(_pbs_size 32937)
        set(_unlit_size 18766)
        set(_pbs_sha c661b4e6c2c10a40b9c8c7d740823db06abc17947a3ed106d1c2f2059d409f59)
        set(_unlit_sha b4ffae41ffaa08aad342d848841fd3591b4c51f40ab7955fd575e139b8a35e33)
    else()
        set(_pbs_name hlmsDiskCache-release-pbs-v1.bin)
        set(_unlit_name hlmsDiskCache-release-unlit-v1.bin)
        set(_pbs_size 31210)
        set(_unlit_size 17353)
        set(_pbs_sha 650cb61e5f9fe7c41a5d09245d9e8a8fb0407c47fbdcd31c086b6bdc3f01238f)
        set(_unlit_sha f2122f5be6d1f3a674c65d8a9e1092667aea8cc9d1010a115d364b685f95a8bf)
    endif()
    set(WORLD3D_HLMS_PBS_CACHE "${_cache_root}/${_pbs_name}" CACHE FILEPATH "Accepted profile-specific PBS HlmsDiskCache")
    set(WORLD3D_HLMS_UNLIT_CACHE "${_cache_root}/${_unlit_name}" CACHE FILEPATH "Accepted profile-specific Unlit HlmsDiskCache")
    set(WORLD3D_HLMS_MANIFEST_INPUT "${CMAKE_SOURCE_DIR}/build/world3d-artifacts/W02-022/inputs/hlms-manifest-v1.txt" CACHE FILEPATH "Accepted 47-file HLMS manifest")
    world3d_external_input("${WORLD3D_HLMS_PBS_CACHE}" file "PBS cache")
    world3d_external_input("${WORLD3D_HLMS_UNLIT_CACHE}" file "Unlit cache")
    world3d_external_input("${WORLD3D_HLMS_MANIFEST_INPUT}" file "HLMS manifest")
    if(NOT WORLD3D_HLMS_PBS_CACHE MATCHES "/${_pbs_name}$" OR NOT WORLD3D_HLMS_UNLIT_CACHE MATCHES "/${_unlit_name}$")
        message(FATAL_ERROR "W02 World3D cache filenames must match the selected profile and HLMS class")
    endif()
    _world3d_check_cache("${WORLD3D_HLMS_PBS_CACHE}" ${_pbs_size} ${_pbs_sha} PBS)
    _world3d_check_cache("${WORLD3D_HLMS_UNLIT_CACHE}" ${_unlit_size} ${_unlit_sha} Unlit)
    _world3d_parse_media_manifest("${WORLD3D_HLMS_MANIFEST_INPUT}")
    # The backend stages the media during the build, so the pinned bytes are
    # verified then: every build of the bridge re-runs the closure check.
    set(media_stamp "${CMAKE_BINARY_DIR}/world3d/media-contract.stamp")
    add_custom_command(OUTPUT "${media_stamp}"
        COMMAND "${CMAKE_COMMAND}"
            "-DMANIFEST=${WORLD3D_HLMS_MANIFEST_INPUT}"
            "-DMEDIA_ROOT=${WORLD3D_BACKEND_MEDIA_DIR}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DVerifyMedia.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${media_stamp}"
        DEPENDS "${WORLD3D_HLMS_MANIFEST_INPUT}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DVerifyMedia.cmake" ${WORLD3D_BACKEND_MEDIA_TARGET}
        COMMENT "Verifying the pinned World3D HLMS media closure"
        VERBATIM)
    add_custom_target(world3d_media_contract DEPENDS "${media_stamp}")

    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/world3d")
    set(WORLD3D_CACHE_MANIFEST "${CMAKE_BINARY_DIR}/world3d/hlms-cache-manifest-v1.txt")
    file(WRITE "${WORLD3D_CACHE_MANIFEST}" "W02-HLMS-DISK-CACHE-MANIFEST 1\nprofile ${WORLD3D_CACHE_PROFILE}\ncount 2\npbs Resources/World3D/${_pbs_name} ${_pbs_size} ${_pbs_sha}\nunlit Resources/World3D/${_unlit_name} ${_unlit_size} ${_unlit_sha}\n")

    set(world3d_bridge_sources
        "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_frame_fence.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_object_resources.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_semantic_pass.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_candidate_bridge.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_compositor.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_material_resources.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instance_resources.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instanced_hlms.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_compositor.h"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_gui_upload_cache.h"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_candidate_bridge_api.h")
    add_library(world3d_candidate_bridge SHARED ${world3d_bridge_sources})
    target_include_directories(world3d_candidate_bridge PRIVATE "${CMAKE_SOURCE_DIR}/src/video/cocoa")
    target_link_libraries(world3d_candidate_bridge PRIVATE World3DBackend::Renderer "-framework Cocoa" "-framework QuartzCore" "-framework Metal")
    add_dependencies(world3d_candidate_bridge world3d_backend world3d_media_contract)
    set_target_properties(world3d_candidate_bridge PROPERTIES PREFIX "" OUTPUT_NAME "world3d_candidate_bridge" CXX_VISIBILITY_PRESET hidden OBJCXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0 BUILD_RPATH "@loader_path/../Frameworks" INSTALL_RPATH "@loader_path/../Frameworks")
    target_link_options(world3d_candidate_bridge PRIVATE "-Wl,-install_name,@rpath/world3d_candidate_bridge.dylib")
    set(world3d_prefix_map_flags
        "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-ffile-prefix-map=${CMAKE_BINARY_DIR}=."
        "-fmacro-prefix-map=${CMAKE_BINARY_DIR}=."
        "-ffile-prefix-map=${WORLD3D_BACKEND_ROOT}=."
        "-fmacro-prefix-map=${WORLD3D_BACKEND_ROOT}=.")
    target_compile_options(world3d_candidate_bridge PRIVATE ${world3d_prefix_map_flags})
    if(BUILD_TESTING)
        add_executable(world3d_primitives_golden_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_primitives_golden_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_semantic_pass.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_material_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_object_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instance_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instanced_hlms.mm")
        target_link_libraries(world3d_primitives_golden_metal PRIVATE World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        target_sources(world3d_primitives_golden_metal PRIVATE "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm")
        add_dependencies(world3d_primitives_golden_metal world3d_backend world3d_media_contract)
        set_target_properties(world3d_primitives_golden_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_instance_resources_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_frame_fence.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_object_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_instance_resources_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instance_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instanced_hlms.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_material_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm")
        target_link_libraries(world3d_instance_resources_metal PRIVATE world3d_candidate_bridge World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        target_sources(world3d_instance_resources_metal PRIVATE "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm")
        target_compile_definitions(world3d_instance_resources_metal PRIVATE
            "WORLD3D_INSTANCE_TEST_PBS_CACHE=\"${WORLD3D_HLMS_PBS_CACHE}\""
            "WORLD3D_INSTANCE_TEST_UNLIT_CACHE=\"${WORLD3D_HLMS_UNLIT_CACHE}\"")
        add_dependencies(world3d_instance_resources_metal world3d_backend world3d_media_contract)
        set_target_properties(world3d_instance_resources_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_indexed_material_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_indexed_material_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_semantic_pass.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_material_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instance_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instanced_hlms.mm")
        target_link_libraries(world3d_indexed_material_metal PRIVATE World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        add_dependencies(world3d_indexed_material_metal world3d_backend world3d_media_contract)
        set_target_properties(world3d_indexed_material_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_texture_bridge_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_texture_bridge_metal.mm")
        target_link_libraries(world3d_texture_bridge_metal PRIVATE world3d_candidate_bridge "-framework Cocoa")
        target_compile_definitions(world3d_texture_bridge_metal PRIVATE
            "WORLD3D_TEXTURE_BRIDGE_TEST_PBS_CACHE=\"${WORLD3D_HLMS_PBS_CACHE}\""
            "WORLD3D_TEXTURE_BRIDGE_TEST_UNLIT_CACHE=\"${WORLD3D_HLMS_UNLIT_CACHE}\"")
        set_target_properties(world3d_texture_bridge_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_texture_resources_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_texture_resources_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.h"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm")
        target_link_libraries(world3d_texture_resources_metal PRIVATE World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        add_dependencies(world3d_texture_resources_metal world3d_backend)
        set_target_properties(world3d_texture_resources_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_material_resources_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_material_resources_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_material_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm")
        target_link_libraries(world3d_material_resources_metal PRIVATE world3d_candidate_bridge World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        target_sources(world3d_material_resources_metal PRIVATE
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_texture_resources.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_instanced_hlms.mm")
        target_compile_definitions(world3d_material_resources_metal PRIVATE
            "WORLD3D_MATERIAL_TEST_PBS_CACHE=\"${WORLD3D_HLMS_PBS_CACHE}\""
            "WORLD3D_MATERIAL_TEST_UNLIT_CACHE=\"${WORLD3D_HLMS_UNLIT_CACHE}\"")
        add_dependencies(world3d_material_resources_metal world3d_backend world3d_media_contract)
        set_target_properties(world3d_material_resources_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_mesh_resources_metal EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/src/tests/world3d_mesh_resources_metal.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_ogre_mesh_resources.mm")
        target_link_libraries(world3d_mesh_resources_metal PRIVATE world3d_candidate_bridge World3DBackend::Renderer "-framework Cocoa" "-framework Metal")
        target_compile_definitions(world3d_mesh_resources_metal PRIVATE
            "WORLD3D_MESH_TEST_PBS_CACHE=\"${WORLD3D_HLMS_PBS_CACHE}\""
            "WORLD3D_MESH_TEST_UNLIT_CACHE=\"${WORLD3D_HLMS_UNLIT_CACHE}\"")
        add_dependencies(world3d_mesh_resources_metal world3d_backend world3d_media_contract)
        set_target_properties(world3d_mesh_resources_metal PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
    endif()
    target_compile_options(openttd_lib PRIVATE ${world3d_prefix_map_flags})
    target_compile_options(openttd PRIVATE ${world3d_prefix_map_flags})
    target_compile_definitions(openttd_lib PRIVATE "WORLD3D_CANDIDATE_PROFILE=\"${WORLD3D_CACHE_PROFILE}\"")

    option(WORLD3D_W02_014_TEST_RENDERER_CONTRACT "Build the non-shippable W02-014 Metal failure test bridge" OFF)
    if(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
        set(WORLD3D_W02_014_TEST_OGRE_STAGE_DIR "" CACHE PATH "Patched non-shippable W02-014 OGRE Metal stage")
        set(WORLD3D_W02_014_TEST_OGRE_BUILD_DIR "" CACHE PATH "Matching patched W02-014 OGRE generated-header build")
        set(WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR "" CACHE PATH "Patched W02-014 OGRE source")
        foreach(required "${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}" "${WORLD3D_W02_014_TEST_OGRE_BUILD_DIR}" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}")
            world3d_external_input("${required}" directory "non-shippable W02-014 OGRE test input")
        endforeach()
        file(REAL_PATH "${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}" w02_014_test_stage_real)
        file(REAL_PATH "${WORLD3D_BACKEND_ROOT}" w02_014_production_stage_real)
        if(w02_014_test_stage_real MATCHES "^${w02_014_production_stage_real}(/|$)")
            message(FATAL_ERROR "W02-014 test renderer must use a separate patched OGRE stage")
        endif()
        _world3d_required_file("${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}/W02-014-test-renderer-contract.json" "W02-014 non-shippable stage identity")
        file(READ "${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}/W02-014-test-renderer-contract.json" w02_014_identity)
        if(NOT w02_014_identity MATCHES "non-shippable-w02-014-test-renderer" OR NOT w02_014_identity MATCHES "ogre-next-v3.0.0-w02-014-test-metal-nextdrawable.patch")
            message(FATAL_ERROR "W02-014 test stage identity or patch provenance is invalid")
        endif()
        _world3d_required_file("${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/RenderSystems/Metal/include/OgreMetalWindow.h" "W02-014 patched Metal header")
        file(READ "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/RenderSystems/Metal/include/OgreMetalWindow.h" w02_014_metal_header)
        if(NOT w02_014_metal_header MATCHES "OGRE_W02_014_TEST_METAL_NEXT_DRAWABLE")
            message(FATAL_ERROR "W02-014 test source does not contain the required Metal patch marker")
        endif()
        foreach(framework Ogre OgreHlmsPbs OgreHlmsUnlit RenderSystem_Metal)
            _world3d_required_file("${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}/Frameworks/${framework}.framework/Versions/3.0/${framework}" "W02-014 ${framework} test framework")
            add_library(World3DW02014::${framework} UNKNOWN IMPORTED)
            set_target_properties(World3DW02014::${framework} PROPERTIES FRAMEWORK TRUE IMPORTED_LOCATION "${WORLD3D_W02_014_TEST_OGRE_STAGE_DIR}/Frameworks/${framework}.framework/Versions/3.0/${framework}")
        endforeach()
        add_library(world3d_w02_014_test_bridge SHARED EXCLUDE_FROM_ALL ${world3d_bridge_sources})
        target_compile_definitions(world3d_w02_014_test_bridge PRIVATE WORLD3D_W02_014_TEST_RENDERER_CONTRACT=1 OGRE_W02_014_TEST_METAL_NEXT_DRAWABLE=1)
        target_include_directories(world3d_w02_014_test_bridge PRIVATE "${CMAKE_SOURCE_DIR}/src/video/cocoa" "${WORLD3D_W02_014_TEST_OGRE_BUILD_DIR}/include" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/RenderSystems/Metal/include" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/RenderSystems/Metal/include/Windowing/OSX" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/RenderSystems/Metal/src" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/OgreMain/include" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/Components/Hlms/Common/include" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/Components/Hlms/Pbs/include" "${WORLD3D_W02_014_TEST_OGRE_SOURCE_DIR}/Components/Hlms/Unlit/include")
        target_link_libraries(world3d_w02_014_test_bridge PRIVATE World3DW02014::Ogre World3DW02014::OgreHlmsPbs World3DW02014::OgreHlmsUnlit World3DW02014::RenderSystem_Metal "-framework Cocoa" "-framework QuartzCore" "-framework Metal")
        set_target_properties(world3d_w02_014_test_bridge PROPERTIES PREFIX "" OUTPUT_NAME "world3d_candidate_bridge" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/w02-014-test-bridge" CXX_VISIBILITY_PRESET hidden OBJCXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0 BUILD_RPATH "@loader_path/../Frameworks")
		target_link_options(world3d_w02_014_test_bridge PRIVATE "-Wl,-install_name,@rpath/world3d_candidate_bridge.dylib")
        target_compile_options(world3d_w02_014_test_bridge PRIVATE ${world3d_prefix_map_flags})
		target_compile_definitions(openttd_lib PRIVATE WORLD3D_W02_014_TEST_RENDERER_CONTRACT=1)
		add_dependencies(openttd world3d_w02_014_test_bridge)
        add_custom_target(world3d_w02_014_test_renderer_contract DEPENDS world3d_w02_014_test_bridge)
        add_executable(world3d_w02_014_native_fault_selftest EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
            "${CMAKE_SOURCE_DIR}/tools/world3d/ogre-metal-failure-paths/w02-014-native-fault-selftest.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_runtime_owner.mm"
            "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_candidate_package.mm"
            "${CMAKE_SOURCE_DIR}/src/world3d/package_root.cpp")
        target_compile_definitions(world3d_w02_014_native_fault_selftest PRIVATE WORLD3D_W02_014_TEST_RENDERER_CONTRACT=1 WORLD3D_CANDIDATE_PROFILE=\"${WORLD3D_CACHE_PROFILE}\")
        target_include_directories(world3d_w02_014_native_fault_selftest PRIVATE "${CMAKE_SOURCE_DIR}/src")
        target_precompile_headers(world3d_w02_014_native_fault_selftest PRIVATE "${CMAKE_SOURCE_DIR}/src/stdafx.h")
        target_link_libraries(world3d_w02_014_native_fault_selftest PRIVATE "-framework Cocoa" "-framework QuartzCore" "-framework Metal" "-framework Security")
        set_target_properties(world3d_w02_014_native_fault_selftest PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_executable(world3d_runtime_counts_topology_selftest EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/tools/world3d/ogre-metal-failure-paths/runtime-counts-topology-selftest.mm")
        target_include_directories(world3d_runtime_counts_topology_selftest PRIVATE "${CMAKE_SOURCE_DIR}/src")
        target_link_libraries(world3d_runtime_counts_topology_selftest PRIVATE "-framework Cocoa")
        set_target_properties(world3d_runtime_counts_topology_selftest PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
        add_custom_target(world3d_runtime_counts_contract
            COMMAND node "${CMAKE_SOURCE_DIR}/tools/world3d/ogre-metal-failure-paths/runtime-counts-contract.mjs" "$<TARGET_FILE:world3d_runtime_counts_topology_selftest>"
            DEPENDS world3d_runtime_counts_topology_selftest)
    endif()
    add_executable(world3d_runtime_owner_selftest EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/src/3rdparty/fmt/format.cc"
        "${CMAKE_SOURCE_DIR}/src/world3d/frontend/render_guard.cpp"
        "${CMAKE_SOURCE_DIR}/tools/world3d/ogre-metal-failure-paths/runtime-owner-selftest.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_runtime_owner.mm"
        "${CMAKE_SOURCE_DIR}/src/video/cocoa/world3d_candidate_package.mm"
        "${CMAKE_SOURCE_DIR}/src/world3d/package_root.cpp")
    target_compile_definitions(world3d_runtime_owner_selftest PRIVATE WORLD3D_RUNTIME_OWNER_SELFTEST=1 WORLD3D_CANDIDATE_PROFILE=\"${WORLD3D_CACHE_PROFILE}\")
    target_include_directories(world3d_runtime_owner_selftest PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_precompile_headers(world3d_runtime_owner_selftest PRIVATE "${CMAKE_SOURCE_DIR}/src/stdafx.h")
    target_link_libraries(world3d_runtime_owner_selftest PRIVATE "-framework Cocoa" "-framework QuartzCore" "-framework Metal" "-framework Security")
    set_target_properties(world3d_runtime_owner_selftest PROPERTIES OSX_ARCHITECTURES arm64 OSX_DEPLOYMENT_TARGET 13.0)
    set_target_properties(openttd PROPERTIES
        BUILD_WITH_INSTALL_RPATH YES
        INSTALL_RPATH "@executable_path/../Frameworks")
    set(WORLD3D_MEDIA_RELATIVE "${WORLD3D_MEDIA_RELATIVE}" PARENT_SCOPE)
    # The install rules read the staged media from the backend, not from a stage.
    set(WORLD3D_MEDIA_ROOT "${WORLD3D_BACKEND_MEDIA_DIR}" PARENT_SCOPE)
    set(WORLD3D_CACHE_MANIFEST "${WORLD3D_CACHE_MANIFEST}" PARENT_SCOPE)
    set(WORLD3D_OPENGFX_SOURCE_DIR "${WORLD3D_OPENGFX_SOURCE_DIR}" PARENT_SCOPE)
endfunction()
