#!/usr/bin/env node
// OpenTTD-3D, GNU GPL version 2.
// Compiles approved object-catalog models into the one pack the game reads.
//   node tools/world3d/compile-catalog-pack.mjs [--output <dir>] [--check]
// File: "W3DCAT01", u32 header length, u32 zero, header JSON, then the payload the
// header describes: vertices (8 f32: position, normal, uv), u32 indices, atlas bytes.
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import zlib from "node:zlib";
import { Worker, isMainThread, parentPort, workerData } from "node:worker_threads";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const fail = message => { throw new Error(message); };
const sha256 = bytes => crypto.createHash("sha256").update(bytes).digest("hex");
const CATALOG = "models/v2/OBJECT-CATALOG-20261101", BLENDER = "models/v2/BLENDER-HOUSES-20261224/web";
const GUTTER = 1;

/** RGB to palette index from the game's own table. Animated and unused entries are never a source. */
export function paletteIndices(source) {
	const table = source.slice(source.indexOf("static const Palette _palette"), source.indexOf("// First dirty"));
	const rows = [...table.matchAll(/M\(\s*(\d+),\s*(\d+),\s*(\d+)\)/g)].map(m => m.slice(1, 4).map(Number));
	if (rows.length !== 255) fail(`palette table has ${rows.length} colours`);
	const colours = [[0, 0, 0], ...rows], index = new Map(); // Entry 0 is the transparent one.
	for (let i = 1; i < 215; ++i) {
		const key = colours[i][0] << 16 | colours[i][1] << 8 | colours[i][2];
		if (!index.has(key)) index.set(key, i);
	}
	// First step of every colour cycle, as the game starts them (DoPaletteAnimations). A still colour of the same value wins.
	const cycles = source.slice(source.indexOf("_extra_palette_values")), list = name => {
		const at = cycles.indexOf(`/* ${name} */`);
		return at < 0 ? [] : [...cycles.slice(at, cycles.indexOf("}", at)).matchAll(/M\(\s*(\d+),\s*(\d+),\s*(\d+)\)/g)].map(m => m[1] << 16 | m[2] << 8 | m[3]);
	};
	const third = colours => colours.filter((c, i) => i % 3 === 0);
	for (const [first, cycle] of [[227, list("fizzy drinks")], [232, list("oil refinery")], [239, [255 << 16, 128 << 16]], [241, list("lighthouse & stadium").slice(0, 1)],
		[245, list("dark blue water")], [245, list("dark blue water Toyland")], [250, third(list("glittery water"))], [250, third(list("glittery water Toyland"))]])
		cycle.forEach((c, i) => { if (!index.has(c)) index.set(c, first + i); });
	const white = colours[255][0] << 16 | colours[255][1] << 8 | colours[255][2];
	if (!index.has(white)) index.set(white, 255);
	index.set(212 << 16 | 212, 215); // The debug pink of unused entries is part of three source pictures.
	// The two company ranges are remapped by the game, so their colours must not be ambiguous.
	for (const [first, last] of [[80, 87], [198, 205]]) for (let i = first; i <= last; ++i) {
		const key = colours[i][0] << 16 | colours[i][1] << 8 | colours[i][2];
		if (index.get(key) !== i || colours.some((c, j) => j !== i && j && j < 215 && (c[0] << 16 | c[1] << 8 | c[2]) === key)) fail(`company colour ${i} is ambiguous`);
	}
	return { colours, index };
}

/** Building sites are true-colour pictures in OpenGFX: like the game's own encoder, take the closest still colour, never a company one. */
const FARTHEST = 64, closest = (() => {
	const memo = new Map();
	return (palette, rgb) => {
		if (!memo.has(rgb)) {
			let best = 226, least = FARTHEST; // 226 is unused by the game and marks a colour it cannot show.
			for (let i = 1; i < 215; ++i) {
				if (i >= 80 && i <= 87 || i >= 198 && i <= 205) continue;
				const [r, g, b] = palette.colours[i], distance = Math.hypot(r - (rgb >> 16), g - (rgb >> 8 & 255), b - (rgb & 255));
				if (distance < least) { least = distance; best = i; }
			}
			memo.set(rgb, best);
		}
		return memo.get(rgb);
	};
})();
/** Whole texture as palette indices; 0 is transparent. */
const indexed = new WeakMap();
function indexTexture(image, palette, name) {
	if (indexed.has(image)) return indexed.get(image);
	const out = new Uint8Array(image.width * image.height), { rgba } = image;
	for (let i = 0; i < out.length; ++i) {
		const alpha = rgba[i * 4 + 3];
		if (alpha === 0) continue;
		if (alpha !== 255) fail(`${name}: partly transparent pixel ${i % image.width},${Math.floor(i / image.width)}`);
		const rgb = rgba[i * 4] << 16 | rgba[i * 4 + 1] << 8 | rgba[i * 4 + 2];
		out[i] = palette.index.get(rgb) ?? closest(palette, rgb); // Only sampled pixels must be valid.
	}
	indexed.set(image, out);
	return out;
}

