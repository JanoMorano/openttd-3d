#!/usr/bin/env node

/* W03-013 acceptance: a warning in project adapter code fails the build, while
 * the equivalent warnings inside third-party backend headers are isolated
 * (system includes) and recorded.
 *
 * A probe project in build/w03-013-warnings builds the Release backend and
 * three targets under world3d_apply_warning_policy():
 *   adapter_clean          includes a broad set of OGRE headers through
 *                          World3DBackend::Renderer (system includes);
 *   adapter_warning        the same plus one unused variable in project code;
 *   headers_as_project     adapter_clean's source with the OGRE directories
 *                          added as ordinary project includes (-I).
 * The third shows which warnings OGRE's headers would raise under the project
 * policy; those are written to the evidence record. */

import childProcess from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import process from "node:process";
import { fileURLToPath } from "node:url";

const scriptDirectory = path.dirname(fileURLToPath(import.meta.url));
const repositoryRoot = path.resolve(scriptDirectory, "../..");
const root = path.join(repositoryRoot, "build/w03-013-warnings");
const source = path.join(root, "probe");
const tree = path.join(root, "release");
/* Boundary files where a blanket suppression would hide project warnings. */
const boundaryGlobs = ["cmake", "src/world3d", "tools/world3d/backend-package-probe"];
const blanket = /diagnostic\s+ignored|(^|[\s"'(;])-w([\s"');]|$)|-Wno-|(^|[\s"'(;])\/w([\s"');]|$)|\/wd\d/u;

function fail(message) {
	console.error(`verify-w03-013-warning-policy: ${message}`);
	process.exit(1);
}

function run(command, argumentsList) {
	const result = childProcess.spawnSync(command, argumentsList, { cwd: repositoryRoot, encoding: "utf8", maxBuffer: 256 * 1024 * 1024 });
	if (result.error !== undefined) fail(`${command} could not run: ${result.error.message}`);
	return { status: result.status, output: `${result.stdout}\n${result.stderr}` };
}

const sha256 = bytes => crypto.createHash("sha256").update(bytes).digest("hex");
const argumentsList = process.argv.slice(2);
const outputPath = argumentsList[0] === "--output" && argumentsList.length === 2 ? path.resolve(repositoryRoot, argumentsList[1]) : null;
if (argumentsList.length !== 0 && outputPath === null) fail("usage: verify-w03-013-warning-policy.mjs [--output <repo-relative-json>]");

const cases = [];
function record(name, pass, details = {}) {
	cases.push({ name, result: pass ? "pass" : "fail", ...details });
	if (!pass) console.error(`case ${name} failed: ${JSON.stringify(details).slice(0, 4000)}`);
}

/* 1. No blanket suppression at the boundary. */
const hits = [];
for (const base of boundaryGlobs) {
	const absolute = path.join(repositoryRoot, base);
	const entries = fs.statSync(absolute).isDirectory() ? fs.readdirSync(absolute, { recursive: true }).map(entry => path.join(base, entry)) : [base];
	for (const entry of entries) {
		if (base === "cmake" && !/^cmake\/World3D[^/]*\.cmake$/u.test(entry)) continue;
		const file = path.join(repositoryRoot, entry);
		if (!fs.statSync(file).isFile()) continue;
		fs.readFileSync(file, "utf8").split("\n").forEach((line, index) => {
			const code = line.replace(/#.*$/u, "").replace(/\/\/.*$/u, "");
			if (blanket.test(code)) hits.push(`${entry}:${index + 1}`);
		});
	}
}
record("no-blanket-suppression-at-boundary", hits.length === 0, { hits });

/* 2. The shipped probe target carries the policy and system includes. */
const packageFlags = path.join(repositoryRoot, "build/w03-007-backend/release/CMakeFiles/world3d_package_probe.dir/flags.make");
const flags = fs.existsSync(packageFlags) ? fs.readFileSync(packageFlags, "utf8") : "";
record("package-probe-uses-policy-and-system-includes", flags.includes("-Werror") && /-isystem \S+\/include\/OGRE\b/u.test(flags) && !/(^|\s)-I\S+\/include\/OGRE/u.test(flags), { flags_present: flags !== "" });

/* 3-6. Probe project. */
const headers = ["OgreRoot.h", "OgreHlmsPbs.h", "OgreHlmsUnlit.h", "OgreHlmsManager.h", "OgreSceneManager.h", "OgreCamera.h", "OgreItem.h", "OgreMesh2.h", "OgreTextureGpuManager.h", "Compositor/OgreCompositorManager2.h", "OgreArchiveManager.h", "OgreLogManager.h"];
fs.mkdirSync(source, { recursive: true });
const clean = `${headers.map(header => `#include <${header}>`).join("\n")}\n\nint World3DAdapterProbe(int value)\n{\n\treturn Ogre::Root::getSingletonPtr() == nullptr ? value : value + 1;\n}\n`;
fs.writeFileSync(path.join(source, "adapter_clean.cpp"), clean);
fs.writeFileSync(path.join(source, "adapter_warning.cpp"), `${clean}\nint World3DAdapterWarning()\n{\n\tint unused_in_project_code = 42;\n\treturn 0;\n}\n`);
fs.writeFileSync(path.join(source, "CMakeLists.txt"), [
	"cmake_minimum_required(VERSION 3.19)",
	"project(w03_013_probe CXX)",
	`list(APPEND CMAKE_MODULE_PATH "${path.join(repositoryRoot, "cmake")}")`,
	"include(World3DBackend)",
	"world3d_add_backend()",
	"foreach(name adapter_clean adapter_warning headers_as_project)",
	"  if(name STREQUAL \"adapter_clean\")",
	"    add_library(${name} OBJECT adapter_clean.cpp)",
	"  elseif(name STREQUAL \"adapter_warning\")",
	"    add_library(${name} OBJECT EXCLUDE_FROM_ALL adapter_warning.cpp)",
	"  else()",
	"    add_library(${name} OBJECT EXCLUDE_FROM_ALL adapter_clean.cpp)",
	"  endif()",
	"  set_target_properties(${name} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)",
	"  if(NOT name STREQUAL \"headers_as_project\")",
	"    target_link_libraries(${name} PRIVATE World3DBackend::Renderer)",
	"  endif()",
	"  add_dependencies(${name} world3d_backend)",
	"  world3d_apply_warning_policy(${name})",
	"endforeach()",
	"# Test-only: the same OGRE directories as ordinary project includes (not",
	"# linked to the imported targets, which would make them system includes),",
	"# and no error limit so every warning is recorded.",
	"set(ogre \"${WORLD3D_BACKEND_INSTALL_DIR}/include/OGRE\")",
	"target_include_directories(headers_as_project PRIVATE \"${ogre}\" \"${ogre}/Hlms/Common\" \"${ogre}/Hlms/Pbs\" \"${ogre}/Hlms/Unlit\" \"${ogre}/RenderSystems/Metal\")",
	"target_compile_options(headers_as_project PRIVATE -ferror-limit=0)",
	"",
].join("\n"));

const configure = run("cmake", ["-S", source, "-B", tree, "-G", "Unix Makefiles", "-DCMAKE_BUILD_TYPE=Release"]);
if (configure.status !== 0) fail(configure.output.slice(-4000));
/* Build the backend on its own first: OGRE's own compile output is not
 * project output and must not be counted against the adapter. */
const backend = run("cmake", ["--build", tree, "--target", "world3d_backend"]);
if (backend.status !== 0) fail(backend.output.slice(-4000));
const cleanBuild = run("cmake", ["--build", tree, "--target", "adapter_clean"]);
record("adapter-clean-builds-with-warnings-as-errors", cleanBuild.status === 0 && !/\bwarning:/u.test(cleanBuild.output), { status: cleanBuild.status, warnings: (cleanBuild.output.match(/\bwarning:/gu) ?? []).length });

const warningBuild = run("cmake", ["--build", tree, "--target", "adapter_warning"]);
const projectDiagnostic = /adapter_warning\.cpp:\d+:\d+: error: unused variable 'unused_in_project_code' \[-Werror,-Wunused-variable\]/u.test(warningBuild.output);
record("warning-in-project-adapter-fails-build", warningBuild.status !== 0 && projectDiagnostic, { status: warningBuild.status, diagnostic_in_project_file: projectDiagnostic });

const asProject = run("cmake", ["--build", tree, "--target", "headers_as_project"]);
const diagnostics = [...asProject.output.matchAll(/^(\S+?):\d+:\d+: (?:error|warning): .*\[(-W[^\],]+(?:,-W[^\]]+)?)\]$/gmu)].map(match => ({ file: match[1], flag: match[2].replace(/^-Werror,/u, "") }));
const installInclude = path.join(tree, "world3d-backend/install/include/OGRE");
const inThirdParty = diagnostics.filter(entry => entry.file.startsWith(installInclude));
const byFlag = {};
const byHeader = {};
for (const entry of inThirdParty) {
	byFlag[entry.flag] = (byFlag[entry.flag] ?? 0) + 1;
	const header = path.relative(installInclude, entry.file);
	byHeader[header] = (byHeader[header] ?? 0) + 1;
}
record("third-party-headers-would-fail-as-project-code", asProject.status !== 0 && inThirdParty.length > 0 && inThirdParty.length === diagnostics.length, { status: asProject.status, diagnostics: diagnostics.length, in_third_party_headers: inThirdParty.length });
record("third-party-warnings-isolated-by-system-includes", cleanBuild.status === 0 && inThirdParty.length > 0 && !/\bwarning:/u.test(cleanBuild.output), { isolated_diagnostics: inThirdParty.length });

const report = {
	schema_version: 1,
	task: "W03-013",
	result: cases.every(entry => entry.result === "pass") ? "pass" : "fail",
	inputs: Object.fromEntries(["cmake/World3DWarnings.cmake", "cmake/World3DBackend.cmake", "cmake/World3DBackendMetal.cmake", "tools/world3d/backend-package-probe/CMakeLists.txt"].map(file => [file, sha256(fs.readFileSync(path.join(repositoryRoot, file)))])),
	compiler: run("c++", ["--version"]).output.split("\n")[0].trim(),
	probe_headers: headers,
	isolated_third_party_warnings: {
		total: inThirdParty.length,
		by_flag: Object.fromEntries(Object.entries(byFlag).sort()),
		by_header: Object.fromEntries(Object.entries(byHeader).sort()),
	},
	cases,
};
const serialized = `${JSON.stringify(report, null, 2)}\n`;
if (outputPath !== null) {
	fs.mkdirSync(path.dirname(outputPath), { recursive: true });
	fs.writeFileSync(outputPath, serialized);
}
console.log(serialized);
process.exit(report.result === "pass" ? 0 : 1);
