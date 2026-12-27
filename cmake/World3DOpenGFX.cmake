# W02-024: pinned OpenGFX 8.0 package closure for macOS World3D builds.
# The corresponding human/machine-readable provenance lock is
# tools/world3d/opengfx-8.0.lock.json.

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/World3DExternalInputRoot.cmake")

set(WORLD3D_OPENGFX_VERSION "8.0")
set(WORLD3D_OPENGFX_LICENSE_SPDX "GPL-2.0-only")
set(WORLD3D_OPENGFX_FILES
    "changelog.txt|26753|809876a1746a2802634689efdb1f3a3c39e5497cbd962b1e17a2bb154370fce7"
    "license.txt|18092|8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643"
    "ogfx1_base.grf|2693610|f8201e87c7210493aaf525993013dc94dd4b7a801c4bb27df47544786bf8eaa9"
    "ogfxc_arctic.grf|287331|17cf3be5a9410d6807347a13b5655cf534f3b10f19d1bb7a43080f7c226817ce"
    "ogfxe_extra.grf|988215|6472d934f15210dc4ad03acaad12d1e2717f4f5f836495cdd78bfc45fcbb0adb"
    "ogfxh_tropical.grf|472020|b9aa39877daccd417ee1b248010bc8891648accf1680d1443f58a8589189238c"
    "ogfxi_logos.grf|249673|20644db32d97b2e1d7d7d9b73b0484b904a86f9e91752d9fc5f86bebb7706e5a"
    "ogfxt_toyland.grf|622079|d01320fdcfc94cf4ef637ec72e892314dc5dc682b949e6957c3fb72cb9385986"
    "opengfx.obg|10737|e3ce8169ea9cf0fab624ad8b9b940684f3dfdf189f88bc79bbe62064fd3496d0"
    "readme.txt|15140|c3021f3fb1c9c0f5de501772d5fe099d4c483651f60ab253b2cb291b367de3d2")
set(WORLD3D_STANDARD_BASESET_FILES
    OpenTTD-Mono.ttf OpenTTD-Sans.ttf OpenTTD-Serif.ttf OpenTTD-Small.ttf
    no_music.obm no_sound.obs openttd.32.bmp openttd.grf opntitle.dat
    orig_dos.obg orig_dos.obm orig_dos.obs orig_dos_de.obg orig_extra.grf
    orig_tto.obm orig_win.obg orig_win.obm orig_win.obs)

function(_world3d_opengfx_entry entry out_name out_size out_sha)
    string(REPLACE "|" ";" fields "${entry}")
    list(LENGTH fields field_count)
    if(NOT field_count EQUAL 3)
        message(FATAL_ERROR "World3D OpenGFX lock entry is malformed")
    endif()
    list(GET fields 0 name)
    list(GET fields 1 size)
    list(GET fields 2 sha)
    set(${out_name} "${name}" PARENT_SCOPE)
    set(${out_size} "${size}" PARENT_SCOPE)
    set(${out_sha} "${sha}" PARENT_SCOPE)
endfunction()