const gcd = (a, b) => { while (b) [a, b] = [b, a % b]; return a; };
/** Size and phase of the enlarged source pixel along one axis of a texture region. */
function step(changes, length) {
	if (!changes.length) return { size: length, first: 0 };
	let size = 0;
	for (const at of changes) size = gcd(size, at - changes[0]);
	if (!size) size = Math.max(changes[0], length - changes[0]);
	return { size, first: changes[0] % size };
}

/** Smallest crop that returns the same colour for every point of the region. */
function crop(pixels, width, height, [x0, y0, x1, y1]) {
	const columns = [], rows = [];
	for (let x = x0 + 1; x < x1; ++x) for (let y = y0; y < y1; ++y) if (pixels[y * width + x] !== pixels[y * width + x - 1]) { columns.push(x - x0); break; }
	for (let y = y0 + 1; y < y1; ++y) for (let x = x0; x < x1; ++x) if (pixels[y * width + x] !== pixels[(y - 1) * width + x]) { rows.push(y - y0); break; }
	const h = step(columns, x1 - x0), v = step(rows, y1 - y0);
	// The first source pixel may be cut off by the region, so the grid starts before it.
	const left = h.first ? h.first - h.size : 0, top = v.first ? v.first - v.size : 0;
	const w = Math.ceil((x1 - x0 - left) / h.size), t = Math.ceil((y1 - y0 - top) / v.size), out = new Uint8Array(w * t);
	for (let y = 0; y < t; ++y) for (let x = 0; x < w; ++x) {
		const X = Math.min(x1 - 1, Math.max(x0, x0 + left + x * h.size)), Y = Math.min(y1 - 1, Math.max(y0, y0 + top + y * v.size));
		out[y * w + x] = pixels[Y * width + X];
	}
	return { width: w, height: t, pixels: out, map: (u, q) => [(u - x0 - left) / h.size, (q - y0 - top) / v.size] };
}

/** Triangles of one part with catalog positions, normals and texture pixels, joined where their texture overlaps. */
function regions(part, image, name) {
	const triangles = [], { width, height } = image;
	if (part.uv_rect || part.uv_repeat0) fail(`${name}: repeated texture is not supported yet`);
	for (let i = 0; i < part.indices.length; i += 3) {
		const at = part.indices.slice(i, i + 3), uv = at.map(k => [part.uv0[k][0] * width, part.uv0[k][1] * height]);
		// Coordinates are decimal fractions of whole pixels or of exact fractions; remove only the rounding noise.
		const near = v => Math.abs(v - Math.round(v)) < 1e-3 ? Math.round(v) : v;
		const us = uv.map(p => near(p[0])), vs = uv.map(p => near(p[1]));
		let x0 = Math.floor(Math.min(...us)), x1 = Math.ceil(Math.max(...us)), y0 = Math.floor(Math.min(...vs)), y1 = Math.ceil(Math.max(...vs));
		if (x0 < 0 || y0 < 0 || x1 > width || y1 > height) fail(`${name}: texture coordinate outside the image`);
		if (x1 === x0) x0 === width ? --x0 : ++x1;
		if (y1 === y0) y0 === height ? --y0 : ++y1;
		if (part.colours && at.some(k => part.colours[k].some(c => c !== 1))) fail(`${name}: tinted vertices`);
		triangles.push({ corners: at.map((k, c) => ({ position: part.positions[k], normal: part.normals[k], uv: [us[c], vs[c]] })), rect: [x0, y0, x1, y1] });
	}
	const groups = [];
	for (const triangle of triangles) {
		let rect = triangle.rect;
		const members = [triangle];
		for (let again = true; again;) {
			again = false;
			for (let i = groups.length - 1; i >= 0; --i) {
				const g = groups[i].rect;
				if (g[0] >= rect[2] || rect[0] >= g[2] || g[1] >= rect[3] || rect[1] >= g[3]) continue;
				rect = [Math.min(g[0], rect[0]), Math.min(g[1], rect[1]), Math.max(g[2], rect[2]), Math.max(g[3], rect[3])];
				members.push(...groups[i].members); groups.splice(i, 1); again = true;
			}
		}
		groups.push({ rect, members });
	}
	return { triangles, groups };
}

