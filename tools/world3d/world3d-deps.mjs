#!/usr/bin/env node

/* W03-002: acquire and verify the pinned World3D backend source archives
 * named by cmake/world3d-deps/world3d-dependencies.lock.json (ADR-009).
 *
 * This is the only World3D step allowed to use the network, and only in
 * --bootstrap mode without --offline. An admitted archive is never replaced:
 * a present file that does not match the lock is an error, not a re-download. */

import childProcess from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import process from "node:process";
import { fileURLToPath } from "node:url";

const scriptDirectory = path.dirname(fileURLToPath(import.meta.url));
const repositoryRoot = path.resolve(scriptDirectory, "../..");
const externalRoot = fs.realpathSync(path.resolve(repositoryRoot, ".."));
const defaultLock = path.join(repositoryRoot, "cmake/world3d-deps/world3d-dependencies.lock.json");
const defaultArchiveDirectory = path.join(externalRoot, "world3d-external/archives");

function fail(message) {
	console.error(`world3d-deps: ${message}`);
	process.exit(1);
}

function sha256File(filePath) {
	const hash = crypto.createHash("sha256");
	const descriptor = fs.openSync(filePath, "r");
	try {
		const buffer = Buffer.allocUnsafe(1 << 20);
		for (let read; (read = fs.readSync(descriptor, buffer, 0, buffer.length, null)) > 0;) hash.update(buffer.subarray(0, read));
	} finally {
		fs.closeSync(descriptor);
	}
	return hash.digest("hex");
}

function insideExternalRoot(candidate) {
	const relative = path.relative(externalRoot, candidate);
	return relative !== "" && !relative.startsWith("..") && !path.isAbsolute(relative);
}

/* Mirrors the schema checks in cmake/World3DDependencies.cmake so both
 * consumers reject the same malformed lock. */
function readLock(lockPath) {
	const lock = JSON.parse(fs.readFileSync(lockPath, "utf8"));
	if (lock.schema_version !== 1 || !Array.isArray(lock.dependencies) || lock.dependencies.length === 0) fail(`${lockPath}: schema_version must be 1 with a non-empty dependencies array`);
	const names = new Set();
	for (const [index, dependency] of lock.dependencies.entries()) {
		const where = `dependencies[${index}]`;
		const checks = [
			["name", /^[a-z0-9][a-z0-9-]*$/u], ["version", /^\S+$/u], ["revision", /^[0-9a-f]{40}$/u], ["url", /^https:\/\/\S+$/u],
			["archive", /^[A-Za-z0-9][A-Za-z0-9._-]*$/u], ["sha256", /^[0-9a-f]{64}$/u], ["archive_root", /^[A-Za-z0-9][A-Za-z0-9._-]*$/u], ["license", /^\S.*$/u],
		];
		for (const [key, pattern] of checks) if (typeof dependency[key] !== "string" || !pattern.test(dependency[key])) fail(`${where}.${key} is missing or invalid`);
		if (!Number.isSafeInteger(dependency.size) || dependency.size <= 0) fail(`${where}.size must be a positive integer`);
		if (names.has(dependency.name)) fail(`dependency '${dependency.name}' is declared twice`);
		names.add(dependency.name);
		if (!Array.isArray(dependency.patches)) fail(`${where}.patches must be an array`);
		for (const [patchIndex, patch] of dependency.patches.entries()) {
			const patchWhere = `${where}.patches[${patchIndex}]`;
			if (typeof patch.path !== "string" || !/^tools\/world3d\/patches\/[A-Za-z0-9._-]+\.patch$/u.test(patch.path)) fail(`${patchWhere}.path is invalid`);
			if (typeof patch.sha256 !== "string" || !/^[0-9a-f]{64}$/u.test(patch.sha256)) fail(`${patchWhere}.sha256 is invalid`);
			if (!Number.isInteger(patch.strip) || patch.strip < 0 || patch.strip > 9) fail(`${patchWhere}.strip is invalid`);
			if (typeof patch.provenance !== "string" || !/^W\d\d-\d\d\d$/u.test(patch.provenance)) fail(`${patchWhere}.provenance is invalid`);
			if (typeof patch.reason !== "string" || patch.reason === "") fail(`${patchWhere}.reason must not be empty`);
		}
		if (dependency.build_profile !== undefined) {
			const profile = dependency.build_profile;
			if (typeof profile.path !== "string" || !/^tools\/world3d\/[A-Za-z0-9._-]+\.json$/u.test(profile.path)) fail(`${where}.build_profile.path is invalid`);
			if (typeof profile.sha256 !== "string" || !/^[0-9a-f]{64}$/u.test(profile.sha256)) fail(`${where}.build_profile.sha256 is invalid`);
			if (typeof profile.provenance !== "string" || !/^W\d\d-\d\d\d$/u.test(profile.provenance)) fail(`${where}.build_profile.provenance is invalid`);
		}
	}
	return lock;
}

