include(GNUInstallDirs)

# The W02-014 native failure bridge is a deliberately isolated test artifact.
# The test bridge has no install rule; refuse an attempted package/install run.
if(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
    install(CODE "message(FATAL_ERROR \"WORLD3D_W02_014_TEST_RENDERER_CONTRACT is non-shippable and cannot be installed\")")
endif()

# If requested, use FHS layout; otherwise fall back to a flat layout.
if(OPTION_INSTALL_FHS)
    set(BINARY_DESTINATION_DIR "${CMAKE_INSTALL_BINDIR}")
    set(DATA_DESTINATION_DIR "${CMAKE_INSTALL_DATADIR}/${BINARY_NAME}")
    set(DOCS_DESTINATION_DIR "${CMAKE_INSTALL_DOCDIR}")
    set(MAN_DESTINATION_DIR "${CMAKE_INSTALL_MANDIR}")
else()
    if(APPLE)
        set(BINARY_DESTINATION_DIR "../MacOS")
    else()
        set(BINARY_DESTINATION_DIR ".")
    endif()
    set(DATA_DESTINATION_DIR ".")
    set(DOCS_DESTINATION_DIR ".")
    set(MAN_DESTINATION_DIR ".")
endif()

install(TARGETS openttd
        RUNTIME
            DESTINATION ${BINARY_DESTINATION_DIR}
            COMPONENT Runtime
        )

# W02-022 A3b2: the candidate bridge is the only packaged OGRE image. The
# ordinary executable deliberately receives none of these payloads.
if(APPLE AND WITH_WORLD3D_ENGINE AND NOT OPTION_DEDICATED)
    get_filename_component(world3d_png_library "${PNG_LIBRARY}" REALPATH)
    install(FILES "${world3d_png_library}"
            DESTINATION ../Frameworks
            RENAME libpng16.16.dylib
            COMPONENT Runtime)
    install(TARGETS world3d_candidate_bridge
            LIBRARY DESTINATION ../PlugIns
            COMPONENT Runtime)
    foreach(world3d_framework Ogre OgreHlmsPbs OgreHlmsUnlit RenderSystem_Metal)
        install(DIRECTORY "${WORLD3D_BACKEND_LIBRARY_DIR}/${world3d_framework}.framework"
                DESTINATION ../Frameworks
                COMPONENT Runtime)
    endforeach()
    foreach(world3d_media_relative IN LISTS WORLD3D_MEDIA_RELATIVE)
        get_filename_component(world3d_media_directory "${world3d_media_relative}" DIRECTORY)
        install(FILES "${WORLD3D_MEDIA_ROOT}/${world3d_media_relative}"
                DESTINATION "../Resources/Media/${world3d_media_directory}"
                COMPONENT Runtime)
    endforeach()
    install(FILES
                "${WORLD3D_HLMS_MANIFEST_INPUT}"
                "${WORLD3D_CACHE_MANIFEST}"
                "${WORLD3D_HLMS_PBS_CACHE}"
                "${WORLD3D_HLMS_UNLIT_CACHE}"
            DESTINATION ../Resources/World3D
            COMPONENT Runtime)
endif()

# W02-024: source validation is deliberately repeated in the install graph.
# CPack is monolithic, so a post-configure source mutation cannot reach the
# bundle just because configure-time admission already succeeded.
if(APPLE AND WITH_WORLD3D_ENGINE AND NOT OPTION_DEDICATED)
    install(CODE
        "include(\"${CMAKE_SOURCE_DIR}/cmake/World3DOpenGFX.cmake\")
world3d_validate_opengfx_source(\"${WORLD3D_OPENGFX_SOURCE_DIR}\")"
        COMPONENT language_files)
endif()

if (NOT EMSCRIPTEN)
    # Emscripten embeds these files in openttd.data.
    # See CMakeLists.txt in the root.
    install(DIRECTORY
                    ${CMAKE_BINARY_DIR}/lang
                    ${CMAKE_BINARY_DIR}/baseset
                    ${CMAKE_BINARY_DIR}/ai
                    ${CMAKE_BINARY_DIR}/game
                    ${CMAKE_SOURCE_DIR}/bin/scripts
            DESTINATION ${DATA_DESTINATION_DIR}
            COMPONENT language_files
            REGEX "ai/[^\.]+$" EXCLUDE # Ignore subdirs in ai dir
    )
else()
    install(FILES
                ${CMAKE_BINARY_DIR}/openttd.js
                ${CMAKE_BINARY_DIR}/openttd.wasm
                ${CMAKE_BINARY_DIR}/openttd.data
            DESTINATION ${BINARY_DESTINATION_DIR}
            COMPONENT Runtime
    )
endif()

# W02-024: CMake's regular baseset install may contain locally supplied
# OpenGFX bytes. Install the already configured, hash-pinned source last so
# the engine-on macOS bundle always owns its complete OpenGFX 8.0 closure.
if(APPLE AND WITH_WORLD3D_ENGINE AND NOT OPTION_DEDICATED)
    install(CODE
        "include(\"${CMAKE_SOURCE_DIR}/cmake/World3DOpenGFX.cmake\")
world3d_validate_opengfx_source(\"${WORLD3D_OPENGFX_SOURCE_DIR}\")"
        COMPONENT language_files)
    foreach(world3d_opengfx_entry IN LISTS WORLD3D_OPENGFX_FILES)
        string(REPLACE "|" ";" world3d_opengfx_fields "${world3d_opengfx_entry}")
        list(GET world3d_opengfx_fields 0 world3d_opengfx_name)
        install(FILES "${WORLD3D_OPENGFX_SOURCE_DIR}/${world3d_opengfx_name}"
                DESTINATION ../Resources/baseset
                COMPONENT language_files)
    endforeach()
    install(CODE
        "include(\"${CMAKE_SOURCE_DIR}/cmake/World3DOpenGFX.cmake\")
world3d_validate_opengfx_package(\"\${CMAKE_INSTALL_PREFIX}/../Resources/baseset\")"
        COMPONENT language_files)
endif()

install(FILES
                ${CMAKE_SOURCE_DIR}/COPYING.md
                ${CMAKE_SOURCE_DIR}/CREDITS.md
                ${CMAKE_SOURCE_DIR}/CONTRIBUTING.md
                ${CMAKE_SOURCE_DIR}/changelog.md
                ${CMAKE_SOURCE_DIR}/known-bugs.md
        DESTINATION ${DOCS_DESTINATION_DIR}
        COMPONENT docs)

# README.md carries the World3D roadmap. A dedicated runtime must not package
# that engine reference, and it has no in-game help UI that consumes it.
if(NOT OPTION_DEDICATED)
    install(FILES ${CMAKE_SOURCE_DIR}/README.md
            DESTINATION ${DOCS_DESTINATION_DIR}
            COMPONENT docs)
endif()

install(FILES
                ${CMAKE_SOURCE_DIR}/docs/admin_network.md
                ${CMAKE_SOURCE_DIR}/docs/debugging_desyncs.md
                ${CMAKE_SOURCE_DIR}/docs/desync.md
                ${CMAKE_SOURCE_DIR}/docs/directory_structure.md
                ${CMAKE_SOURCE_DIR}/docs/eints.md
                ${CMAKE_SOURCE_DIR}/docs/fonts.md
                ${CMAKE_SOURCE_DIR}/docs/game_coordinator.md
                ${CMAKE_SOURCE_DIR}/docs/linkgraph.md
                ${CMAKE_SOURCE_DIR}/docs/logging_and_performance_metrics.md
                ${CMAKE_SOURCE_DIR}/docs/multiplayer.md
                ${CMAKE_SOURCE_DIR}/docs/savegame_format.md
                ${CMAKE_SOURCE_DIR}/docs/symbol_server.md
                ${CMAKE_SOURCE_DIR}/docs/obg_format.txt
                ${CMAKE_SOURCE_DIR}/docs/obm_format.txt
                ${CMAKE_SOURCE_DIR}/docs/obs_format.txt
        DESTINATION ${DOCS_DESTINATION_DIR}/docs
        COMPONENT docs)

# A Linux manual only makes sense when using FHS. Otherwise it is a very odd
# file with little context to what it is.
if(OPTION_INSTALL_FHS)
    set(MAN_SOURCE_FILE ${CMAKE_SOURCE_DIR}/docs/openttd.6)
    set(MAN_BINARY_FILE ${CMAKE_BINARY_DIR}/docs/${BINARY_NAME}.6)
    install(CODE
            "
                execute_process(COMMAND ${CMAKE_COMMAND} -E copy ${MAN_SOURCE_FILE} ${MAN_BINARY_FILE})
                execute_process(COMMAND gzip -9 -n -f ${MAN_BINARY_FILE})
            "
            COMPONENT manual)
    install(FILES
                    ${MAN_BINARY_FILE}.gz
            DESTINATION ${MAN_DESTINATION_DIR}/man6
            COMPONENT manual)
endif()

if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
    install(DIRECTORY
                    ${CMAKE_BINARY_DIR}/media/icons
                    ${CMAKE_BINARY_DIR}/media/pixmaps
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}
            COMPONENT media)

    install(FILES
                    ${CMAKE_BINARY_DIR}/media/${BINARY_NAME}.desktop
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
            COMPONENT menu)
endif()

if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
    set(ARCHITECTURE "amd64")
else()
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" ARCHITECTURE)
endif()

# Windows is a bit more annoying to detect; using the size of void pointer
# seems to be the most robust.
if(WIN32)
    # Check if the MSVC platform has been defined
    if ("$ENV{Platform}" STREQUAL "arm64")
        set(ARCHITECTURE "arm64")
    else()
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(ARCHITECTURE "win64")
        else()
            set(ARCHITECTURE "win32")
        endif()
    endif()
endif()
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" ARCHITECTURE)
endif()

set(CPACK_SYSTEM_NAME "${ARCHITECTURE}")

set(CPACK_PACKAGE_NAME "openttd")
set(CPACK_PACKAGE_VENDOR "OpenTTD")
set(CPACK_PACKAGE_DESCRIPTION "OpenTTD")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "OpenTTD")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://www.openttd.org/")
set(CPACK_PACKAGE_CONTACT "OpenTTD <info@openttd.org>")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "OpenTTD")
set(CPACK_PACKAGE_CHECKSUM "SHA256")

if((APPLE OR WIN32) AND EXISTS ${PANDOC_EXECUTABLE})
    execute_process(COMMAND ${PANDOC_EXECUTABLE} "${CMAKE_SOURCE_DIR}/COPYING.md" -s -o "${CMAKE_BINARY_DIR}/COPYING.rtf")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_BINARY_DIR}/COPYING.rtf")
