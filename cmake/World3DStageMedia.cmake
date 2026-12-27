# W03-007: stage the mandatory backend shader/HLMS media (cmake -P script).
#
# Inputs (-D): PROFILE (locked build profile JSON with runtime_media),
# SOURCE (extracted, patched backend source root), DESTINATION (derived media
# directory, recreated from scratch), LOCK (repository dependency lock),
# VERSION and REVISION (locked backend identity).
#
# Every listed file is copied below DESTINATION with the directory structure it
# has below Samples/Media, verified against its locked SHA-256 and made
# read-only. A manifest binds the tree to the lock, the profile and the backend
# revision; entries are sorted so the manifest is byte-stable.

cmake_minimum_required(VERSION 3.19)

foreach(input PROFILE SOURCE DESTINATION LOCK VERSION REVISION)
    if(NOT DEFINED ${input} OR "${${input}}" STREQUAL "")
        message(FATAL_ERROR "World3DStageMedia.cmake requires -D${input}")
    endif()
endforeach()

file(READ "${PROFILE}" profile_text)
string(JSON count LENGTH "${profile_text}" runtime_media)
if(count EQUAL 0)
    message(FATAL_ERROR "Build profile ${PROFILE} lists no runtime media")
endif()

file(REMOVE_RECURSE "${DESTINATION}")
file(MAKE_DIRECTORY "${DESTINATION}")

set(prefix "Samples/Media/")
string(LENGTH "${prefix}" prefix_length)
set(entries "")
math(EXPR last "${count} - 1")
foreach(index RANGE ${last})
    string(JSON path GET "${profile_text}" runtime_media ${index} path)
    string(JSON expected GET "${profile_text}" runtime_media ${index} sha256)
    string(SUBSTRING "${path}" 0 ${prefix_length} head)
    if(NOT head STREQUAL prefix OR path MATCHES "\\.\\.")
        message(FATAL_ERROR "Runtime media path ${path} is outside ${prefix}")
    endif()
    string(SUBSTRING "${path}" ${prefix_length} -1 relative)
    set(input "${SOURCE}/${path}")
    if(NOT EXISTS "${input}" OR IS_DIRECTORY "${input}" OR IS_SYMLINK "${input}")
        message(FATAL_ERROR "Runtime media ${path} is missing from ${SOURCE}")
    endif()
    file(SHA256 "${input}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "Runtime media ${path} SHA-256 mismatch: expected ${expected}, found ${actual}")
    endif()
    get_filename_component(directory "${DESTINATION}/${relative}" DIRECTORY)
    file(COPY "${input}" DESTINATION "${directory}"
        FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
        DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    list(APPEND entries "${relative} ${expected}")
endforeach()
list(SORT entries)

file(SHA256 "${LOCK}" lock_sha256)
file(SHA256 "${PROFILE}" profile_sha256)
list(LENGTH entries entry_count)
string(REPLACE ";" "\n" body "${entries}")
file(WRITE "${DESTINATION}/World3DMedia.manifest"
    "WORLD3D-BACKEND-MEDIA 1\nbackend ogre-next ${VERSION} ${REVISION}\nlock ${lock_sha256}\nprofile ${profile_sha256}\ncount ${entry_count}\n${body}\n")
file(CHMOD "${DESTINATION}/World3DMedia.manifest" PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
message(STATUS "World3D media: ${entry_count} files staged in ${DESTINATION}")
