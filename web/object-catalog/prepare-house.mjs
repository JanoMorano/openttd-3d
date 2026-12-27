import { readFile, writeFile, access } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const output = path.resolve(process.argv[2]);
const resources = path.resolve(process.argv[3]);
const read = async p => JSON.parse(await readFile(p, 'utf8'));
const lock = await read(path.join(repo, 'tools/world3d/opengfx-8.0.lock.json'));
const pin = lock.files.find(p => p.path === 'ogfx1_base.grf');
const bytes = await readFile(path.join(resources, 'baseset', pin.path));
const hash = createHash('sha256').update(bytes).digest('hex');
assert.equal(bytes.length, pin.bytes); assert.equal(hash, pin.sha256);
const sprites = await read(path.join(output, 'sprites.json'));
assert.deepEqual(sprites.map(s => s.id), [1421,1422,1423,1425]);
for (const sprite of sprites) await access(path.join(output, sprite.file));
const models = await read(path.join(output, 'models.json'));
assert.equal(Object.keys(models).length, 4);
for (const file of Object.values(models)) {
  const model = await read(path.join(output, file)); assert.ok(model.parts.length);
  for (const part of model.parts) {
    assert.equal(part.positions.length, part.normals.length); assert.equal(part.positions.length, part.colours.length);
    assert.equal(part.indices.length % 3, 0);
    assert.ok(part.positions.flat().every(Number.isFinite));
    assert.ok(part.indices.every(i => Number.isInteger(i) && i >= 0 && i < part.positions.length));
  }
}
const provenance = { version: lock.version, base_sha256: hash, descriptor_version: lock.descriptor_version, scope: 'Ověřen hash připnutého balíku r13. Native export ID 0; dokončené varianty 0–3. Vizuální schválení uživatelem čeká.', license: 'GPL-2.0', source: 'tools/world3d/opengfx-8.0.lock.json' };
await writeFile(path.join(output, 'provenance.json'), JSON.stringify(provenance, null, 2) + '\n', { flag: 'wx' });
console.log('PASS: pinned OpenGFX hash, 4 sprite files, 4 finite indexed production meshes.');
