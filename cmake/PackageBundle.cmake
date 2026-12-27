string(TIMESTAMP CURRENT_YEAR "%Y")

set(CPACK_BUNDLE_NAME "OpenTTD")
set(CPACK_BUNDLE_ICON "${CMAKE_SOURCE_DIR}/os/macosx/openttd.icns")
set(CPACK_BUNDLE_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
set(CPACK_DMG_BACKGROUND_IMAGE "${CMAKE_SOURCE_DIR}/os/macosx/splash.png")
set(CPACK_BUNDLE_APPLE_ENTITLEMENTS "${CMAKE_SOURCE_DIR}/os/macosx/openttd.entitlements")
set(CPACK_DMG_FORMAT "UDBZ")

# Create a temporary Info.plist.in, where we will fill in the version via
# CPackProperties.cmake.in. This because at this point in time the version
# is not yet known.
configure_file("${CMAKE_SOURCE_DIR}/os/macosx/Info.plist.in" "${CMAKE_CURRENT_BINARY_DIR}/Info.plist.in")
set(CPACK_BUNDLE_PLIST_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/Info.plist.in")
configure_file("${CPACK_BUNDLE_PLIST_SOURCE}" "${CPACK_BUNDLE_PLIST}" COPYONLY)

# Delay fixup_bundle() till the install step; this makes sure all executables
# exists and it can do its job.
install(
    CODE
    "
        include(BundleUtilities)
        set(BU_CHMOD_BUNDLE_ITEMS TRUE)
        fixup_bundle(\"\${CMAKE_INSTALL_PREFIX}/../MacOS/openttd\"  \"\" \"\${CMAKE_INSTALL_PREFIX}/../Frameworks\")
    "
    COMPONENT Runtime)

# BundleUtilities rewrites libpng's LC_ID_DYLIB, which invalidates the
# non-linker ad-hoc signature shipped by Homebrew on Apple Silicon. The main
# executable already has its LC_LOAD_DYLIB fixed up, so restore the pristine
# embedded library without changing the executable's portable load path.
if(PNG_FOUND)
    get_filename_component(bundle_png_library "${PNG_LIBRARY}" REALPATH)
    install(
        CODE "file(COPY_FILE \"${bundle_png_library}\" \"\${CMAKE_INSTALL_PREFIX}/../Frameworks/libpng16.16.dylib\" ONLY_IF_DIFFERENT)"
        DESTINATION .
        COMPONENT Runtime)
endif()
