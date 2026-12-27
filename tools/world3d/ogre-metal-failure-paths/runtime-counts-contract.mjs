import fs from "node:fs";
import path from "node:path";
import { spawnSync } from "node:child_process";

const root = path.resolve(import.meta.dirname, "../../..");
const read = file => fs.readFileSync(path.join(root, file), "utf8");
const fail = message => { throw new Error(message); };
const compositor = read("src/video/cocoa/world3d_ogre_compositor.mm");
const owner = read("src/video/cocoa/world3d_runtime_owner.mm");
const selftest = read("tools/world3d/ogre-metal-failure-paths/runtime-owner-selftest.mm");
const topologySelftestSource = "tools/world3d/ogre-metal-failure-paths/runtime-counts-topology-selftest.mm";
const topologySelftest = read(topologySelftestSource);
const begin = compositor.indexOf("World3DOgreCompositorCounts World3DOgreCompositor::GetCounts() const");
const end = compositor.indexOf("World3DOgreCompositorFrameWitness", begin);
if (begin < 0 || end < 0) fail("GetCounts boundary missing");
const getCounts = compositor.slice(begin, end);

for (const token of [
  "counts.workspaces = (this->impl->workspace != nullptr) +",
  "(this->impl->readback_workspace != nullptr);",
  "[NSThread isMainThread]",
  "CountOgreMetalViews",
  "World3DOgreRendererTopology",
  "NSApp.windows",
  "topology.NativeWindowCount()",
  "reinterpret_cast<uintptr_t>(window) ==",
  "if (this->impl->host != nil)",
  "this->impl->borrowed_host_window",
]) if (!getCounts.includes(token)) fail(`GetCounts missing ${token}`);
if (getCounts.includes("getNumWorkspaces") || getCounts.includes("[NSApp windows].count") || getCounts.includes("reinterpret_cast<NSWindow *>")) fail("GetCounts depends on lazy, global, or raw-pointer window counts");
for (const token of ["view.superview == host", "reinterpret_cast<uintptr_t>(view.window) == host_window_identity"]) if (!compositor.includes(token)) fail(`renderer-host topology helper missing ${token}`);
const topologyHeader = read("src/video/cocoa/world3d_ogre_compositor_topology.h");
for (const token of ["host_observed", "if (!host_observed) return 1;", "if (!host_is_attached) return 0;", "host_subviews == 1"]) if (!topologyHeader.includes(token)) fail(`renderer-host topology missing ${token}`);
for (const token of [
  "uintptr_t borrowed_host_window = 0;",
  "reinterpret_cast<uintptr_t>(this->impl->host.window)",
  "this->readback_workspace = nullptr;",
  "this->workspace = nullptr;",
]) if (!compositor.includes(token)) fail(`cleanup ownership witness missing ${token}`);
if ((owner.match(/witness\.workspace == 2/g) ?? []).length !== 2) fail("owner does not require exactly two workspaces for active and inactive witnesses");
for (const token of ["stable native windows two", "stable workspace one", "stable workspace three", "cleanup.native_windows != 1"]) if (!selftest.includes(token)) fail(`owner selftest missing ${token}`);
for (const token of ["unrelated second window", "extra renderer view", "nested renderer view", "wrong-window renderer view", "detached host", "extra non-renderer host child", "post-cleanup live host window", "post-cleanup missing host window"]) if (!topologySelftest.includes(token)) fail(`topology selftest missing ${token}`);
const topologyBinary = process.argv[2];
if (topologyBinary == null) fail("topology selftest binary is required");
const result = spawnSync(topologyBinary, [], { encoding: "utf8" });
if (result.status !== 0 || !result.stdout.includes("runtime-counts-topology-selftest=pass")) fail(`topology selftest failed: ${result.stderr}`);
console.log(JSON.stringify({result: "pass", workspace_count: "owned-main-plus-readback", renderer_child_count: "global-OgreMetalView", host_window: "borrowed-and-verified", topology_selftest: "pass"}));
