import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, readFileSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {exportHouse} from './sprite-trace-export.mjs';

const output = mkdtempSync(fileURLToPath(new URL('../../build/v2/arctic-catalog-test-', import.meta.url)));
const manifest = id => exportHouse(id, path.join(output, `house-${id}`));
const model = (id, file) => JSON.parse(readFileSync(path.join(output, `house-${id}`, file), 'utf8'));

test('Arctic office variants share the tower proportions and retain their roof details', () => {
  const normal = manifest(54);
  const snow = manifest(55);
  assert.deepEqual(snow.native.map(state => state.source_sprite), [4443, 4444, 4576, 4576]);
  assert.equal(snow.trace.geometry_sprite, 4445);
  const tower = (id, state) => model(id, state.file).modules.find(part => part.kind === 'walls').bounds;
  const before = tower(54, normal.native[3]), after = tower(55, snow.native[3]);
  const dimensions = ([min, max]) => max.map((value, axis) => value - min[axis]);
  assert.deepEqual(dimensions(before), dimensions(after));
  assert.ok(after.flat().every((value, i) => Math.abs(value - before.flat()[i]) <= 1/64));
  const details = model(55, snow.native[3].file).modules;
  assert.equal(details.filter(part => part.kind.startsWith('terrace-vent-')).length, 3);
  assert.equal(details.filter(part => part.kind.startsWith('penthouse-vent-')).length, 2);
  assert.ok(snow.trace.silhouette_iou_snapped >= .95);
  assert.ok(snow.sources.every(source => source.source_file.startsWith('sprites/1/')));
  const roof = normal.texture_pages.find(page => page.surface === 'walls-0-0-top' && page.source_sprite === 4445);
  assert.equal(roof.hidden_by_solid, 1);
  assert.match(roof.borrowed_from, /^walls-.*-top$/);
  assert.equal(roof.from_drawing, false);
});

test('the Arctic cottage keeps the native frame and separate snow transition', () => {
  const snow = manifest(57);
  assert.deepEqual(snow.native.map(state => state.source_sprite), [4448, 4449, 4450, 4451]);
  assert.ok(snow.reference_sprites.some(reference => reference.id === 4457 && reference.climate === 1));
  const states = snow.native.map(state => model(57, state.file));
  assert.ok(states[1].parts[0].indices.length > 0);
  assert.deepEqual(states[2].parts[0].positions, states[3].parts[0].positions);
  assert.notEqual(states[2].material_source, states[3].material_source);
});

test('the two-wing offices and church retain textured rear walls', () => {
  const offices = manifest(58);
  const church = manifest(60);
  const rear = offices.texture_pages.find(page => page.surface === 'walls-0-0-z0-0' && page.source_sprite === 4461);
  const highRear = offices.texture_pages.find(page => page.surface === 'walls-0-0-z0-1' && page.source_sprite === 4461);
  assert.ok(rear?.borrowed_surfaces.includes('walls-1-0-z1'));
  assert.ok(highRear?.borrowed_surfaces.includes('walls-0-0-z1'));
  const churchFaces=church.texture_pages.filter(page=>page.source_sprite===4465);
  const churchRear=churchFaces.find(page=>page.surface==='walls-nave-x0');
  const donor=churchFaces.find(page=>page.surface==='walls-nave-x1');
  assert.equal(churchRear.borrowed_from,donor.surface);
  assert.ok(donor.from_drawing&&donor.coverage_from_drawing>0);
});
