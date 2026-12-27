#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include "../../../src/video/cocoa/world3d_ogre_compositor_topology.h"

#include <cstdio>
#include <cstdlib>

namespace {

[[noreturn]] void Fail(const char *message) {
  std::fprintf(stderr, "%s\n", message);
  std::exit(1);
}

Class OgreMetalViewClass() {
  Class result = objc_getClass("OgreMetalView");
  if (result == Nil) {
    result = objc_allocateClassPair([NSView class], "OgreMetalView", 0);
    if (result == Nil) Fail("cannot allocate OgreMetalView test class");
    objc_registerClassPair(result);
  }
  return result;
}

void ObserveViews(NSView *view, NSView *host, uintptr_t host_window,
                  World3DOgreRendererTopology &topology) {
  if ([NSStringFromClass(view.class) isEqualToString:@"OgreMetalView"])
    topology.ObserveRendererChild(
        view.superview == host,
        reinterpret_cast<uintptr_t>(view.window) == host_window);
  for (NSView *child in view.subviews)
    ObserveViews(child, host, host_window, topology);
}

World3DOgreRendererTopology Observe(NSView *host, uintptr_t host_window) {
  World3DOgreRendererTopology topology{};
  for (NSWindow *window in NSApp.windows) {
    topology.ObserveWindow(reinterpret_cast<uintptr_t>(window) == host_window);
    if (window.contentView != nil)
      ObserveViews(window.contentView, host, host_window, topology);
  }
  if (host != nil) {
    NSWindow *window = host.window;
    topology.ObserveHost(
        window != nil && reinterpret_cast<uintptr_t>(window) == host_window,
        static_cast<uint32_t>(host.subviews.count));
  }
  return topology;
}

NSWindow *NewWindow() {
  return [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 32, 32)
                                      styleMask:NSWindowStyleMaskBorderless
                                        backing:NSBackingStoreBuffered
                                          defer:NO];
}

struct Windows {
  NSWindow *host_window = NewWindow();
  NSWindow *other_window = NewWindow();
  NSView *host = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 32, 32)];

  Windows() { host_window.contentView = host; }
  ~Windows() {
    [other_window close];
    [host_window close];
  }
};

NSView *NewOgreMetalView() {
  return [[OgreMetalViewClass() alloc] initWithFrame:NSMakeRect(0, 0, 8, 8)];
}

void Require(uint32_t expected_children, uint32_t expected_windows,
             const World3DOgreRendererTopology &topology, const char *name) {
  if (topology.renderer_children != expected_children ||
      topology.NativeWindowCount() != expected_windows)
    Fail(name);
}

} // namespace

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    {
      Windows windows;
      NSView *renderer = NewOgreMetalView();
      [windows.host addSubview:renderer];
      Require(1, 1, Observe(windows.host,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "unrelated second window rejected direct renderer child");
      [renderer removeFromSuperview];
    }
    {
      Windows windows;
      NSView *renderer = NewOgreMetalView();
      NSView *extra = NewOgreMetalView();
      [windows.host addSubview:renderer];
      [windows.other_window.contentView addSubview:extra];
      Require(2, 0, Observe(windows.host,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "extra renderer view was accepted");
    }
    {
      Windows windows;
      NSView *container = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 8, 8)];
      NSView *renderer = NewOgreMetalView();
      [container addSubview:renderer];
      [windows.host addSubview:container];
      Require(1, 0, Observe(windows.host,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "nested renderer view was accepted");
    }
    {
      Windows windows;
      NSView *renderer = NewOgreMetalView();
      [windows.other_window.contentView addSubview:renderer];
      Require(1, 0, Observe(windows.host,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "wrong-window renderer view was accepted");
    }
    {
      Windows windows;
      NSView *detached = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 8, 8)];
      Require(0, 0, Observe(detached,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "detached host was accepted");
    }
    {
      Windows windows;
      NSView *renderer = NewOgreMetalView();
      NSView *extra = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 8, 8)];
      [windows.host addSubview:renderer];
      [windows.host addSubview:extra];
      Require(1, 0, Observe(windows.host,
                            reinterpret_cast<uintptr_t>(windows.host_window)),
              "extra non-renderer host child was accepted");
    }
    {
      Windows windows;
      const uintptr_t host_window =
          reinterpret_cast<uintptr_t>(windows.host_window);
      Require(0, 1, Observe(nil, host_window),
              "post-cleanup live host window was rejected");
      [windows.host_window close];
      Require(0, 0, Observe(nil, host_window),
              "post-cleanup missing host window was accepted");
    }
  }
  std::puts("runtime-counts-topology-selftest=pass");
  return 0;
}