/** Shelf packing, tallest first. Each crop gets a border of its own edge pixels. */
function pack(crops, limit) {
	const list = [...crops].sort((a, b) => b.height - a.height || b.width - a.width || (a.key < b.key ? -1 : 1));
	const area = list.reduce((t, c) => t + (c.width + 2 * GUTTER) * (c.height + 2 * GUTTER), 0);
	let ATLAS_WIDTH = 512;
	while (ATLAS_WIDTH < limit && ATLAS_WIDTH * ATLAS_WIDTH < area) ATLAS_WIDTH *= 2;
	let x = 0, y = 0, shelf = 0;
	for (const c of list) {
		const w = c.width + 2 * GUTTER, h = c.height + 2 * GUTTER;
		if (w > ATLAS_WIDTH) fail(`texture strip ${c.width} pixels wide does not fit the atlas`);
		if (x + w > ATLAS_WIDTH) { x = 0; y += shelf; shelf = 0; }
		c.x = x + GUTTER; c.y = y + GUTTER; x += w; shelf = Math.max(shelf, h);
	}
	const height = y + shelf, bytes = new Uint8Array(ATLAS_WIDTH * height);
	for (const c of list) for (let v = -GUTTER; v < c.height + GUTTER; ++v) for (let u = -GUTTER; u < c.width + GUTTER; ++u) {
		const U = Math.min(c.width - 1, Math.max(0, u)), V = Math.min(c.height - 1, Math.max(0, v));
		bytes[(c.y + v) * ATLAS_WIDTH + c.x + u] = c.pixels[V * c.width + U];
	}
	return { width: ATLAS_WIDTH, height, bytes };
}

export function fnv64(bytes) {
	let value = 14695981039346656037n;
	// Eight-byte words keep the game's check of a few megabytes cheap.
	const padded = Buffer.concat([bytes, Buffer.alloc((8 - bytes.length % 8) % 8)]);
	for (let i = 0; i < padded.length; i += 8) value = BigInt.asUintN(64, (value ^ padded.readBigUInt64LE(i)) * 1099511628211n);
	return value.toString(16).padStart(16, "0");
}

