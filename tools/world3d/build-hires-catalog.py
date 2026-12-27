#!/usr/bin/env python3
# This file is part of OpenTTD-3D, licensed under GNU GPL version 2.
"""Builds the 32-bit texture set of the game from the approved model catalog.

Usage: <python with numpy> tools/world3d/build-hires-catalog.py <catalog.pack> <output folder> [--jobs 8]
Blender brings such a Python: Blender.app/Contents/Resources/<version>/python/bin/python3.

catalog-hires.pack     the same models with the texture coordinates of the new pictures (format of catalog.pack)
catalog-hires-2x.tex   Ultra; without its largest step it is Medium
catalog-hires-15x.tex  High
A .tex file is "W3DTEX01", width, height, steps, 0 (u32), FNV-1a of the rest (u64), then BC3 blocks, each step half as large.
"""
import argparse
import json
import os
import struct
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hires_paint as paint  # noqa: E402

PARTS = ('body', 'ground', 'track', 'legs')
WIDTH = 16384
_pack = None


def gutter(h, w):
    """Whole tiles are seen from far away, where a small step of the texture mixes them with their neighbours."""
    return 24 if w >= 156 and h >= 100 else 2


def digest(data):
    """The same FNV-1a over 64-bit words as catalog_pack.cpp."""
    words = np.frombuffer(bytes(data) + b'\0' * (-len(data) % 8), '<u8').tolist()
    value = 14695981039346656037
    for word in words:
        value = (value ^ word) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return value


def draw(job):
    """Pictures of a few models; the bytes go to a file, their places come back."""
    global _pack
    source, folder, number, names = job
    if _pack is None:
        _pack = paint.Pack(source)
        paint.prepare(_pack)
    out, seen = [], {}
    with open(f'{folder}/{number}.charts', 'wb') as file:
        for name in names:
            parts = {}
            for part in PARTS:
                if not _pack.models[name][part]['index_count']:
                    continue
                T, charts = paint.charts(_pack, name, part)
                rows = []
                for ks, c, uv in charts:
                    key = (c.shape[0], c.shape[1], c.tobytes())
                    if key not in seen:
                        seen[key] = file.tell()
                        file.write(key[2])
                    rows.append((np.array(ks, np.int32), c.shape[0], c.shape[1], seen[key], uv.astype(np.float32)))
                parts[part] = (T[:, :, :3].astype(np.float32), rows)
            out.append((name, parts))
    return number, out