/* Returns null when the file matches, otherwise a human-readable mismatch. */
function mismatch(filePath, size, sha256) {
	const stat = fs.lstatSync(filePath, { throwIfNoEntry: false });
	if (stat === undefined) return "missing";
	if (!stat.isFile()) return "not a regular file";
	if (size !== undefined && stat.size !== size) return `size ${stat.size}, expected ${size}`;
	const actual = sha256File(filePath);
	return actual === sha256 ? null : `SHA-256 ${actual}, expected ${sha256}`;
}

function archiveDirectory(requested) {
	const directory = path.resolve(requested ?? defaultArchiveDirectory);
	if (fs.lstatSync(directory, { throwIfNoEntry: false })?.isSymbolicLink()) fail(`archive directory must not be a symlink: ${directory}`);
	/* Resolve the nearest existing ancestor so a not-yet-created directory is
	 * still checked against the real external root. */
	let existing = directory;
	while (!fs.existsSync(existing)) existing = path.dirname(existing);
	const canonical = path.join(fs.realpathSync(existing), path.relative(existing, directory));
	if (!insideExternalRoot(canonical)) fail(`archive directory must be below ${externalRoot}: ${directory}`);
	return canonical;
}

function verifyPatches(dependency) {
	if (dependency.build_profile !== undefined) {
		const problem = mismatch(path.join(repositoryRoot, dependency.build_profile.path), undefined, dependency.build_profile.sha256);
		if (problem !== null) fail(`${dependency.name} build profile ${dependency.build_profile.path}: ${problem}`);
	}
	return dependency.patches.map(patch => {
		const problem = mismatch(path.join(repositoryRoot, patch.path), undefined, patch.sha256);
		if (problem !== null) fail(`${dependency.name} patch ${patch.path}: ${problem}`);
		return { path: patch.path, sha256: patch.sha256 };
	});
}

/* Stages bytes next to the target, verifies them, then renames atomically, so a
 * partial or wrong download can never occupy the admitted path. */
function admit(target, dependency, produce) {
	const partial = path.join(path.dirname(target), `.partial-${dependency.archive}-${process.pid}`);
	try {
		produce(partial);
		const problem = mismatch(partial, dependency.size, dependency.sha256);
		if (problem !== null) fail(`${dependency.name}: acquired bytes rejected (${problem}); nothing was admitted`);
		fs.chmodSync(partial, 0o444);
		fs.renameSync(partial, target);
	} finally {
		fs.rmSync(partial, { force: true });
	}
}

/* Only the fields that identify the archive bytes; patches and build profiles
 * are applied later and may change without re-admitting the archive. */
function archiveIdentity(dependency) {
	const { name, version, revision, url, archive, size, sha256, archive_root } = dependency;
	return { name, version, revision, url, archive, size, sha256, archive_root };
}

function writeReceipt(directory, dependency, source) {
	const receipt = path.join(directory, `${dependency.archive}.lock.json`);
	const content = `${JSON.stringify({ schema_version: 1, admitted_by: "tools/world3d/world3d-deps.mjs", source, dependency }, null, 2)}\n`;
	if (fs.existsSync(receipt)) {
		const previous = JSON.parse(fs.readFileSync(receipt, "utf8"));
		if (JSON.stringify(archiveIdentity(previous.dependency)) !== JSON.stringify(archiveIdentity(dependency))) fail(`${receipt} records a different archive identity; the admitted archive belongs to another lock`);
		return;
	}
	fs.writeFileSync(receipt, content, { mode: 0o444 });
}