/** Parts by their use in the game: the tile picture, a track laid by its own type, and supports that reach down to the terrain. */
const RANGES = ["body", "ground", "track", "legs"];
const FACILITY = /^(rail-station|rail-depot|rail-waypoint|signal)-/, BRIDGE = /^bridge-/;
/** Height of one terrain step, the same in the pictures and in the game. */
const LEVEL = .25;
function use(id, name) {
	if (/^tunnel-/.test(id) && name.startsWith("grass hill")) return "track"; // The mound over the bore wears the ground of the climate.
	if (/^tunnel-/.test(id) && name.startsWith("grass ")) return "ground"; // The game's own hillside is there already.
	if (name === "ground") return "ground";
	if (/^road-1-\d+\/2$/.test(id) && /^(asphalt|lane line|pavement|kerb)$/.test(name)) return "ground"; // Tram tracks in a road: the road brings its own surface.
	if ((FACILITY.test(id) || BRIDGE.test(id)) && name.startsWith("track ")) return "track";
	return BRIDGE.test(id) && /^(leg|pillar|pillar joint|foot|pier|ramp post)$/.test(name) ? "legs" : "body";
}
/** One model as triangles that point into its shrunk pictures, in game axes. */
export function prepareModel(model, palette) {
	const pixels = indexTexture(model.image, palette, model.id), { width, height } = model.image, crops = new Map(), out = Object.fromEntries(RANGES.map(r => [r, []]));
	model.parts.forEach((part, at) => {
		const name = `${model.id}/${part.name ?? at}`, { groups } = regions(part, model.image, name);
		const flat = !part.name && part.positions.every(p => p[1] < .004) && part.normals.every(n => n[1] > .99);
		for (const { rect, members } of groups) {
			const c = crop(pixels, width, height, rect);
			if (c.pixels.includes(226)) fail(`${name}: colour outside the game palette`);
			const key = `${c.width}x${c.height}:${sha256(c.pixels)}`;
			if (!crops.has(key)) crops.set(key, { key, width: c.width, height: c.height, pixels: c.pixels });
			// Catalog x runs along the game's y and catalog z along its x. Exchanging them mirrors the model, so the winding turns too.
			for (const { corners: [a, b, d] } of members) out[flat ? "ground" : use(model.id, part.name ?? "")].push({ crop: key, corners: [a, d, b].map(({ position: p, normal: n, uv }) => [p[2], p[1], p[0], n[2], n[1], n[0], ...c.map(...uv)]) });
		}
	});
	if (RANGES.every(r => !out[r].length)) fail(`${model.id}: empty model`);
	return { id: model.id, sources: model.sources, crops: [...crops.values()], ranges: out };
}
/** Joins prepared models over one picture. */
export function assemble(prepared, extra = {}, limit = 4096) {
	for (const [state, id] of Object.entries(extra.states ?? {})) if (!prepared.some(m => m.id === id)) fail(`${state}: unknown model ${id}`);
	const crops = new Map();
	for (const model of prepared) for (const c of model.crops) if (!crops.has(c.key)) crops.set(c.key, c);
	// One white pixel lets shapes without a picture, such as wires, share the material.
	const plain = Uint8Array.of(255), whiteKey = `1x1:${sha256(plain)}`;
	if (!crops.has(whiteKey)) crops.set(whiteKey, { key: whiteKey, width: 1, height: 1, pixels: plain });
	const white = crops.get(whiteKey);
	const atlas = pack(crops.values(), limit), vertices = [], indices = [], header = [];
	for (const model of prepared) {
		const seen = new Map(), first_vertex = vertices.length, entry = { id: model.id, first_vertex };
		for (const range of RANGES) {
			const first_index = indices.length;
			for (const { crop: key, corners } of model.ranges[range]) for (const [x, y, z, nx, ny, nz, u, v] of corners) {
				const c = crops.get(key), record = [x, y, z, nx, ny, nz, (c.x + u) / atlas.width, (c.y + v) / atlas.height].map(Math.fround);
				if (!record.every(Number.isFinite)) fail(`${model.id}: invalid vertex`);
				const code = record.join();
				if (!seen.has(code)) { seen.set(code, vertices.length - first_vertex); vertices.push(record); }
				indices.push(seen.get(code));
			}
			entry[range] = { first_index, index_count: indices.length - first_index };
		}
		entry.vertex_count = vertices.length - first_vertex;
		if (entry.vertex_count > 65535) fail(`${model.id}: too many vertices`);
		const own = vertices.slice(first_vertex);
		entry.bounds = [Math.min, Math.max].map(f => [0, 1, 2].map(k => own.reduce((t, v) => f(t, v[k]), own[0][k])));
		if (model.sources) entry.sources = model.sources;
		header.push(entry);
	}
	// The pictures carry their own light, so normals stay out of the file.
	const payload = Buffer.alloc(vertices.length * 20 + Math.ceil(indices.length / 2) * 4 + atlas.bytes.length);
	let at = 0;
	for (const v of vertices) for (const k of [0, 1, 2, 6, 7]) at = payload.writeFloatLE(v[k], at);
	indices.forEach((index, i) => payload.writeUInt16LE(index, at + i * 2));
	payload.set(atlas.bytes, at + Math.ceil(indices.length / 2) * 4);
	const text = JSON.stringify({ schema: 2, vertex_count: vertices.length, index_count: indices.length, atlas: { width: atlas.width, height: atlas.height, white: [(white.x + .5) / atlas.width, (white.y + .5) / atlas.height] }, payload_bytes: payload.length, payload_fnv64: fnv64(payload), ...extra, models: header });
	const json = Buffer.from(text + " ".repeat((8 - Buffer.byteLength(text) % 8) % 8)), lead = Buffer.alloc(16);
	lead.write("W3DCAT01", "latin1"); lead.writeUInt32LE(json.length, 8);
	return { file: Buffer.concat([lead, json, payload]), header: JSON.parse(text), atlas, vertices, indices };
}
/** models: [{id, parts, image, sources}] in catalog axes. Returns the pack file and what a test needs to compare. */
export const compilePack = (models, palette) => assemble(models.map(m => prepareModel(m, palette)));

