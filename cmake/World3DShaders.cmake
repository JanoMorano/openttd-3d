# W03-009: offline Metal shader compilation for World3D.
#
# world3d_add_metal_library(<target> OUTPUT <name.metallib> SOURCES <a.metal>...)
# compiles every source to its own .air object and links them into one
# .metallib, so editing one shader recompiles only that object and relinks.
# Every output depends on its source, on this module and on the recorded
# compiler identity (a stamp regenerated whenever `xcrun metal --version`
# changes), so a toolchain update rebuilds everything. Output is deterministic:
# sources are compiled in sorted order, absolute build paths are mapped away
# and no debug information or timestamp is embedded. A manifest next to the
# library lists the tool version and the SHA-256 of every source, object and the
# library. Only the .metallib is meant for packaging; the compiler is a build
# tool and never enters the package.

include_guard(GLOBAL)

function(_world3d_metal_tool out)
    execute_process(COMMAND xcrun -sdk macosx -f metal OUTPUT_VARIABLE metal OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE metal_result ERROR_QUIET)
    execute_process(COMMAND xcrun -sdk macosx -f metallib OUTPUT_VARIABLE metallib OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE metallib_result ERROR_QUIET)
    execute_process(COMMAND xcrun -sdk macosx metal --version OUTPUT_VARIABLE version ERROR_VARIABLE version_error RESULT_VARIABLE version_result)
    if(NOT metal_result EQUAL 0 OR NOT metallib_result EQUAL 0 OR NOT version_result EQUAL 0)
        message(FATAL_ERROR "World3D shaders need the Xcode Metal Toolchain (xcrun metal failed: ${version_error}). Install it with: xcodebuild -downloadComponent MetalToolchain")
    endif()
    string(REGEX REPLACE "\n.*" "" version "${version}")
    set(${out}_METAL "${metal}" PARENT_SCOPE)
    set(${out}_METALLIB "${metallib}" PARENT_SCOPE)
    set(${out}_VERSION "${version}" PARENT_SCOPE)
endfunction()

function(world3d_add_metal_library target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "OUTPUT" "SOURCES")
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_OUTPUT OR NOT arg_SOURCES)
        message(FATAL_ERROR "world3d_add_metal_library(<target> OUTPUT <name.metallib> SOURCES <file.metal>...)")
    endif()
    _world3d_metal_tool(tool)

    set(directory "${CMAKE_CURRENT_BINARY_DIR}/${target}")
    file(MAKE_DIRECTORY "${directory}/air")
    # Tool identity: rewritten only when the text changes, so an unchanged
    # toolchain never triggers a rebuild and a changed one always does.
    set(tool_stamp "${directory}/metal-tool.txt")
    set(tool_text "${tool_VERSION}\n${tool_METAL}\n${tool_METALLIB}\n")
    if(EXISTS "${tool_stamp}")
        file(READ "${tool_stamp}" previous)
    else()
        set(previous "")
    endif()
    if(NOT previous STREQUAL tool_text)
        file(WRITE "${tool_stamp}" "${tool_text}")
    endif()

    set(sources "")
    foreach(source IN LISTS arg_SOURCES)
        get_filename_component(source "${source}" ABSOLUTE)
        list(APPEND sources "${source}")
    endforeach()
    list(SORT sources)
    list(REMOVE_DUPLICATES sources)

    set(objects "")
    foreach(source IN LISTS sources)
        get_filename_component(name "${source}" NAME_WE)
        get_filename_component(source_dir "${source}" DIRECTORY)
        set(object "${directory}/air/${name}.air")
        if(object IN_LIST objects)
            message(FATAL_ERROR "world3d_add_metal_library(${target}): two sources compile to ${name}.air")
        endif()
        add_custom_command(OUTPUT "${object}"
            COMMAND "${tool_METAL}" -c -std=metal3.0 -mmacosx-version-min=13.0 -O2 -Werror
                "-ffile-prefix-map=${source_dir}=." "-ffile-prefix-map=${CMAKE_BINARY_DIR}=." -o "${object}" "${source}"
            DEPENDS "${source}" "${tool_stamp}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
            COMMENT "Compiling World3D Metal shader ${name}.metal"
            VERBATIM)
        list(APPEND objects "${object}")
    endforeach()

    set(library "${directory}/${arg_OUTPUT}")
    add_custom_command(OUTPUT "${library}"
        COMMAND "${tool_METALLIB}" -o "${library}" ${objects}
        DEPENDS ${objects} "${tool_stamp}"
        COMMENT "Linking World3D Metal library ${arg_OUTPUT}"
        VERBATIM)

    set(manifest "${directory}/${arg_OUTPUT}.manifest")
    string(REPLACE ";" "|" sources_arg "${sources}")
    string(REPLACE ";" "|" objects_arg "${objects}")
    add_custom_command(OUTPUT "${manifest}"
        COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${manifest}" "-DLIBRARY=${library}" "-DSOURCES=${sources_arg}"
            "-DOBJECTS=${objects_arg}" "-DTOOL=${tool_stamp}" "-DROOT=${CMAKE_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DShaderManifest.cmake"
        DEPENDS "${library}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/World3DShaderManifest.cmake"
        VERBATIM)
    add_custom_target("${target}" ALL DEPENDS "${library}" "${manifest}")
    set_target_properties("${target}" PROPERTIES WORLD3D_METALLIB "${library}" WORLD3D_METALLIB_MANIFEST "${manifest}")
endfunction()
