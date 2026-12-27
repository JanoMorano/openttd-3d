import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, readFileSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {exportHouse} from './sprite-trace-export.mjs';
import {decodePNG} from './png-rgba.mjs';
import {ALTERNATE_HOUSE_TRACES,TRACES,build,maskOf,surfaceAt} from './sprite-trace.mjs';

const output = mkdtempSync(fileURLToPath(new URL('../../build/v2/tropical-catalog-test-', import.meta.url)));
const manifest = id => exportHouse(id, path.join(output, `house-${id}`));
const model = (id, file) => JSON.parse(readFileSync(path.join(output, `house-${id}`, file), 'utf8'));

test('House-64/65 borrow complete rear wall and gable textures from their own sprite', () => {
  for(const [id,sprite] of [[64,4470],[65,4582]]){
    const proposed=manifest(id),pages=proposed.texture_pages;
    const page=name=>pages.find(p=>p.surface===name&&p.source_sprite===sprite);
    assert.equal(page('walls-shop-x0').borrowed_from,'walls-shop-x1');
    assert.equal(page('roof-shop-end-x0').borrowed_from,'roof-shop-end-x1');
    assert.equal(page('roof-shop-roof-z0').borrowed_from,'roof-shop-roof-z1');
    assert.equal(page('terrace-z0').borrowed_from,'walls-shop-z1','Rear facade needs a full row of real window bays');
    assert(page('terrace-x1').coverage_from_drawing>=.99,'the donor wall retains source coverage');
    const atlas=decodePNG(readFileSync(path.join(output,`house-${id}`,proposed.atlas.file)));
    const [left,top,width,height]=page('terrace-top').atlas_rect;
    const texel=proposed.scale;
    for(let y=0;y<height;y+=texel)for(let x=0;x<width;x+=texel){
      const at=((top+y)*atlas.width+left+x)*4,[r,g,b,a]=atlas.rgba.subarray(at,at+4);
      assert(a===255&&Math.max(r,g,b)-Math.min(r,g,b)<=16&&Math.min(r,g,b)>=(id===64?80:130),
        'The flat roof contains pixels from the neighboring pitched roof');
    }
  }
});

test('House-70/71 low wing keeps the straight raised roof against the brick wall', () => {
  for(const id of [70,71]){
    const m=manifest(id),roof=TRACES[id].parts(m.trace.geometry).find(part=>part.name==='roof-stone-wing');
    assert.equal(roof.kind,'frustum');
    assert.equal(roof.X0,roof.x0,'the raised roof meets the brick wall');
    assert.equal(roof.Z0,roof.z0);
    assert.equal(roof.Z1,roof.z1);
    assert.ok(m.trace.silhouette_iou_snapped>=.98);
    assert.equal(m.native[1].source_sprite,4478);
  }
});

test('House-85 has separated blue balcony groups on four equally spaced floors', () => {
  const m=manifest(85),parts=TRACES[85].parts(m.trace.geometry);
  const balconies=parts.filter(part=>part.name.startsWith('balcony-'));
  const corners=balconies.filter(part=>part.name.startsWith('balcony-corner-'));
  assert.equal(balconies.length,16);
  assert.equal(corners.length,4);
  assert.ok(corners.every(part=>part.heights[0][0]===null));
  assert.deepEqual(corners.slice(1).map((part,i)=>part.y0-corners[i].y0),[9,9,9]);
  const frame=model(85,m.native[1].file);
  assert.ok(!frame.modules.some(part=>part.kind.startsWith('balcony-')));
});

test('House-83 rear wall uses the complete windowed wall beside its portico', () => {
  const pages=manifest(83).texture_pages;
  const page=surface=>pages.find(p=>p.surface===surface&&p.source_sprite===4604);
  assert.ok(page('walls-z1').hidden_by_solid>.7);
  assert.equal(page('walls-z0').borrowed_from,'walls-x1');
  assert.equal(page('walls-x1').coverage_from_drawing,1);
});

test('House-81 roof returns use the opposite pitch of the same roof', () => {
  const pages=manifest(81).texture_pages;
  for(const [surface,donor] of [['roof-main-roof-x0','roof-main-roof-x1'],['roof-wing-roof-z0','roof-wing-roof-z1']]){
    const page=pages.find(p=>p.surface===surface);
    assert.equal(page.source_sprite,4597);
    assert.equal(page.borrowed_from,donor);
  }
});

test('House-81 B gives the three roofs of sprite 4598 separate volumes', () => {
  const trace=ALTERNATE_HOUSE_TRACES[81][1],parts=trace.parts(trace.read());
  const roofs=parts.filter(p=>p.kind==='gable');
  assert.equal(roofs.length,3);
  assert.ok(roofs.every(p=>p.ridge>p.eaves));
  for(const [i,a] of roofs.entries())for(const b of roofs.slice(i+1)){
    assert.ok(a.x1<=b.x0||b.x1<=a.x0||a.z1<=b.z0||b.z1<=a.z0,'Roof footprints overlap');
  }
  const quads=build(parts);
  const hits=[[-15.5,10.5],[2.5,13.5],[18.5,9.5]].map(p=>surfaceAt(p,quads)?.quad);
  assert.ok(hits.every(q=>q?.kind.includes('-roof-')));
  assert.equal(new Set(hits.map(q=>q.part)).size,3);
});

test('House-81 C and D have a spatial slope on the low wing', () => {
  for(const slot of [2,3]){
    const trace=ALTERNATE_HOUSE_TRACES[81][slot];
    const roof=build(trace.parts(trace.read())).find(q=>q.kind==='low-wing-top');
    assert.ok(roof&&roof.normal[1]>0);
    assert.ok(roof.normal[0]>.2,'The tiled roof descends along the x axis');
  }
});