/** Every triangle must show the same palette colours as the catalog. Returns the number of compared points. */
export function comparePack(models, compiled, palette) {
	let points = 0;
	const { atlas, header, vertices, indices } = compiled;
	models.forEach((model, m) => {
		const entry = header.models[m], pixels = indexTexture(model.image, palette, model.id), { width, height } = model.image, wanted = new Map();
		const code = p => p.map(v => Math.fround(v)).join();
		// Order of triangles changes by region, so they are found by their corner positions.
		for (const part of model.parts) for (let i = 0; i < part.indices.length; i += 3) {
			const at = part.indices.slice(i, i + 3), key = at.map(k => code([part.positions[k][2], part.positions[k][1], part.positions[k][0]])).sort().join("|");
			if (!wanted.has(key)) wanted.set(key, []);
			wanted.get(key).push(at.map(k => ({ p: code([part.positions[k][2], part.positions[k][1], part.positions[k][0]]), n: code([part.normals[k][2], part.normals[k][1], part.normals[k][0]]), uv: part.uv0[k] })));
		}
		let left = [...wanted.values()].reduce((s, l) => s + l.length, 0);
		for (const range of RANGES.map(r => entry[r])) for (let i = range.first_index; i < range.first_index + range.index_count; i += 3) {
			const v = [0, 1, 2].map(k => vertices[entry.first_vertex + indices[i + k]]), key = v.map(r => r.slice(0, 3).join()).sort().join("|"), list = wanted.get(key) ?? fail(`${model.id}: unexpected triangle`);
			const edge = (a, b) => [0, 1, 2].map(k => b[k] - a[k]), e = edge(v[0], v[1]), f = edge(v[0], v[2]);
			const normal = (g, h) => [g[1] * h[2] - g[2] * h[1], g[2] * h[0] - g[0] * h[2], g[0] * h[1] - g[1] * h[0]], shown = normal(e, f);
			// Exchanged axes turn the catalog's side around.
			const faces = corners => { const [p, q, r] = corners.map(c => c.p.split(",").map(Number)), way = normal(edge(p, q), edge(p, r)); return shown.reduce((t, n, k) => t + n * way[k], 0) <= 0; };
			if (!list.some(faces)) fail(`${model.id}: triangle faces inwards`);
			const same = list.findIndex(corners => {
				if (!faces(corners)) return false;
				const order = v.map(r => corners.find(c => c.p === r.slice(0, 3).join() && c.n === r.slice(3, 6).join()));
				if (order.some(c => !c)) return false;
				for (let a = 0; a < 12; ++a) for (let b = 0; a + b < 12; ++b) {
					const w = [(a + 1 / 3) / 12, (b + 1 / 3) / 12]; w.push(1 - w[0] - w[1]);
					const mix = get => w.reduce((s, q, k) => s + q * get(k), 0), texel = (value, size) => Math.min(size - 1, Math.max(0, Math.floor(value)));
					const fu = mix(k => order[k].uv[0]) * width, fv = mix(k => order[k].uv[1]) * height;
					// A point on a pixel edge may round either way in both pictures.
					if (Math.abs(fu - Math.round(fu)) < 2e-3 || Math.abs(fv - Math.round(fv)) < 2e-3) continue;
					const before = pixels[texel(fv, height) * width + texel(fu, width)];
					const after = atlas.bytes[texel(mix(k => v[k][7]) * atlas.height, atlas.height) * atlas.width + texel(mix(k => v[k][6]) * atlas.width, atlas.width)];
					if (before !== after) return false;
					++points;
				}
				return true;
			});
			if (same < 0) fail(`${model.id}: colours differ from the catalog`);
			list.splice(same, 1); --left;
		}
		if (left) fail(`${model.id}: ${left} triangles are missing`);
	});
	return points;
}

