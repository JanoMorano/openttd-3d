/* Renderer-host topology proof shared by the Cocoa compositor and its test. */
#ifndef WORLD3D_OGRE_COMPOSITOR_TOPOLOGY_H
#define WORLD3D_OGRE_COMPOSITOR_TOPOLOGY_H

#include <cstdint>

struct World3DOgreRendererTopology {
  uint32_t renderer_children = 0;
  uint32_t host_subviews = 0;
  bool host_window_is_live = false;
  bool host_observed = false;
  bool host_is_attached = false;
  bool has_borrowed_host_child = false;

  void ObserveWindow(bool is_borrowed_host_window) {
    host_window_is_live |= is_borrowed_host_window;
  }

  void ObserveHost(bool attached, uint32_t subview_count) {
    host_observed = true;
    host_is_attached = attached;
    host_subviews = subview_count;
  }

  void ObserveRendererChild(bool direct_host_child,
                            bool belongs_to_host_window) {
    ++renderer_children;
    has_borrowed_host_child |= direct_host_child && belongs_to_host_window;
  }

  uint32_t NativeWindowCount() const {
    if (!host_window_is_live) return 0;
    if (!host_observed) return 1;
    if (!host_is_attached) return 0;
    return host_subviews == 1 && renderer_children == 1 &&
                   has_borrowed_host_child
               ? 1
               : 0;
  }
};

#endif /* WORLD3D_OGRE_COMPOSITOR_TOPOLOGY_H */
