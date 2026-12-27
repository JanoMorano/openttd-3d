# W03-009: write the manifest of one World3D Metal library (cmake -P script).
# Inputs (-D): MANIFEST, LIBRARY, SOURCES and OBJECTS ('|'-separated, sorted),
# TOOL (compiler identity stamp) and ROOT (paths are recorded relative to it).

cmake_minimum_required(VERSION 3.19)

file(READ "${TOOL}" tool)
string(REGEX REPLACE "\n.*" "" tool "${tool}")
string(REPLACE "|" ";" sources "${SOURCES}")
string(REPLACE "|" ";" objects "${OBJECTS}")
list(LENGTH sources count)

set(text "WORLD3D-METAL-LIBRARY 1\ntool ${tool}\ncount ${count}\n")
foreach(source object IN ZIP_LISTS sources objects)
    file(SHA256 "${source}" source_sha)
    file(SHA256 "${object}" object_sha)
    file(RELATIVE_PATH relative "${ROOT}" "${source}")
    get_filename_component(object_name "${object}" NAME)
    string(APPEND text "source ${relative} ${source_sha} air ${object_name} ${object_sha}\n")
endforeach()
file(SHA256 "${LIBRARY}" library_sha)
get_filename_component(library_name "${LIBRARY}" NAME)
string(APPEND text "library ${library_name} ${library_sha}\n")
file(WRITE "${MANIFEST}" "${text}")