const read = file => fs.readFileSync(path.join(root, file)), json = file => JSON.parse(read(file));
/** RGBA8 picture without the size limit of the catalog's own reader. */
export function readPicture(bytes) {
	const width = bytes.readUInt32BE(16), height = bytes.readUInt32BE(20), data = [];
	if (bytes.toString("latin1", 12, 16) !== "IHDR" || bytes[24] !== 8 || bytes[25] !== 6 || bytes[28]) fail("RGBA8 PNG expected");
	for (let at = 8; at < bytes.length;) {
		const n = bytes.readUInt32BE(at);
		if (bytes.toString("latin1", at + 4, at + 8) === "IDAT") data.push(bytes.subarray(at + 8, at + 8 + n));
		at += n + 12;
	}
	const raw = zlib.inflateSync(Buffer.concat(data)), stride = width * 4, rgba = Buffer.alloc(stride * height);
	if (raw.length !== (stride + 1) * height) fail("incomplete PNG");
	for (let y = 0; y < height; ++y) {
		const filter = raw[y * (stride + 1)], from = y * (stride + 1) + 1, to = y * stride;
		if (filter === 0) { raw.copy(rgba, to, from, from + stride); continue; }
		for (let x = 0; x < stride; ++x) {
			const a = x > 3 ? rgba[to + x - 4] : 0, b = y ? rgba[to + x - stride] : 0;
			let predicted = filter === 1 ? a : filter === 2 ? b : (a + b) >> 1;
			if (filter === 4) {
				const c = y && x > 3 ? rgba[to + x - stride - 4] : 0, p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
				predicted = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
			}
			rgba[to + x] = raw[from + x] + predicted;
		}
	}
	return { width, height, rgba };
}

/** Cuts one bridge picture, five tiles long, into two ramps and three middle tiles whose deck lies at height 0. */
function cutBridge(model) {
	const mix = (a, b, t) => a.map((v, i) => v + (b[i] - v) * t);
	const half = (polygon, inside) => polygon.flatMap((a, i) => {
		const b = polygon[(i + 1) % polygon.length], p = inside(a), q = inside(b), out = p >= 0 ? [a] : [];
		if (p * q < 0) out.push(mix(a, b, p / (p - q)));
		return out;
	});
	return ["ramp-up", "first", "middle", "last", "ramp-down"].map((name, tile) => {
		const ranges = Object.fromEntries(RANGES.map(range => [range, range === "ground" ? [] : model.ranges[range].flatMap(({ crop, corners }) => {
			const cut = half(half(corners, v => v[0] - tile), v => tile + 1 - v[0]).map(v => {
				const x = v[0] - tile, deck = tile === 0 ? LEVEL * x : tile === 4 ? LEVEL * (1 - x) : LEVEL;
				return [x, v[1] - deck, ...v.slice(2)];
			});
			const out = [];
			for (let i = 1; i + 1 < cut.length; ++i) {
				const e = [cut[i], cut[i + 1]].map(p => [0, 1, 2].map(k => p[k] - cut[0][k])), n = [e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]];
				if (Math.hypot(...n) > 1e-9) out.push({ crop, corners: [cut[0], cut[i], cut[i + 1]] });
			}
			return out;
		})]));
		return { ...model, id: `${model.id.split("/")[0]}/${name}`, ranges };
	});
}
function loadModel({ id, directory, file, palette }) {
	const model = json(path.join(directory, file)), texture = path.join(directory, path.dirname(file) !== "." && !model.texture_file.includes("/") ? path.dirname(file) : "", model.texture_file);
	return { id, parts: model.parts, image: readPicture(read(texture)), sources: [path.join(directory, file), texture].map(f => ({ file: f, sha256: sha256(read(f)) })) };
}
/** Reads, compares and prepares one listed model. */
export function convert(entry, palette) {
	const model = loadModel(entry), prepared = prepareModel(model, palette), single = assemble([prepared]), points = comparePack([model], single, palette);
	if (BRIDGE.test(entry.id)) return { points, prepared: cutBridge(prepared) };
	return { points, prepared: [prepared] };
}