def bc3(rgba):
    """Blocks of 4x4 texels: rgba is n x 16 x 4 bytes."""
    n = len(rgba)
    out = np.zeros((n, 16), np.uint8)
    a = rgba[:, :, 3].astype(np.int32)
    hi, lo = a.max(1), a.min(1)
    steps = np.stack([hi, lo] + [((7 - i) * hi + i * lo) // 7 for i in range(1, 7)], 1)
    pick = np.abs(a[:, :, None] - steps[:, None]).argmin(2).astype(np.uint64)
    pick[hi == lo] = 0
    bits = (pick << (3 * np.arange(16, dtype=np.uint64))).sum(1).astype('<u8')
    out[:, 0], out[:, 1] = hi, lo
    out[:, 2:8] = bits.view(np.uint8).reshape(n, 8)[:, :6]
    c = rgba[:, :, :3].astype(np.float32)
    mean = c.mean(1, keepdims=True)
    d = c - mean
    cov = np.einsum('nij,nik->njk', d, d)
    axis = np.array([.45, .8, .39], np.float32)[None].repeat(n, 0)
    for _ in range(4):
        axis = np.einsum('njk,nk->nj', cov, axis)
        axis /= np.maximum(np.abs(axis).max(1, keepdims=True), 1e-6)
    axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-6)
    t = np.einsum('nij,nj->ni', d, axis)
    ends = [mean[:, 0] + axis * t.max(1, keepdims=True), mean[:, 0] + axis * t.min(1, keepdims=True)]
    for turn in range(2):
        q = [np.round(np.clip(e, 0, 255) * np.array([31, 63, 31]) / 255).astype(np.int32) for e in ends]
        code = [(e[:, 0] << 11) | (e[:, 1] << 5) | e[:, 2] for e in q]
        swap = code[0] < code[1]
        p = [(e * np.array([255 / 31, 255 / 63, 255 / 31])).astype(np.float32) for e in q]
        table = np.stack([p[0], p[1], (2 * p[0] + p[1]) / 3, (p[0] + 2 * p[1]) / 3], 1)
        index = ((c[:, :, None] - table[:, None]) ** 2).sum(3).argmin(2)
        if turn == 0:  # The best ends for the chosen steps.
            w = np.array([1, 0, 2 / 3, 1 / 3], np.float32)[index]
            aa, bb, ab = (w * w).sum(1), ((1 - w) ** 2).sum(1), (w * (1 - w)).sum(1)
            det = aa * bb - ab * ab
            x, y = np.einsum('ni,nij->nj', w, c), np.einsum('ni,nij->nj', 1 - w, c)
            good = det > 1e-3
            safe = np.where(good, det, 1)[:, None]
            ends = [np.where(good[:, None], (x * bb[:, None] - y * ab[:, None]) / safe, ends[0]), np.where(good[:, None], (y * aa[:, None] - x * ab[:, None]) / safe, ends[1])]
    index = np.where(swap[:, None], np.array([1, 0, 3, 2])[index], index)
    first, second = np.where(swap, code[1], code[0]), np.where(swap, code[0], code[1])
    index[first == second] = 0
    out[:, 8:10] = first.astype('<u2').view(np.uint8).reshape(n, 2)
    out[:, 10:12] = second.astype('<u2').view(np.uint8).reshape(n, 2)
    out[:, 12:16] = (index.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype('<u4').view(np.uint8).reshape(n, 4)
    return out


def shrink(a, by):
    """Mean of the light, not of the numbers."""
    f = np.square(a[..., :3].astype(np.float32))
    f = np.concatenate([f, a[..., 3:].astype(np.float32)], 2)
    h, w = f.shape[:2]
    if by == 2:
        f = f.reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
    else:  # Four texels become three.
        f = f.reshape(h // 4, 4, w, 4)
        f = np.stack([(3 * f[:, 0] + f[:, 1]) / 4, (f[:, 1] + f[:, 2]) / 2, (f[:, 2] + 3 * f[:, 3]) / 4], 1).reshape(h // 4 * 3, w, 4)
        f = f.reshape(-1, w // 4, 4, 4)
        f = np.stack([(3 * f[:, :, 0] + f[:, :, 1]) / 4, (f[:, :, 1] + f[:, :, 2]) / 2, (f[:, :, 2] + 3 * f[:, :, 3]) / 4], 2).reshape(-1, w // 4 * 3, 4)
    f[..., :3] = np.sqrt(f[..., :3])
    return np.round(f).astype(np.uint8)


def encode(job):
    """Blocks of all steps of one strip of the atlas."""
    path, height, y, tall, three = job
    a = np.array(np.memmap(path, np.uint8, 'r', shape=(height, WIDTH, 4))[y:y + tall])
    if three:
        a = shrink(a, 1)
    out = []
    while len(a) >= 4 and len(a) % 4 == 0:
        h, w = a.shape[:2]
        b = a.reshape(h // 4, 4, w // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4)
        out.append(np.concatenate([bc3(b[i:i + 65536]) for i in range(0, len(b), 65536)]).tobytes())
        a = shrink(a, 2) if h % 2 == 0 else a[:0]
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source')
    parser.add_argument('output')
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args()
    source = paint.Pack(args.source)
    names = list(source.models)
    out = Path(args.output)
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as folder, ProcessPoolExecutor(args.jobs) as pool:
        jobs = [(args.source, folder, n, names[n::64]) for n in range(64)]
        done, unique = {}, {}
        for number, models in pool.map(draw, jobs):
            data = np.memmap(f'{folder}/{number}.charts', np.uint8, 'r')
            for name, parts in models:
                for part, (corners, rows) in parts.items():
                    for i, (ks, h, w, at, uv) in enumerate(rows):
                        key = (h, w, data[at:at + h * w * 4].tobytes())
                        unique.setdefault(key, len(unique))
                        rows[i] = (ks, unique[key], uv)
                done[name] = parts
        charts = list(unique)
        charts.append((8, 8, b'\xff' * 256))  # White, for shapes coloured by their corners.
        order = sorted(range(len(charts)), key=lambda i: (-charts[i][0] - 2 * gutter(*charts[i][:2]), -charts[i][1]))
        place = np.zeros((len(charts), 2), np.int64)
        x = y = row = 0
        for i in order:
            g = gutter(*charts[i][:2])
            h, w = ((n + 2 * g + 3) // 4 * 4 for n in charts[i][:2])
            if x + w > WIDTH:
                x, y, row = 0, y + row, 0
            place[i] = x + g, y + g
            x, row = x + w, max(row, h)
        height = (y + row + 511) // 512 * 512
        print(f'{len(charts)} pictures, atlas {WIDTH} x {height}', flush=True)
        if height > 16384:
            raise SystemExit('the atlas is higher than a graphics card takes')
        path = f'{folder}/atlas'
        atlas = np.memmap(path, np.uint8, 'w+', shape=(height, WIDTH, 4))
        for i, (h, w, data) in enumerate(charts):
            x, y = place[i]
            g = gutter(h, w)
            b, r = g + (-h - 2 * g) % 4, g + (-w - 2 * g) % 4
            atlas[y - g:y + h + b, x - g:x + w + r] = np.pad(np.frombuffer(data, np.uint8).reshape(h, w, 4), ((g, b), (g, r), (0, 0)), mode='edge')
        atlas.flush()
        for file, three, width in (('catalog-hires-2x.tex', False, WIDTH), ('catalog-hires-15x.tex', True, WIDTH * 3 // 4)):
            strips = list(pool.map(encode, [(path, height, y, 512, three) for y in range(0, height, 512)]))
            steps = 6
            body = b''.join(strip[step] for step in range(steps) for strip in strips)
            head = struct.pack('<8s4IQ', b'W3DTEX01', width, height * width // WIDTH, steps, 0, digest(body))
            (out / file).write_bytes(head + body)
            print(file, len(body) >> 20, 'MiB', flush=True)

        vertices, indices, models = [], [], []
        first = 0
        count = 0
        for name in names:
            keys, order, row = {}, [], {'id': name, 'first_vertex': first}
            for part in PARTS:
                q = {'first_index': count, 'index_count': 0}
                if part in done[name]:
                    corners, rows = done[name][part]
                    where = np.zeros((len(corners), 3, 2))
                    for ks, i, uv in rows:
                        where[ks] = (uv + place[i]) / (WIDTH, height)
                    full = np.concatenate([corners, where.astype(np.float32)], 2).reshape(-1, 5)
                    ix = np.array([keys.setdefault(v.tobytes(), len(keys)) for v in full])
                    if len(keys) > 65535:
                        raise SystemExit(name + ' has too many corners')
                    indices.append(ix.astype('<u2'))
                    q['index_count'] = len(ix)
                    count += len(ix)
                row[part] = q
            row['vertex_count'] = len(keys)
            vertices.append(b''.join(keys))
            first += len(keys)
            models.append(row)
        body = b''.join(vertices) + np.concatenate(indices).tobytes() + b'\0' * (count % 2 * 2) + b'\1' * 16
        white = (place[-1] + 4) / (WIDTH, height)
        header = {'schema': 2, 'vertex_count': first, 'index_count': count, 'atlas': {'width': 4, 'height': 4, 'white': [float(v) for v in white]},
                  'payload_bytes': len(body), 'payload_fnv64': f'{digest(body):016x}', 'models': models, 'states': source.json['states'], 'recoloured': source.json['recoloured'], 'source_fnv64': source.json['payload_fnv64']}
        header = json.dumps(header, separators=(',', ':')).encode()
        header += b' ' * (-len(header) % 4)
        (out / 'catalog-hires.pack').write_bytes(b'W3DCAT01' + struct.pack('<II', len(header), 0) + header + body)
        print('catalog-hires.pack', first, 'corners', len(body) >> 20, 'MiB')


if __name__ == '__main__':
    main()
