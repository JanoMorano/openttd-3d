# W03-013: compiler-warning policy for the World3D backend boundary.
#
# Project code that touches the backend (renderer adapters, probes) compiles
# with OpenTTD's normal warning set (cmake/CompileFlags.cmake) and treats every
# warning as an error. Third-party headers never reach it as project headers:
# the World3DBackend:: imported targets publish their include directories as
# system includes (-isystem), so their diagnostics are isolated instead of
# suppressed. No blanket suppression (-w, -Wno-*, /w, /wd*, diagnostic pragmas)
# is allowed at the boundary; tools/world3d/verify-w03-013-warning-policy.mjs
# records the third-party warnings that the isolation absorbs.

include_guard(GLOBAL)

# Applies the boundary policy to one project target.
function(world3d_apply_warning_policy target)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "world3d_apply_warning_policy(): ${target} is not a target")
    endif()
    target_compile_options("${target}" PRIVATE
        # OpenTTD's MSVC set (CompileFlags.cmake) plus warnings-as-errors.
        "$<$<CXX_COMPILER_ID:MSVC>:/W3;/w34100;/w34189;/WX>"
        # OpenTTD's GCC/Clang set (CompileFlags.cmake) plus warnings-as-errors.
        "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-W;-Wall;-Wcast-qual;-Wextra;-Wsign-compare;-Wundef;-Wpointer-arith;-Wwrite-strings;-Wredundant-decls;-Wformat-security;-Wformat=2;-Winit-self;-Wnon-virtual-dtor;-Wsuggest-override;-Werror>")
    set_property(TARGET "${target}" PROPERTY WORLD3D_WARNING_POLICY "project-warnings-as-errors")
endfunction()