const number = text => /^0x/i.test(text) ? parseInt(text, 16) : /^\d+$/.test(text) ? Number(text) : text;
const rows = file => [...read(file).toString().matchAll(/^\s*M\((.*)\),/gm)].map(m => m[1].split(",").map(v => number(v.trim())));
/** Every catalog model with the version the user chose, and which of them the game shows in each native state. */
export function listCatalog() {
	const active = path.relative(root, json(`${CATALOG}/active-proposals.json`).directory), comparisons = json(`${BLENDER}/index.json`).objects;
	const models = new Map(), byFile = new Map(), states = {}, skipped = [];
	const add = (id, directory, file) => {
		const source = path.join(directory, file);
		if (!byFile.has(source)) { byFile.set(source, id); models.set(id, { id, directory, file }); }
		return byFile.get(source);
	};
	const objects = fs.readdirSync(path.join(root, active, "objects")).map(f => f.slice(0, -5)).sort((a, b) => a.localeCompare(b, "en", { numeric: true }));
	const catalog = new Map(objects.map(id => [id, json(path.join(active, `objects/${id}.json`))]));
	const choice = id => { const file = `${CATALOG}/model-choices/${id}.json`; return fs.existsSync(path.join(root, file)) ? json(file).appearances : {}; };
	const variants = id => {
		const own = choice(id), chosen = new Map((comparisons[id] ?? []).filter(e => own[e.appearance]?.model === "blender").map(e => [e.variant ?? 0, e.file]));
		return (catalog.get(id).variants ?? []).map((v, i) => ({ ...v, model: chosen.has(i) ? add(`${id}/${i}`, BLENDER, chosen.get(i)) : v.file ? add(`${id}/${i}`, active, v.file) : null }));
	};
	for (const id of objects) {
		if (/^(house|industry|airport)-\d+$/.test(id)) continue; // Houses follow; whole industries and airports are only arrangements of their tiles.
		const list = variants(id);
		if (!list.length) { skipped.push(id); continue; }
		if (id.startsWith("engine-")) {
			const climates = [/mírné/i, /arktické/i, /subtropické/i, /hračkové/i];
			for (let climate = 0; climate < 4; ++climate) for (const loaded of [0, 1]) {
				const word = loaded ? /naložené/i : /prázdné/i, fits = v => climates[climate].test(v.label), any = v => !climates.some(c => c.test(v.label)), filled = v => word.test(v.label) || !/prázdné|naložené/i.test(v.label);
				const v = list.find(v => fits(v) && filled(v)) ?? list.find(v => any(v) && filled(v)) ?? list.find(filled) ?? list[0];
				states[`${id}/${climate}/${loaded}`] = v.model;
			}
		} else list.forEach((v, i) => { states[`${id}/${i}`] = v.model; });
	}
	// Industry tiles are paired by the native pictures of each building stage or animation step.
	const table = rows("src/table/industry_land.h").slice(0, 175 * 4), pictures = v => new Set((v.patches ?? []).map(p => p.source_sprite)), unmatched = [], recoloured = [];
	const flagged = read("src/table/industry_land.h").toString().split("\n").filter(l => /^\s*M\(.*\),/.test(l)).slice(0, 700).map(l => l.includes("PALETTE_MODIFIER_COLOUR"));
	if (table.length !== 700) fail("industry drawing table changed");
	for (let gfx = 0; gfx < 175; ++gfx) {
		const list = variants(`industry-tile-${gfx}`);
		for (let step = 0; step < 4; ++step) {
			const [ground, , building] = table[gfx * 4 + step];
			if (flagged[gfx * 4 + step]) recoloured.push(gfx * 4 + step);
			const wanted = [ground, building].filter(v => Number.isInteger(v) && v);
			const rated = list.map((v, i) => { const has = pictures(v); return { v, i, missing: wanted.filter(w => !has.has(w)).length, extra: has.size - wanted.filter(w => has.has(w)).length }; });
			// Building stages follow each other in the catalog; equal pictures are told apart by that order. Frames of a finished tile are chosen elsewhere.
			const built = step < 3 && list.some(v => /^(Základy|Holý podklad|Stavba)/.test(v.label)), order = r => built && !r.missing ? Math.abs(r.i - step - 1) : r.i;
			if (built) for (let k = rated.length; k--;) if (/^(Jiskra|Cyklus|Síto)/.test(rated[k].v.label)) rated.splice(k, 1);
			rated.sort((a, b) => a.missing - b.missing || a.extra - b.extra || order(a) - order(b));
			// A finished tile is the first catalog version whenever that one shows the same building.
			const best = step === 3 && rated.find(r => r.i === 0)?.missing === rated[0].missing ? rated.find(r => r.i === 0) : rated[0];
			if (best.missing) unmatched.push(`industry-tile-${gfx} step ${step}: ${wanted} ~ ${best.v.label}`);
			states[`industry/${gfx}/${step}`] = best.v.model;
		}
	}
	// Houses: four native versions, some of them only recoloured, and their building stages.
	const town = rows("src/table/town_land.h"), roots = new Map();
	if (town.length !== 110 * 16) fail("house drawing table changed");
	for (let id = 0; id < 110; ++id) {
		const files = comparisons[`house-${id}`] ?? fail(`house-${id} has no model`);
		if (roots.has(files[0].file)) continue; // Another tile of a larger building.
		roots.set(files[0].file, id);
		const own = choice(`house-${id}`), picture = v => town[id * 16 + v * 4 + 3][2];
		for (let version = 0; version < 4; ++version) {
			const entry = files.filter(e => picture(e.appearance) === picture(version)).at(-1) ?? files.filter(e => e.appearance <= version).at(-1);
			const exact = files.find(e => e.appearance === version) ?? entry;
			if (own[exact.appearance]?.model !== "blender") fail(`house-${id}: version ${version} is not chosen`);
			states[`house/${id}/${version}/3`] = add(`house-${id}/${exact.appearance}`, BLENDER, exact.file);
			const directory = path.join(active, `house-${id}`, exact.appearance ? `appearance-${exact.appearance}` : ""), native = json(path.join(directory, "manifest.json")).native;
			for (const stage of [0, 1]) states[`house/${id}/${version}/${stage}`] = add(`house-${id}/${exact.appearance}-stage-${stage}`, directory, native.find(n => n.state === stage).file);
		}
	}
	return { models: [...models.values()], states, skipped, unmatched, recoloured };
}