else()
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/COPYING.md")
endif()

set(CPACK_RESOURCE_FILE_README "${CMAKE_SOURCE_DIR}/README.md")
set(CPACK_MONOLITHIC_INSTALL YES)
set(CPACK_PACKAGE_EXECUTABLES "openttd;OpenTTD")
set(CPACK_STRIP_FILES YES)
set(CPACK_OUTPUT_FILE_PREFIX "bundles")

if(APPLE)
    # Stripping would produce unreadable stacktraces.
    set(CPACK_STRIP_FILES NO)
    set(CPACK_GENERATOR "Bundle")
    include(PackageBundle)

    if (APPLE_UNIVERSAL_PACKAGE)
        set(CPACK_PACKAGE_FILE_NAME "openttd-#CPACK_PACKAGE_VERSION#-macos-universal")
    else()
        set(CPACK_PACKAGE_FILE_NAME "openttd-#CPACK_PACKAGE_VERSION#-macos-${CPACK_SYSTEM_NAME}")
    endif()
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
    if(OPTION_USE_NSIS)
        list(APPEND CPACK_GENERATOR "NSIS")
        include(PackageNSIS)
    endif()

    set(CPACK_PACKAGE_FILE_NAME "openttd-#CPACK_PACKAGE_VERSION#-windows-${CPACK_SYSTEM_NAME}")

    if(DEFINED ENV{AZURE_CODESIGN_PROFILE_NAME})
      add_custom_command(TARGET openttd
        POST_BUILD
        COMMAND "${CMAKE_SOURCE_DIR}/os/windows/sign.bat" "${BINARY_DESTINATION_DIR}"
      )
    endif()
