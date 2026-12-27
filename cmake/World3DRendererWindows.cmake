# The Windows renderer: OGRE-Next with its Direct3D 11 render system, linked
# statically into openttd.exe. ADR-007 deferred this port; it exists as a trial
# build made with MinGW-w64 on macOS.
#
# The engine is not built here. WORLD3D_WINDOWS_OGRE_SOURCE_DIR and
# WORLD3D_WINDOWS_OGRE_BUILD_DIR name an OGRE-Next 3.0.0 tree that was already
# built with OGRE_STATIC=ON, by the same compiler and in Release.

function(add_world3d_windows_renderer)
    string(TOLOWER "${CMAKE_BUILD_TYPE}" profile)
    if(NOT MINGW OR NOT profile STREQUAL "release")
        message(FATAL_ERROR "The Windows World3D engine is a MinGW-w64 Release build only")
    endif()
    set(WORLD3D_WINDOWS_OGRE_SOURCE_DIR "" CACHE PATH "OGRE-Next source tree used for the Windows engine")
    set(WORLD3D_WINDOWS_OGRE_BUILD_DIR "" CACHE PATH "Static OGRE-Next build made from that tree")
    foreach(library RenderSystem_Direct3D11 OgreHlmsPbs OgreHlmsUnlit OgreMain)
        set(file "${WORLD3D_WINDOWS_OGRE_BUILD_DIR}/lib/lib${library}Static.a")
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "The Windows World3D engine needs ${file}")
        endif()
        list(APPEND libraries "${file}")
    endforeach()

    set(directory "${CMAKE_SOURCE_DIR}/src/video/cocoa")
    foreach(name frame_fence object_resources semantic_pass compositor texture_resources material_resources instance_resources instanced_hlms mesh_resources)
        list(APPEND engine_sources "${directory}/world3d_ogre_${name}.mm")
    endforeach()
    list(APPEND engine_sources "${directory}/world3d_candidate_bridge.mm")

    # A separate library, so that no other game source sees the engine headers.
    add_library(world3d_windows_renderer STATIC ${engine_sources})
    set_source_files_properties(${engine_sources} PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xc++")
    target_include_directories(world3d_windows_renderer SYSTEM PRIVATE
        "${WORLD3D_WINDOWS_OGRE_BUILD_DIR}/include"
        "${WORLD3D_WINDOWS_OGRE_SOURCE_DIR}/OgreMain/include"
        "${WORLD3D_WINDOWS_OGRE_SOURCE_DIR}/Components/Hlms/Common/include"
        "${WORLD3D_WINDOWS_OGRE_SOURCE_DIR}/Components/Hlms/Pbs/include"
        "${WORLD3D_WINDOWS_OGRE_SOURCE_DIR}/Components/Hlms/Unlit/include"
        "${WORLD3D_WINDOWS_OGRE_SOURCE_DIR}/RenderSystems/Direct3D11/include")
    target_compile_definitions(world3d_windows_renderer PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(world3d_windows_renderer PUBLIC ${libraries} d3d11 dxgi dxguid d3dcompiler)

    target_compile_definitions(openttd_lib PRIVATE "WORLD3D_CANDIDATE_PROFILE=\"${profile}\"")
    target_link_libraries(openttd_lib world3d_windows_renderer bcrypt)

    # Savegames and the title game are zlib streams. A cross compiler has no
    # system zlib, so a small static one (deflate and inflate only) may be named.
    set(WORLD3D_WINDOWS_ZLIB_DIR "" CACHE PATH "Directory with zlib.h and libz.a for savegame compression")
    if(WORLD3D_WINDOWS_ZLIB_DIR)
        set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/saveload/saveload.cpp" TARGET_DIRECTORY openttd_lib APPEND PROPERTY COMPILE_DEFINITIONS WITH_ZLIB)
        set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/saveload/saveload.cpp" TARGET_DIRECTORY openttd_lib APPEND PROPERTY INCLUDE_DIRECTORIES "${WORLD3D_WINDOWS_ZLIB_DIR}")
        target_link_libraries(openttd_lib "${WORLD3D_WINDOWS_ZLIB_DIR}/libz.a")
    endif()
endfunction()