function bootstrap(lock, directory, seedDirectory, offline) {
	fs.mkdirSync(directory, { recursive: true });
	const results = [];
	for (const dependency of lock.dependencies) {
		const patches = verifyPatches(dependency);
		const target = path.join(directory, dependency.archive);
		let source;
		if (fs.lstatSync(target, { throwIfNoEntry: false }) !== undefined) {
			const problem = mismatch(target, dependency.size, dependency.sha256);
			if (problem !== null) fail(`${dependency.name}: ${target} is present but does not match the lock (${problem}); remove it deliberately, it is never overwritten`);
			source = "already-admitted";
		} else if (seedDirectory !== undefined && mismatch(path.join(seedDirectory, dependency.archive), dependency.size, dependency.sha256) === null) {
			admit(target, dependency, partial => fs.copyFileSync(path.join(seedDirectory, dependency.archive), partial, fs.constants.COPYFILE_FICLONE));
			source = `seeded-from:${path.relative(externalRoot, path.resolve(seedDirectory))}`;
		} else if (offline) {
			fail(`${dependency.name}: ${dependency.archive} is not admitted and --offline forbids downloading it`);
		} else {
			admit(target, dependency, partial => {
				const result = childProcess.spawnSync("curl", ["--fail", "--location", "--silent", "--show-error", "--retry", "2", "--proto", "=https", "--tlsv1.2", "--output", partial, dependency.url], { stdio: ["ignore", "inherit", "inherit"] });
				if (result.status !== 0) fail(`${dependency.name}: download of ${dependency.url} failed with status ${result.status}`);
			});
			source = `downloaded:${dependency.url}`;
		}
		writeReceipt(directory, dependency, source);
		results.push({ name: dependency.name, archive: path.relative(externalRoot, target), size: dependency.size, sha256: dependency.sha256, source, patches });
	}
	return results;
}

function verify(lock, directory) {
	return lock.dependencies.map(dependency => {
		const target = path.join(directory, dependency.archive);
		const problem = mismatch(target, dependency.size, dependency.sha256);
		if (problem !== null) fail(`${dependency.name}: ${target}: ${problem}`);
		return { name: dependency.name, archive: path.relative(externalRoot, target), size: dependency.size, sha256: dependency.sha256, patches: verifyPatches(dependency) };
	});
}

function usage() {
	console.log("Usage: node tools/world3d/world3d-deps.mjs --verify [--archive-dir DIR] [--lock FILE]");
	console.log("       node tools/world3d/world3d-deps.mjs --bootstrap [--archive-dir DIR] [--seed-from DIR] [--offline] [--lock FILE]");
}

const argumentsList = process.argv.slice(2);
const options = new Map();
const flags = new Set();
for (let index = 0; index < argumentsList.length; index++) {
	const argument = argumentsList[index];
	if (["--verify", "--bootstrap", "--offline", "--help"].includes(argument)) flags.add(argument);
	else if (["--archive-dir", "--seed-from", "--lock"].includes(argument) && argumentsList[index + 1] !== undefined && !options.has(argument)) options.set(argument, argumentsList[++index]);
	else { usage(); fail(`unexpected argument: ${argument}`); }
}
if (flags.has("--help")) { usage(); process.exit(0); }
if (flags.has("--verify") === flags.has("--bootstrap")) { usage(); fail("choose exactly one of --verify or --bootstrap"); }
if (flags.has("--verify") && (flags.has("--offline") || options.has("--seed-from"))) fail("--offline and --seed-from apply only to --bootstrap");

const lockPath = path.resolve(options.get("--lock") ?? defaultLock);
const lock = readLock(lockPath);
const directory = archiveDirectory(options.get("--archive-dir"));
const results = flags.has("--verify") ? verify(lock, directory) : bootstrap(lock, directory, options.get("--seed-from"), flags.has("--offline"));
console.log(JSON.stringify({ result: "pass", mode: flags.has("--verify") ? "verify" : "bootstrap", lock: path.relative(repositoryRoot, lockPath), archive_directory: path.relative(externalRoot, directory), dependencies: results }, null, 2));
