#!/usr/bin/env node
// OpenTTD-3D, GNU GPL version 2. W36-001 offline authored voxel pack compiler.
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const hash = bytes => crypto.createHash("sha256").update(bytes).digest("hex");
const fail = message => { throw new Error(message); };
const id = value => typeof value === "string" && /^[a-z][a-z0-9_-]{0,47}$/u.test(value);
const bounded = (value, min, max) => Number.isFinite(value) && value >= min && value <= max;
const integer = (value, min, max) => Number.isInteger(value) && bounded(value, min, max);
function keys(value, names) {
	if (!value || Array.isArray(value) || typeof value !== "object" ||
		Object.keys(value).sort().join() !== [...names].sort().join()) fail("voxel schema fields invalid");
}
function list(value, max, label) {
	if (!Array.isArray(value) || value.length < 1 || value.length > max) fail(`${label} count invalid`);
}
const faces = [
	[[1, 0, 0], [[1, 0, 0], [1, 1, 0], [1, 1, 1], [1, 0, 1]]],
	[[-1, 0, 0], [[0, 0, 1], [0, 1, 1], [0, 1, 0], [0, 0, 0]]],
	[[0, 1, 0], [[0, 1, 1], [1, 1, 1], [1, 1, 0], [0, 1, 0]]],
	[[0, -1, 0], [[0, 0, 0], [1, 0, 0], [1, 0, 1], [0, 0, 1]]],
	[[0, 0, 1], [[1, 0, 1], [1, 1, 1], [0, 1, 1], [0, 0, 1]]],
	[[0, 0, -1], [[0, 0, 0], [0, 1, 0], [1, 1, 0], [1, 0, 0]]],
];

