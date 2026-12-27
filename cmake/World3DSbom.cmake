# W03-011: write an SPDX 2.3 JSON SBOM for an installed World3D backend package
# (cmake -P script, run by world3d_install_backend() at install time so every
# checksum is taken from the bytes actually installed).
#
# Inputs (-D): PREFIX (install root, including DESTDIR), EXECUTABLE,
# LIBRARY_DIR, MEDIA_DIR, NOTICES and OUTPUT (all relative to PREFIX),
# LOCK (dependency lock), SPEC (third-party notices specification) and NAME
# (product name for the document).
#
# Described: the executable (GPL-2.0-only); every library in LIBRARY_DIR it
# dynamically links, with the licence conjunction of the components compiled
# into it; the locked source archives and the sub-components they contain; and
# every packaged data file. Output is ordered and, given SOURCE_DATE_EPOCH,
# byte-reproducible.

cmake_minimum_required(VERSION 3.19)

foreach(input PREFIX EXECUTABLE LIBRARY_DIR MEDIA_DIR NOTICES OUTPUT LOCK SPEC NAME)
    if(NOT DEFINED ${input} OR "${${input}}" STREQUAL "")
        message(FATAL_ERROR "World3DSbom.cmake requires -D${input}")
    endif()
endforeach()

# A relative install prefix (cmake --install --prefix <relative>) is relative
# to the working directory of the install, which this script inherits.
get_filename_component(PREFIX "${PREFIX}" ABSOLUTE)
if(NOT IS_DIRECTORY "${PREFIX}")
    message(FATAL_ERROR "SBOM install prefix is not a directory: ${PREFIX}")
endif()

function(_sbom_quote out value)
    string(REPLACE "\\" "\\\\" value "${value}")
    string(REPLACE "\"" "\\\"" value "${value}")
    string(REPLACE "\n" "\\n" value "${value}")
    string(REPLACE "\t" "\\t" value "${value}")
    string(REPLACE "\r" "\\r" value "${value}")
    set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

# SPDX identifiers allow letters, digits, '.' and '-'.
function(_sbom_id out prefix value)
    string(REGEX REPLACE "[^A-Za-z0-9.-]" "-" value "${value}")
    set(${out} "SPDXRef-${prefix}-${value}" PARENT_SCOPE)
endfunction()

