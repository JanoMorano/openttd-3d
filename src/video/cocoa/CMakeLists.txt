add_files(
    cocoa_keys.h
    cocoa_v.h
    cocoa_v.mm
    cocoa_wnd.h
    cocoa_wnd.mm
    CONDITION APPLE
)

add_files(
    world3d_cocoa_surface.h
    world3d_cocoa_surface.mm
    world3d_surface_adapter_probe.h
    world3d_surface_adapter_probe.mm
    world3d_cocoa_view_adapter.h
    world3d_cocoa_view_adapter.mm
    world3d_gui_frame_capture.h
    world3d_gui_frame_capture.cpp
    world3d_gui_live_fixture.h
    world3d_gui_live_fixture.cpp
    world3d_gui_cursor_probe.h
    world3d_gui_cursor_probe.cpp
    world3d_gui_alpha_overlay.h
    world3d_gui_alpha_overlay.cpp
    world3d_gui_parallel_rows.h
    world3d_gui_matte_observer.h
    world3d_gui_matte_observer.cpp
    world3d_gui_matte_fixture.h
    world3d_gui_matte_fixture.cpp
    world3d_gui_runtime_overlay.h
    world3d_gui_runtime_overlay.cpp
    world3d_candidate_package.h
    world3d_candidate_package.mm
    world3d_opengfx_atlas.h
    world3d_opengfx_atlas.mm
    world3d_runtime_owner.h
    world3d_resource_counts.h
    world3d_runtime_owner.mm
    world3d_frontend.h
    world3d_frontend.mm
    world3d_frontend_probe.h
    world3d_frontend_probe.mm
    world3d_menu.h
    world3d_menu.mm
    world3d_landscape_runtime.h
    world3d_landscape_runtime.mm
    world3d_landscape_journey_probe.h
    world3d_landscape_journey_probe.mm
    world3d_production_cycle_probe.h
    world3d_production_cycle_probe.mm
    world3d_production_cycle_validation.h
    world3d_lifecycle_focus_probe.h
    world3d_lifecycle_focus_probe.mm
    world3d_lifecycle_focus_probe_validation.h
    world3d_desktop_interaction_probe.h
    world3d_desktop_interaction_probe.cpp
    world3d_inspection_smoke.h
    world3d_inspection_smoke.mm
    CONDITION APPLE AND WITH_WORLD3D_ENGINE
)

# The parts of the renderer that Windows shares; the Objective-C++ suffix is
# only their history, no Objective-C is left in them outside __APPLE__.
if(WIN32 AND WITH_WORLD3D_ENGINE)
    set(world3d_windows_sources
        world3d_cocoa_view_adapter.mm
        world3d_gui_frame_capture.cpp
        world3d_gui_alpha_overlay.cpp
        world3d_gui_matte_observer.cpp
        world3d_gui_runtime_overlay.cpp
        world3d_opengfx_atlas.mm
        world3d_runtime_owner.mm
        world3d_landscape_runtime.mm
    )
    add_files(${world3d_windows_sources} CONDITION WIN32)
    list(FILTER world3d_windows_sources INCLUDE REGEX "[.]mm$")
    set_source_files_properties(${world3d_windows_sources} TARGET_DIRECTORY openttd_lib PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xc++")
    target_compile_definitions(openttd_lib PRIVATE WITH_WORLD3D_ENGINE=1)
endif()

if(APPLE AND WITH_WORLD3D_ENGINE)
    target_compile_definitions(openttd_lib PRIVATE WITH_WORLD3D_ENGINE=1)
    target_link_libraries(openttd_lib "-framework AVFoundation" "-framework CoreVideo" "-framework CoreMedia")
endif()

add_files(
    cocoa_ogl.h
    cocoa_ogl.mm
    CONDITION APPLE AND OPENGL_FOUND
)