/** Pure offline compilation. Coordinates are right-handed, Y up, +Z panel front. */
export function CompileVoxelPack(source, { greedy = false } = {}) {
	keys(source, ["schema_version", "pack_id", "voxel_size", "palette", "models"]);
	if (source.schema_version !== 1 || source.pack_id !== "m1") fail("voxel schema/pack identifier invalid");
	if (!bounded(source.voxel_size, 0.001, 16)) fail("voxel scale invalid");
	list(source.palette, 64, "palette"); list(source.models, 32, "voxel model");
	const palette = source.palette.map(entry => {
		keys(entry, ["id", "rgba"]);
		if (!id(entry.id) || !Array.isArray(entry.rgba) || entry.rgba.length !== 4 ||
			!entry.rgba.every(c => integer(c, 0, 255)) || entry.rgba[3] !== 255) fail("palette entry invalid");
		return { id: entry.id, rgba: [...entry.rgba] };
	}).sort((a, b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
	const materials = new Map(palette.map((entry, i) => [entry.id, i]));
	if (materials.size !== palette.length) fail("duplicate palette identifier");
	const modelIds = new Set(); let total = 0;
	const models = source.models.map(model => {
		keys(model, ["id", "bounds", "voxels", "anchors"]); keys(model.bounds, ["min", "max"]);
		if (!id(model.id) || modelIds.has(model.id)) fail("invalid/duplicate voxel model identifier");
		modelIds.add(model.id);
		for (const end of [model.bounds.min, model.bounds.max])
			if (!Array.isArray(end) || end.length !== 3 || !end.every(n => integer(n, -256, 256))) fail("voxel bounds invalid");
		if (model.bounds.min.some((n, i) => n >= model.bounds.max[i])) fail("voxel bounds empty");
		list(model.voxels, 16384, "voxel"); total += model.voxels.length;
		if (total > 65536) fail("voxel total count invalid");
		const occupied = new Set();
		const voxels = model.voxels.map(cell => {
			if (!Array.isArray(cell) || cell.length !== 4 || !cell.slice(0, 3).every((n, i) =>
				integer(n, model.bounds.min[i], model.bounds.max[i] - 1))) fail("voxel outside integer bounds");
			if (!materials.has(cell[3])) fail("voxel material unknown");
			const key = cell.slice(0, 3).join(); if (occupied.has(key)) fail("duplicate occupied voxel");
			occupied.add(key); return [...cell];
		}).sort((a, b) => a[0] - b[0] || a[1] - b[1] || a[2] - b[2]);
		for (let axis = 0; axis < 3; ++axis) {
			if (Math.min(...voxels.map(v => v[axis])) !== model.bounds.min[axis] ||
				Math.max(...voxels.map(v => v[axis])) + 1 !== model.bounds.max[axis]) fail("voxel bounds must equal occupied extents");
		}
		if (!model.anchors || Array.isArray(model.anchors) || typeof model.anchors !== "object" || Object.keys(model.anchors).length > 16) fail("voxel anchors invalid");
		const anchors = {};
		for (const name of Object.keys(model.anchors).sort()) {
			const point = model.anchors[name];
			if (!id(name) || !Array.isArray(point) || point.length !== 3 ||
				!point.every((n, i) => bounded(n, model.bounds.min[i], model.bounds.max[i]))) fail("voxel anchor outside bounds");
			anchors[name] = [...point];
		}
		return { id: model.id, bounds: { min: [...model.bounds.min], max: [...model.bounds.max] }, voxels, anchors };
	}).sort((a, b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
	const canonical = { schema_version: 1, pack_id: "m1", voxel_size: source.voxel_size, palette, models };
	const size = source.voxel_size;
	const compiled = models.map(model => {
		const occupied = new Set(model.voxels.map(v => v.slice(0, 3).join()));
		const vertices = [], indices = [];
		const planes = new Map();
		for (const cell of model.voxels) for (const [normal, corners] of faces) {
			if (occupied.has(normal.map((n, i) => cell[i] + n).join())) continue;
			if (greedy) {
				const axis = normal.findIndex(n => n !== 0), uv = [0, 1, 2].filter(a => a !== axis);
				const plane = cell[axis] + (normal[axis] > 0 ? 1 : 0), material = materials.get(cell[3]);
				const key = [axis, normal[axis], plane, material].join();
				if (!planes.has(key)) planes.set(key, { axis, uv, plane, normal, corners, material, cells: new Set() });
				planes.get(key).cells.add([cell[uv[0]], cell[uv[1]]].join());
				continue;
			}
			const base = vertices.length;
			for (const corner of corners) vertices.push([...corner.map((n, i) => (n + cell[i]) * size), ...normal, materials.get(cell[3])]);
			indices.push(base, base + 1, base + 2, base, base + 2, base + 3);
		}
		// Only coplanar faces with identical outward normal and material may merge.
		for (const { axis, uv, plane, normal, corners, material, cells } of planes.values()) {
			const starts = [...cells].map(p => p.split(",").map(Number)).sort((a, b) => a[1] - b[1] || a[0] - b[0]);
			for (const [u, v] of starts) {
				if (!cells.has([u, v].join())) continue;
				let width = 1, height = 1;
				while (cells.has([u + width, v].join())) ++width;
				while (Array.from({ length: width }, (_, du) => cells.has([u + du, v + height].join())).every(Boolean)) ++height;
				for (let dv = 0; dv < height; ++dv) for (let du = 0; du < width; ++du) cells.delete([u + du, v + dv].join());
				const base = vertices.length;
				for (const corner of corners) {
					const point = [0, 0, 0]; point[axis] = plane;
					point[uv[0]] = u + corner[uv[0]] * width; point[uv[1]] = v + corner[uv[1]] * height;
					vertices.push([...point.map(n => n * size), ...normal, material]);
				}
				indices.push(base, base + 1, base + 2, base, base + 2, base + 3);
			}
		}
		return { id: model.id, voxel_count: model.voxels.length,
			bounds: { min: model.bounds.min.map(n => n * size), max: model.bounds.max.map(n => n * size) },
			anchors: Object.fromEntries(Object.entries(model.anchors).map(([name, point]) => [name, point.map(n => n * size)])), vertices, indices };
	});
	const bytes = Buffer.from(JSON.stringify({ schema_version: 1, pack_id: "m1", canonical_source_sha256: hash(JSON.stringify(canonical)), palette, models: compiled }) + "\n");
	if (bytes.length > 64 * 1024 * 1024) fail("voxel compiled bytes exceed bound");
	return bytes;
}

function safePath(relative) {
	if (typeof relative !== "string" || relative.length > 256 || relative.split("/").some(p =>
		!(/^[A-Za-z0-9_-][A-Za-z0-9_.-]*$/u.test(p)) || p === "." || p === "..")) fail("voxel path invalid");
	let current = root;
	for (const part of relative.split("/")) {
		current = path.join(current, part);
		try { if (fs.lstatSync(current).isSymbolicLink()) fail("voxel path symlink rejected"); }
		catch (error) { if (error.code !== "ENOENT") throw error; }
	}
	return current;
}
function read(relative, bound) {
	const absolute = safePath(relative), status = fs.statSync(absolute);
	if (!status.isFile() || status.size < 1 || status.size > bound) fail("voxel file size invalid");
	return fs.readFileSync(absolute);
}

/** Only build/v2 output may be overwritten; authoring and reference files stay intact. */
export function CompilePackFiles({ source, provenance, output }) {
	const target = safePath(output);
	if (!output.startsWith("build/v2/") || output === source || output === provenance) fail("voxel output path invalid");
	const sourceBytes = read(source, 4 * 1024 * 1024), sourceData = JSON.parse(sourceBytes);
	const proof = JSON.parse(read(provenance, 256 * 1024));
	if (proof.schema_version !== 1 || proof.pack_id !== "m1" || proof.license !== "GPL-2.0-only" ||
		proof.source_path !== source || proof.source_sha256 !== hash(sourceBytes)) fail("voxel provenance/source hash invalid");
	if (proof.upstream?.repository !== "https://github.com/OpenTTD/OpenGFX" || proof.upstream.version !== "8.0" ||
		proof.upstream.revision !== "e68bd9b7cb60305aa98c687b6836e0e0b08e2847") fail("voxel provenance upstream pin invalid");
	list(proof.references, 32, "voxel reference"); list(proof.models, 32, "voxel provenance model");
	const references = new Map();
	for (const reference of proof.references) {
		if (!reference.path?.startsWith("assets/world3d/v2/m1/reference/") || references.has(reference.path)) fail("voxel reference path invalid/duplicate");
		if (hash(read(reference.path, 1024 * 1024)) !== reference.sha256) fail("voxel reference hash mismatch");
		references.set(reference.path, reference.role);
	}
	for (const role of ["license", "credits", "artwork", "mapping"])
		if (![...references.values()].includes(role)) fail("voxel provenance notices/art references missing");
	if (proof.models.length !== sourceData.models?.length || new Set(proof.models.map(m => m.id)).size !== proof.models.length) fail("voxel provenance model count invalid");
	for (const model of sourceData.models) {
		const record = proof.models.find(m => m.id === model.id);
		if (record?.license !== "GPL-2.0-only" || !record.adaptation?.trim() || !record.reference_paths?.length || !record.reference_paths.every(p => references.has(p))) fail("voxel model provenance/license missing");
	}
	const bytes = CompileVoxelPack(sourceData);
	fs.mkdirSync(path.dirname(target), { recursive: true }); fs.writeFileSync(target, bytes);
	return { bytes: bytes.length, sha256: hash(bytes), source_sha256: hash(sourceBytes) };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
	try {
		const args = process.argv.slice(2), options = {};
		if (args.length !== 6) fail("usage: --source <relative> --provenance <relative> --output <build/v2/relative>");
		for (let i = 0; i < args.length; i += 2) {
			const key = args[i].slice(2);
			if (!args[i].startsWith("--") || !["source", "provenance", "output"].includes(key) || key in options) fail("voxel CLI option invalid");
			options[key] = args[i + 1];
		}
		console.log(JSON.stringify(CompilePackFiles(options)));
	} catch (error) { console.error(error.message); process.exitCode = 1; }
}