function(_world3d_opengfx_verify_identity directory label)
    foreach(entry IN LISTS WORLD3D_OPENGFX_FILES)
        _world3d_opengfx_entry("${entry}" name expected_size expected_sha)
        set(path "${directory}/${name}")
        if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}" OR IS_DIRECTORY "${path}")
            message(FATAL_ERROR "W02 OpenGFX ${label} is missing regular ${name}")
        endif()
        file(SIZE "${path}" actual_size)
        file(SHA256 "${path}" actual_sha)
        if(NOT actual_size EQUAL expected_size OR NOT actual_sha STREQUAL expected_sha)
            message(FATAL_ERROR "W02 OpenGFX ${label} differs from the pinned ${WORLD3D_OPENGFX_VERSION} closure: ${name}")
        endif()
    endforeach()

    file(READ "${directory}/opengfx.obg" metadata)
    foreach(required "name        = OpenGFX" "version     = 9499" "[OpenGFX 8.0]" "[files]" "base = ogfx1_base.grf" "arctic = ogfxc_arctic.grf" "tropical = ogfxh_tropical.grf" "toyland = ogfxt_toyland.grf" "logos = ogfxi_logos.grf" "extra = ogfxe_extra.grf")
        string(FIND "${metadata}" "${required}" position)
        if(position EQUAL -1)
            message(FATAL_ERROR "W02 OpenGFX ${label} metadata is not the pinned OpenGFX 8.0 descriptor")
        endif()
    endforeach()
    file(READ "${directory}/license.txt" license)
    string(FIND "${license}" "GNU GENERAL PUBLIC LICENSE\n                       Version 2" license_position)
    if(license_position EQUAL -1)
        message(FATAL_ERROR "W02 OpenGFX ${label} lacks the pinned GPL-2.0-only provenance text")
    endif()
endfunction()

function(world3d_validate_opengfx_source directory)
    world3d_external_input("${directory}" directory "OpenGFX source")
    if(NOT IS_ABSOLUTE "${directory}" OR NOT IS_DIRECTORY "${directory}" OR IS_SYMLINK "${directory}")
        message(FATAL_ERROR "WITH_WORLD3D_ENGINE requires absolute, non-symlink WORLD3D_OPENGFX_SOURCE_DIR")
    endif()
    # A direct listing is intentional: any nested directory is an extra
    # closure node. Include dot entries explicitly because GLOB's `*` is not
    # a sufficient fail-closed hidden-file check on every supported CMake.
    file(GLOB actual_entries LIST_DIRECTORIES true RELATIVE "${directory}" "${directory}/*" "${directory}/.*")
    list(SORT actual_entries)
    set(expected_entries "")
    foreach(entry IN LISTS WORLD3D_OPENGFX_FILES)
        _world3d_opengfx_entry("${entry}" name ignored_size ignored_sha)
        list(APPEND expected_entries "${name}")
    endforeach()
    list(SORT expected_entries)
    if(NOT actual_entries STREQUAL expected_entries)
        message(FATAL_ERROR "W02 OpenGFX source must contain exactly the pinned 10-file closure (no symlinks, extras, or subdirectories)")
    endif()
    _world3d_opengfx_verify_identity("${directory}" "source")
endfunction()

function(world3d_validate_opengfx_package directory)
    if(NOT IS_DIRECTORY "${directory}" OR IS_SYMLINK "${directory}")
        message(FATAL_ERROR "W02 OpenGFX package has no regular Resources/baseset directory")
    endif()
    file(GLOB package_entries LIST_DIRECTORIES true RELATIVE "${directory}" "${directory}/*" "${directory}/.*")
    list(SORT package_entries)
    set(allowed_entries "${WORLD3D_STANDARD_BASESET_FILES}")
    foreach(entry IN LISTS WORLD3D_OPENGFX_FILES)
        _world3d_opengfx_entry("${entry}" name ignored_size ignored_sha)
        list(APPEND allowed_entries "${name}")
    endforeach()
    list(SORT allowed_entries)
    if(NOT package_entries STREQUAL allowed_entries)
        message(FATAL_ERROR "W02 OpenGFX package must contain exactly the 10-file OpenGFX closure plus the separately allow-listed standard baseset (no hidden, nested, or extra entries)")
    endif()
    foreach(name IN LISTS WORLD3D_STANDARD_BASESET_FILES)
        if(NOT EXISTS "${directory}/${name}" OR IS_SYMLINK "${directory}/${name}" OR IS_DIRECTORY "${directory}/${name}")
            message(FATAL_ERROR "W02 OpenGFX package standard baseset file is not regular: ${name}")
        endif()
    endforeach()
    _world3d_opengfx_verify_identity("${directory}" "package")
endfunction()