elseif(UNIX)
    # With FHS, we can create deb/rpm/... Without it, they would be horribly broken
    # and not work. The other way around is also true; with FHS they are not
    # usable, and only flat formats work.
    if(OPTION_PACKAGE_DEPENDENCIES)
        set(CPACK_GENERATOR "TXZ")
        set(PLATFORM "generic")
    elseif(NOT OPTION_INSTALL_FHS)
        set(CPACK_GENERATOR "TXZ")
        set(PLATFORM "unknown")
    else()
        if(EXISTS "/etc/os-release")
            file(STRINGS "/etc/os-release" OS_RELEASE_LIKE_CONTENTS REGEX "^ID_LIKE=")
            if (OS_RELEASE_LIKE_CONTENTS)
                string(REGEX MATCH "ID_LIKE=\\\"?([^\\\"]+)" _ ${OS_RELEASE_LIKE_CONTENTS})
	            string(REGEX MATCHALL "([^ ]+)" DISTRO_LIKE_IDS ${CMAKE_MATCH_1})
            endif()
            if (DISTRO_LIKE_IDS)
                set(DISTRO_IDS ${DISTRO_LIKE_IDS})
            else()
                file(STRINGS "/etc/os-release" OS_RELEASE_CONTENTS REGEX "^ID=")
                string(REGEX MATCH "ID=(.*)" _ ${OS_RELEASE_CONTENTS})
                set(DISTRO_IDS ${CMAKE_MATCH_1})
            endif()
            if("arch" IN_LIST DISTRO_IDS)
                set(PLATFORM "arch")
                set(CPACK_GENERATOR "TXZ")
            elseif("fedora" IN_LIST DISTRO_IDS OR "rhel" IN_LIST DISTRO_IDS)
                set(PLATFORM "fedora")
                set(CPACK_GENERATOR "RPM")
                include(PackageRPM)
            elseif("debian" IN_LIST DISTRO_IDS OR "ubuntu" IN_LIST DISTRO_IDS OR "linuxmint" IN_LIST DISTRO_IDS)
                file(STRINGS "/etc/os-release" OS_RELEASE_CODENAME REGEX "^VERSION_CODENAME=")
                string(REGEX MATCH "VERSION_CODENAME=(.*)" _ ${OS_RELEASE_CODENAME})
                set(RELEASE_CODENAME ${CMAKE_MATCH_1})
                string(TOLOWER "${DISTRO_ID}-${RELEASE_CODENAME}" PLATFORM)

                set(CPACK_GENERATOR "DEB")
                include(PackageDeb)
            else()
                set(UNSUPPORTED_PLATFORM_NAME "Linux distribution '${DISTRO_ID}' from /etc/os-release")
            endif()
        else()
            find_program(LSB_RELEASE_EXEC lsb_release)
            execute_process(COMMAND ${LSB_RELEASE_EXEC} -is
                OUTPUT_VARIABLE LSB_RELEASE_ID
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if(LSB_RELEASE_ID)
                if(LSB_RELEASE_ID STREQUAL "Ubuntu" OR LSB_RELEASE_ID STREQUAL "Debian" OR LSB_RELEASE_ID STREQUAL "Linuxmint")
                    execute_process(COMMAND ${LSB_RELEASE_EXEC} -cs
                        OUTPUT_VARIABLE LSB_RELEASE_CODENAME
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                    )
                    string(TOLOWER "${LSB_RELEASE_ID}-${LSB_RELEASE_CODENAME}" PLATFORM)

                    set(CPACK_GENERATOR "DEB")
                    include(PackageDeb)
                elseif(LSB_RELEASE_ID STREQUAL "Fedora")
                    set(PLATFORM "fedora")
                    set(CPACK_GENERATOR "RPM")
                    include(PackageRPM)
                else()
                    set(UNSUPPORTED_PLATFORM_NAME "LSB-based Linux distribution '${LSB_RELEASE_ID}'")
                endif()
            else()
                set(UNSUPPORTED_PLATFORM_NAME "Linux distribution")
            endif()
        endif()

        if(NOT PLATFORM)
            set(PLATFORM "generic")
            set(CPACK_GENERATOR "TXZ")
            message(WARNING "Unknown ${UNSUPPORTED_PLATFORM_NAME} found for packaging; can only pack to a txz. Please consider creating a Pull Request to add support for this distribution.")
        endif()
    endif()

    set(CPACK_PACKAGE_FILE_NAME "openttd-#CPACK_PACKAGE_VERSION#-linux-${PLATFORM}-${CPACK_SYSTEM_NAME}")

else()
    message(FATAL_ERROR "Unknown OS found for packaging; please consider creating a Pull Request to add support for this OS.")
endif()

include(CPack)

if(OPTION_PACKAGE_DEPENDENCIES)
    # Install all dependencies we can resolve, with the exception of ones that
    # every Linux machine should have. This should make this build as generic
    # as possible, where it runs on any machine with the same or newer libc
    # than the one this is compiled with.
    # We copy these libraries into lib/ folder, so they can be found on game
    # startup. See comment in root CMakeLists.txt for how this works exactly.
    install(CODE [[
        file(GET_RUNTIME_DEPENDENCIES
                RESOLVED_DEPENDENCIES_VAR DEPENDENCIES
                UNRESOLVED_DEPENDENCIES_VAR UNRESOLVED_DEPENDENCIES
                EXECUTABLES openttd
                POST_EXCLUDE_REGEXES "ld-linux|libc.so|libdl.so|libm.so|libgcc_s.so|libpthread.so|librt.so|libstdc...so")
        file(INSTALL
                DESTINATION "${CMAKE_INSTALL_PREFIX}/lib"
                FILES ${DEPENDENCIES}
                FOLLOW_SYMLINK_CHAIN)

        # This should not be possible, but error out when a dependency cannot
        # be resolved.
        list(LENGTH UNRESOLVED_DEPENDENCIES UNRESOLVED_LENGTH)
        if(${UNRESOLVED_LENGTH} GREATER 0)
            message(FATAL_ERROR "Unresolved dependencies: ${UNRESOLVED_DEPENDENCIES}")
        endif()
    ]])
endif()
