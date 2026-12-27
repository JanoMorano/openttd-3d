/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */

/** @file world3d_platform.h The few host questions the renderer asks, answered for macOS and Windows. */

#ifndef WORLD3D_PLATFORM_H
#define WORLD3D_PLATFORM_H

#include <string>

#if defined(__APPLE__)
#include <pthread.h>

inline bool World3DIsMainThread() { return pthread_main_np() != 0; }
#else
#include <thread>

/** Recorded while statics are initialised, which always happens on the main thread. */
inline const std::thread::id _world3d_main_thread = std::this_thread::get_id();
inline bool World3DIsMainThread() { return std::this_thread::get_id() == _world3d_main_thread; }

/* Implemented in win32_world3d.cpp, so that windows.h stays out of renderer code. */
std::string World3DExecutablePath(); ///< Absolute UTF-8 path of the running program.
void OpenWorld3DLog(); ///< Sends diagnostics to a file next to the program.
bool World3DAltPressed(); ///< Alt plays the role of the Option key.
void World3DHostExtent(void *host, unsigned &width, unsigned &height); ///< Client size in pixels, zero without a live window.
#endif

#endif /* WORLD3D_PLATFORM_H */