if (!isMainThread && workerData?.catalog) {
	const palette = paletteIndices(read("src/table/palettes.h").toString());
	parentPort.on("message", entry => {
		if (!entry) return parentPort.close();
		try { parentPort.postMessage({ entry, ...convert(entry, palette) }); } catch (e) { parentPort.postMessage({ entry, error: e.message }); }
	});
}
if (isMainThread && process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
	const args = process.argv.slice(2), check = args.includes("--check"), at = args.indexOf("--output"), only = args.includes("--only") ? new RegExp(args[args.indexOf("--only") + 1]) : /./;
	const output = path.resolve(root, at < 0 ? "assets/world3d/v2/catalog" : args[at + 1] ?? fail("--output needs a directory"));
	const list = listCatalog(), wanted = list.models.filter(m => only.test(m.id)), done = new Map(), errors = [];
	let next = 0, points = 0;
	await Promise.all(Array.from({ length: 6 }, () => new Promise((resolve, reject) => {
		const worker = new Worker(fileURLToPath(import.meta.url), { workerData: { catalog: true } }), feed = () => worker.postMessage(wanted[next++] ?? null);
		worker.on("message", r => { if (r.error) errors.push(r.error); else { points += r.points; done.set(r.entry.id, r.prepared); } feed(); });
		worker.on("error", reject); worker.on("exit", resolve); feed();
	})));
	if (errors.length) { console.error(errors.sort().join("\n")); process.exitCode = 1; }
	const prepared = wanted.flatMap(m => done.get(m.id) ?? []), sources = Object.fromEntries(prepared.map(m => [m.id, m.sources]));
	for (const m of prepared) delete m.sources;
	const known = new Set(prepared.map(m => m.id)), states = Object.fromEntries(Object.entries(list.states).filter(([, id]) => known.has(id))); // Bridges exist only as their pieces.
	const compiled = assemble(prepared, { states, recoloured: list.recoloured }), target = path.join(output, "catalog.pack");
	if (check) {
		if (!fs.readFileSync(target).equals(compiled.file)) fail(`${target} differs from the catalog`);
	} else if (!errors.length) {
		fs.mkdirSync(output, { recursive: true });
		fs.writeFileSync(target, compiled.file); fs.writeFileSync(path.join(output, "sources.json"), JSON.stringify(sources) + "\n");
	}
	console.log(JSON.stringify({ file: path.relative(root, target), bytes: compiled.file.length, sha256: sha256(compiled.file), atlas: [compiled.atlas.width, compiled.atlas.height], models: prepared.length, states: Object.keys(states).length, vertices: compiled.vertices.length, triangles: compiled.indices.length / 3, compared_points: points, failed: errors.length, skipped: list.skipped, unmatched: list.unmatched }, null, 1));
}