function(_sbom_sha out path)
    if(NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
        message(FATAL_ERROR "SBOM input is missing: ${path}")
    endif()
    file(SHA256 "${path}" digest)
    set(${out} "${digest}" PARENT_SCOPE)
endfunction()

file(READ "${LOCK}" lock_text)
file(READ "${SPEC}" spec_text)
file(READ "${PREFIX}/${NOTICES}" notices_text)

set(packages "")
set(files "")
set(relationships "")
set(extracted "")
set(licence_refs "")
set(inventory "")
set(framework_resources "")

# JSON items are accumulated as text, not CMake lists: licence texts may
# contain ';', the CMake list separator. Functions, not macros, so escaped
# quotes inside an item are never re-parsed.
function(_sbom_item variable item)
    if("${${variable}}" STREQUAL "")
        set(${variable} "${item}" PARENT_SCOPE)
    else()
        set(${variable} "${${variable}},\n${item}" PARENT_SCOPE)
    endif()
endfunction()

function(_sbom_relation from type to)
    set(item "    {\"spdxElementId\": \"${from}\", \"relationshipType\": \"${type}\", \"relatedSpdxElement\": \"${to}\"}")
    if("${relationships}" STREQUAL "")
        set(relationships "${item}" PARENT_SCOPE)
    else()
        set(relationships "${relationships},\n${item}" PARENT_SCOPE)
    endif()
endfunction()

# Executable.
_sbom_sha(executable_sha "${PREFIX}/${EXECUTABLE}")
get_filename_component(executable_name "${EXECUTABLE}" NAME)
_sbom_quote(q_name "${executable_name}")
_sbom_quote(q_file "./${EXECUTABLE}")
set(executable_id "SPDXRef-Executable")
_sbom_item(packages "    {\"SPDXID\": \"${executable_id}\", \"name\": ${q_name}, \"packageFileName\": ${q_file}, \"downloadLocation\": \"NOASSERTION\", \"filesAnalyzed\": false, \"primaryPackagePurpose\": \"APPLICATION\", \"checksums\": [{\"algorithm\": \"SHA256\", \"checksumValue\": \"${executable_sha}\"}], \"licenseConcluded\": \"GPL-2.0-only\", \"licenseDeclared\": \"GPL-2.0-only\", \"copyrightText\": \"NOASSERTION\"}")
_sbom_relation("SPDXRef-DOCUMENT" "DESCRIBES" "${executable_id}")
list(APPEND inventory "${EXECUTABLE} ${executable_sha}")

# Locked source archives.
string(JSON dependency_count LENGTH "${lock_text}" dependencies)
math(EXPR last "${dependency_count} - 1")
foreach(index RANGE ${last})
    foreach(member name project version revision url sha256 tag repository)
        string(JSON dep_${member} GET "${lock_text}" dependencies ${index} ${member})
    endforeach()
    _sbom_id(source_id "Source" "${dep_name}")
    set(source_id_${dep_name} "${source_id}")
    # Declared licence of the project itself: the notices component whose
    # dependency is this archive and whose name is the project.
    set(declared "NOASSERTION")
    string(JSON component_count LENGTH "${spec_text}" components)
    math(EXPR component_last "${component_count} - 1")
    foreach(component_index RANGE ${component_last})
        string(JSON component_name GET "${spec_text}" components ${component_index} name)
        string(JSON component_dependency GET "${spec_text}" components ${component_index} dependency)
        if(component_dependency STREQUAL dep_name AND component_name STREQUAL dep_project)
            string(JSON declared GET "${spec_text}" components ${component_index} spdx)
        endif()
    endforeach()
    string(REGEX REPLACE "^https://github.com/([^/]+)/([^/.]+)(\\.git)?$" "pkg:github/\\1/\\2@${dep_tag}" purl "${dep_repository}")
    _sbom_quote(q_project "${dep_project}")
    _sbom_quote(q_url "${dep_url}")
    _sbom_quote(q_info "Upstream ${dep_repository} tag ${dep_tag} commit ${dep_revision}")
    _sbom_item(packages "    {\"SPDXID\": \"${source_id}\", \"name\": ${q_project}, \"versionInfo\": \"${dep_version}\", \"downloadLocation\": ${q_url}, \"filesAnalyzed\": false, \"primaryPackagePurpose\": \"SOURCE\", \"sourceInfo\": ${q_info}, \"checksums\": [{\"algorithm\": \"SHA256\", \"checksumValue\": \"${dep_sha256}\"}], \"externalRefs\": [{\"referenceCategory\": \"PACKAGE-MANAGER\", \"referenceType\": \"purl\", \"referenceLocator\": \"${purl}\"}], \"licenseConcluded\": \"${declared}\", \"licenseDeclared\": \"${declared}\", \"copyrightText\": \"NOASSERTION\"}")
endforeach()

# Sub-components embedded in a locked archive, and the licence texts of
# LicenseRef identifiers taken from the installed notices.
string(JSON component_count LENGTH "${spec_text}" components)
math(EXPR component_last "${component_count} - 1")
foreach(component_index RANGE ${component_last})
    string(JSON component_name GET "${spec_text}" components ${component_index} name)
    string(JSON component_spdx GET "${spec_text}" components ${component_index} spdx)
    string(JSON component_dependency GET "${spec_text}" components ${component_index} dependency)
    string(JSON component_file GET "${spec_text}" components ${component_index} file)
    _sbom_id(component_id "Component" "${component_name}")
    set(component_id_${component_index} "${component_id}")
    set(is_project FALSE)
    foreach(index RANGE ${last})
        string(JSON dep_name GET "${lock_text}" dependencies ${index} name)
        string(JSON dep_project GET "${lock_text}" dependencies ${index} project)
        if(dep_name STREQUAL component_dependency AND dep_project STREQUAL component_name)
            set(is_project TRUE)
            set(component_id_${component_index} "${source_id_${dep_name}}")
        endif()
    endforeach()
    if(NOT is_project)
        _sbom_quote(q_component "${component_name}")
        _sbom_quote(q_info "Embedded in the ${component_dependency} source archive; licence text in ${component_file}")
        _sbom_item(packages "    {\"SPDXID\": \"${component_id}\", \"name\": ${q_component}, \"downloadLocation\": \"NOASSERTION\", \"filesAnalyzed\": false, \"sourceInfo\": ${q_info}, \"licenseConcluded\": \"${component_spdx}\", \"licenseDeclared\": \"${component_spdx}\", \"copyrightText\": \"NOASSERTION\"}")
        _sbom_relation("${source_id_${component_dependency}}" "CONTAINS" "${component_id}")
    endif()
    if(component_spdx MATCHES "^LicenseRef-" AND NOT component_spdx IN_LIST licence_refs)
        list(APPEND licence_refs "${component_spdx}")
        string(FIND "${notices_text}" "\n## ${component_name}\n" heading)
        if(heading EQUAL -1)
            message(FATAL_ERROR "SBOM: ${NOTICES} has no section for ${component_name}")
        endif()
        string(SUBSTRING "${notices_text}" ${heading} -1 section)
        string(FIND "${section}" "```text\n" open)
        math(EXPR open "${open} + 8")
        string(SUBSTRING "${section}" ${open} -1 section)
        string(FIND "${section}" "\n```" close)
        string(SUBSTRING "${section}" 0 ${close} licence_text)
        _sbom_quote(q_text "${licence_text}")
        _sbom_quote(q_licence_name "${component_name} licence")
        _sbom_item(extracted "    {\"licenseId\": \"${component_spdx}\", \"name\": ${q_licence_name}, \"extractedText\": ${q_text}}")
    endif()
endforeach()

# Libraries: one package per installed framework or dylib, with the licence
# conjunction of the components the notices specification places in it.
file(GLOB library_entries RELATIVE "${PREFIX}/${LIBRARY_DIR}" "${PREFIX}/${LIBRARY_DIR}/*")
list(SORT library_entries)
set(library_count 0)
foreach(entry IN LISTS library_entries)
    if(entry MATCHES "^(.+)\\.framework$")
        set(library "${CMAKE_MATCH_1}")
        file(REAL_PATH "${PREFIX}/${LIBRARY_DIR}/${entry}/${library}" binary)
    elseif(entry MATCHES "^(.+)\\.dylib$")
        set(library "${CMAKE_MATCH_1}")
        set(binary "${PREFIX}/${LIBRARY_DIR}/${entry}")
    else()
        continue()
    endif()
    file(RELATIVE_PATH binary_relative "${PREFIX}" "${binary}")
    _sbom_sha(library_sha "${binary}")
    _sbom_id(library_id "Library" "${library}")
    set(licences "")
    set(sources "")
    foreach(component_index RANGE ${component_last})
        string(JSON frameworks_count LENGTH "${spec_text}" components ${component_index} frameworks)
        math(EXPR frameworks_last "${frameworks_count} - 1")
        foreach(framework_index RANGE ${frameworks_last})
            string(JSON framework GET "${spec_text}" components ${component_index} frameworks ${framework_index})
            if(framework STREQUAL library)
                string(JSON component_spdx GET "${spec_text}" components ${component_index} spdx)
                if(NOT component_spdx IN_LIST licences)
                    list(APPEND licences "${component_spdx}")
                endif()
                list(APPEND sources "${component_id_${component_index}}")
            endif()
        endforeach()
    endforeach()
    if(licences STREQUAL "")
        message(FATAL_ERROR "SBOM: no notices component names library ${library}; update the notices specification")
    endif()
    list(SORT licences)
    list(LENGTH licences licence_count)
    string(REPLACE ";" " AND " concluded "${licences}")
    if(licence_count GREATER 1)
        set(concluded "(${concluded})")
    endif()
    _sbom_quote(q_library "${library}")
    _sbom_quote(q_file "./${binary_relative}")
    _sbom_item(packages "    {\"SPDXID\": \"${library_id}\", \"name\": ${q_library}, \"packageFileName\": ${q_file}, \"downloadLocation\": \"NOASSERTION\", \"filesAnalyzed\": false, \"primaryPackagePurpose\": \"LIBRARY\", \"checksums\": [{\"algorithm\": \"SHA256\", \"checksumValue\": \"${library_sha}\"}], \"licenseConcluded\": \"${concluded}\", \"licenseDeclared\": \"NOASSERTION\", \"copyrightText\": \"NOASSERTION\"}")
    _sbom_relation("${executable_id}" "DYNAMIC_LINK" "${library_id}")
    list(REMOVE_DUPLICATES sources)
    foreach(source IN LISTS sources)
        _sbom_relation("${library_id}" "GENERATED_FROM" "${source}")
    endforeach()
    list(APPEND inventory "${binary_relative} ${library_sha}")
    math(EXPR library_count "${library_count} + 1")
    # Every other regular file inside a framework bundle (Info.plist, bundled
    # resources); symlinked aliases such as Versions/Current are not followed.
    if(entry MATCHES "\\.framework$")
        file(GLOB_RECURSE bundle_files LIST_DIRECTORIES false "${PREFIX}/${LIBRARY_DIR}/${entry}/*")
        list(SORT bundle_files)
        foreach(bundle_file IN LISTS bundle_files)
            if(IS_SYMLINK "${bundle_file}")
                continue()
            endif()
            file(REAL_PATH "${bundle_file}" real_file)
            if(real_file STREQUAL binary OR NOT real_file STREQUAL bundle_file)
                continue()
            endif()
            file(RELATIVE_PATH resource_relative "${PREFIX}" "${bundle_file}")
            list(APPEND framework_resources "${resource_relative}|${library_id}")
        endforeach()
    endif()
endforeach()
if(library_count EQUAL 0)
    message(FATAL_ERROR "SBOM: no library found in ${LIBRARY_DIR}")
endif()

# Framework resource files, contained by their library package.
set(file_index 0)
foreach(resource IN LISTS framework_resources)
    string(REPLACE "|" ";" parts "${resource}")
    list(GET parts 0 relative)
    list(GET parts 1 owner)
    _sbom_sha(file_sha "${PREFIX}/${relative}")
    math(EXPR file_index "${file_index} + 1")
    set(file_id "SPDXRef-File-${file_index}")
    _sbom_quote(q_file "./${relative}")
    _sbom_item(files "    {\"SPDXID\": \"${file_id}\", \"fileName\": ${q_file}, \"checksums\": [{\"algorithm\": \"SHA256\", \"checksumValue\": \"${file_sha}\"}], \"licenseConcluded\": \"NOASSERTION\", \"copyrightText\": \"NOASSERTION\"}")
    _sbom_relation("${owner}" "CONTAINS" "${file_id}")
    list(APPEND inventory "${relative} ${file_sha}")
endforeach()

# Data files: media (from the backend archive, same licence as it) and the
# notices document.
file(GLOB_RECURSE media_files RELATIVE "${PREFIX}" "${PREFIX}/${MEDIA_DIR}/*")
list(SORT media_files)
string(JSON ogre_name GET "${lock_text}" dependencies 0 name)
foreach(relative IN LISTS media_files ITEMS "${NOTICES}")
    _sbom_sha(file_sha "${PREFIX}/${relative}")
    math(EXPR file_index "${file_index} + 1")
    set(file_id "SPDXRef-File-${file_index}")
    _sbom_quote(q_file "./${relative}")
    if(relative STREQUAL NOTICES)
        set(licence "NOASSERTION")
        _sbom_relation("${file_id}" "DOCUMENTATION_OF" "${executable_id}")
    elseif(relative MATCHES "/World3DMedia\\.manifest$")
        set(licence "NOASSERTION")
        _sbom_relation("${file_id}" "DATA_FILE_OF" "${executable_id}")
    else()
        string(JSON licence GET "${spec_text}" components 0 spdx)
        _sbom_relation("${file_id}" "DATA_FILE_OF" "${executable_id}")
        _sbom_relation("${file_id}" "GENERATED_FROM" "${source_id_${ogre_name}}")
    endif()
    _sbom_item(files "    {\"SPDXID\": \"${file_id}\", \"fileName\": ${q_file}, \"checksums\": [{\"algorithm\": \"SHA256\", \"checksumValue\": \"${file_sha}\"}], \"licenseConcluded\": \"${licence}\", \"copyrightText\": \"NOASSERTION\"}")
    list(APPEND inventory "${relative} ${file_sha}")
endforeach()

# Deterministic namespace and, with SOURCE_DATE_EPOCH, timestamp.
string(REPLACE ";" "\n" inventory_text "${inventory}")
file(SHA256 "${LOCK}" lock_sha)
string(SHA256 namespace_hash "${NAME}\n${lock_sha}\n${inventory_text}")
# string(TIMESTAMP) honours SOURCE_DATE_EPOCH when it is set.
string(TIMESTAMP created "%Y-%m-%dT%H:%M:%SZ" UTC)
_sbom_quote(q_document "${NAME} World3D backend package")
set(document "{
  \"spdxVersion\": \"SPDX-2.3\",
  \"dataLicense\": \"CC0-1.0\",
  \"SPDXID\": \"SPDXRef-DOCUMENT\",
  \"name\": ${q_document},
  \"documentNamespace\": \"https://openttd-3d.invalid/spdx/world3d-backend/${namespace_hash}\",
  \"creationInfo\": {\"created\": \"${created}\", \"creators\": [\"Tool: OpenTTD-3D cmake/World3DSbom.cmake\"]},
  \"packages\": [
${packages}
  ],
  \"files\": [
${files}
  ],
  \"hasExtractedLicensingInfos\": [
${extracted}
  ],
  \"relationships\": [
${relationships}
  ]
}
")
get_filename_component(output_dir "${PREFIX}/${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${output_dir}")
file(WRITE "${PREFIX}/${OUTPUT}" "${document}")
file(CHMOD "${PREFIX}/${OUTPUT}" PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
message(STATUS "World3D SBOM: ${OUTPUT} (${library_count} libraries, ${file_index} files)")