test('House-90 preserves a single full-width window grid and an open courtyard', () => {
  const m=manifest(90),g=m.trace.geometry;
  const facade=m.texture_pages.find(page=>page.surface==='tower-band-0-3');
  assert.ok(facade?.from_drawing&&facade.coverage_from_drawing>.68,'the grid comes from the wide source facade');
  assert.ok(m.trace.silhouette_iou_snapped>=.965);
  const faces=build(TRACES[90].parts(g));
  const front=faces.find(face=>face.kind==='tower-band-0-3');
  assert.equal(new Set(front.corners.map(([x,,z])=>x+z)).size,1);
  const podiumRoof=faces.filter(face=>face.part==='podium'&&face.normal[1]>.99);
  const covered=(x,z)=>podiumRoof.some(({corners})=>{
    const xs=corners.map(p=>p[0]),zs=corners.map(p=>p[2]);
    return x>Math.min(...xs)&&x<Math.max(...xs)&&z>Math.min(...zs)&&z<Math.max(...zs);
  });
  assert.ok(covered(g.x1-6,g.z1-1)&&!covered(g.x1-2,g.z1-1));
});

test('both rows of a two-tile tower keep their native IDs and render the same complete building', () => {
  const left = manifest(87), right = manifest(88);
  assert.deepEqual(left.native.map(n => n.source_sprite), [4614, 4616, 4616, 4618]);
  assert.deepEqual(right.native.map(n => n.source_sprite), [4615, 4617, 4617, 4619]);
  assert.deepEqual(left.native[3].tile_sprites, right.native[3].tile_sprites);
  assert.deepEqual(left.trace.tiles, [{id:87,x:0,z:0}, {id:88,x:0,z:16}]);
  const finish = model(87, left.native[3].file);
  assert.deepEqual(finish.parts, model(88, right.native[3].file).parts);
  assert.equal(finish.preview_bounds[1][2], 2);
  assert.equal(finish.parts[1].indices.length, 12);
  assert.ok(left.trace.silhouette_iou_snapped >= .95);
  assert.ok(left.native[1].traced_state.silhouette_iou_open_scaffold >= .95);
  for (const id of [4618, 4619]) {
    assert.ok(left.sources.some(source => source.source_sprite === id));
    assert.ok(left.texture_pages.some(page => page.source_sprites?.includes(id)));
  }
});

test('the native transparent Arctic sprite keeps its ID without creating a building', () => {
  const m = manifest(72);
  assert.equal(m.native[0].source_sprite, 4481);
  assert.equal(m.native[0].traced_state.acceptance, 'SOURCE_EMPTY');
  assert.equal(decodePNG(readFileSync(path.join(output, 'house-72', m.atlas.file))).width, m.atlas.width);
  assert.equal(model(72, m.native[0].file).parts[0].indices.length, 0);
  assert.ok(model(72, m.native[1].file).parts[0].indices.length > 0);
  const scaffold = m.native[1].traced_state;
  assert.ok(scaffold.scaffold_beams > 0);
  assert.ok(scaffold.scaffold_braces > 0);
  assert.ok(scaffold.silhouette_iou_open_scaffold >= .95);
});

test('both rotated Arctic offices keep the two open entrance bays in their source projection', () => {
  for(const id of [72,73]){
    const m=manifest(id),[left,top]=m.trace.sprite_offset;
    const [,,width,height]=m.sources.find(source=>source.source_sprite===m.native[3].source_sprite).source_rect;
    const frame={left,top,width,height};
    const mask=maskOf(build(TRACES[id].parts(m.trace.geometry)),frame);
    for(const [x,y] of [[5,77],[6,77],[7,77],[8,77],[19,80],[20,80],[21,80],[22,80]]){
      assert.equal(mask[y*frame.width+x],0,'native entrance opening '+id+' at '+x+','+y);
    }
    assert.ok(m.trace.silhouette_iou_snapped>=.99);
    assert.equal(m.native[1].source_sprite,4482);
    assert.ok(m.native[1].traced_state.silhouette_iou_open_scaffold>=.98);
  }
});

test('the paired hotel has long and transverse roofs and an open construction frame', () => {
  const m = manifest(66);
  assert.ok(m.trace.silhouette_iou_snapped >= .95);
  assert.ok(m.native[1].traced_state.silhouette_iou_open_scaffold >= .95);
  const kinds = model(66, m.native[3].file).modules.map(module => module.kind);
  for(const name of ['roof-west','roof-west-cross','roof-east','roof-east-cross'])assert.ok(kinds.includes(name),name);
});

test('the cottage fence keeps the source gaps and the open roof has its own outline', () => {
  const m = manifest(80);
  assert.ok(m.trace.silhouette_iou_snapped >= .95);
  assert.ok(m.native[1].traced_state.silhouette_iou_snapped >= .95);
  const kinds = model(80, m.native[3].file).modules.map(module => module.kind);
  assert.ok(kinds.includes('fence-post-0') && !kinds.includes('fence-post-1'));
  assert.ok(kinds.includes('fence-post-33') && !kinds.includes('fence-post-34'));
});

test('a native Tropical plot can use the foreground sprite as ground without duplicating a building', () => {
  const m = manifest(89), state = m.native[0], finish = m.native[3];
  assert.equal(state.traced_state.acceptance, 'SOURCE_GROUND_ONLY');
  assert.equal(state.source_sprite, 4620);
  assert.equal(state.ground_sprite, 3924);
  assert.equal(model(89, state.file).parts[0].indices.length, 0);
  assert.ok(model(89, state.file).parts[1].source_pixels.every(([id]) => id === 4620));
  assert.ok(model(89, finish.file).parts[1].source_pixels.every(([id]) => id === 4622));
  assert.equal(m.trace.silhouette_excludes_ground, true);
});
