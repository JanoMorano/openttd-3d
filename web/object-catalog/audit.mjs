import { readFile, realpath } from 'node:fs/promises';
import path from 'node:path';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';

const root=await realpath(process.argv[2]);
const repo=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'../..');
const read=async file=>JSON.parse(await readFile(file,'utf8'));
const {rows,report}=await read(path.join(root,'catalog.json'));
const sprites=await read(path.join(root,'sprites.json'));
const engines=await read(path.join(root,'engines.json'));
const airports=await read(path.join(root,'airports.json'));
const coverage=await read(path.join(repo,'assets/world3d/v2/structures/industry-coverage.json'));
const byID=new Map(rows.map(row=>[row.id,row]));
assert.equal(byID.size,rows.length,'Unique object IDs');
assert.equal(report.rows,rows.length);
assert.deepEqual(report.categories,Array.from({length:9},(_,c)=>rows.filter(r=>r.category===c).length));
function inventory(prefix,ids){for(const id of ids)assert.ok(byID.has(`${prefix}-${id}`),`Missing authoritative ID ${prefix}-${id}`);}
inventory('house',Array.from({length:110},(_,i)=>i));
inventory('industry',coverage.types.map(t=>t.id));
inventory('industry-tile',Array.from({length:coverage.native_tile_gfx},(_,i)=>i));
inventory('engine',engines.map(e=>e.id));
inventory('tree',Array.from({length:41},(_,i)=>i));
inventory('airport',airports.map(a=>a.id));
inventory('airport-tile',Array.from({length:74},(_,i)=>i));
inventory('bridge',Array.from({length:13},(_,i)=>i));
inventory('effect',Array.from({length:12},(_,i)=>i));
inventory('disaster',Array.from({length:15},(_,i)=>i));
assert.equal(coverage.native_types,37);assert.equal(engines.length,256);
for(const row of rows){assert.ok(row.category>=0&&row.category<9);assert.equal(row.missing_sprites.length,0,`${row.id} missing source sprite`);assert.notEqual(row.source_status,'unmapped',`${row.id} source mapping`);assert.notEqual(row.status,'unexported',`${row.id} pending export`);if(row.status==='absent')assert.equal(row.variants.length,0);else assert.ok(row.variants.length,`${row.id} no model variants`);}
assert.equal(report.absent,28);
assert.equal(byID.get('aqueduct').status,'absent');
assert.deepEqual(rows.filter(r=>r.source_status==='none').map(r=>r.id).sort(),['road-0-0','road-1-0','scenery-fence_sprites-6']);

let meshCount=0,vertices=0,instances=0,emptyStates=0;
const files=new Set(rows.flatMap(r=>r.variants.map(v=>v.file)));
for(const name of files){
  const file=await realpath(path.resolve(root,name));assert.ok(file.startsWith(root+path.sep));
  const mesh=await read(file);assert.ok(Array.isArray(mesh.parts));if(!mesh.parts.length){emptyStates++;assert.ok(['meshes/industry-tile-24.json','meshes/industry-tile-25.json','meshes/road-0-0.json','meshes/road-1-0.json'].includes(name),`Unexpected empty geometry: ${name}`);}
  for(const p of mesh.parts){
    assert.ok(p.positions.length>=3,name);assert.equal(p.positions.length,p.normals.length,name);assert.equal(p.positions.length,p.colours.length,name);assert.equal(p.positions.length,p.uv0.length,name);
    for(const list of [p.positions,p.normals,p.colours,p.uv0])for(const v of list)assert.ok(v.every(Number.isFinite),name);
    assert.ok(p.indices.length>=3&&p.indices.length%3===0,name);assert.ok(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length),name);
    if(p.instance){assert.equal(p.instance.length,12);assert.ok(p.instance.every(Number.isFinite));const m=p.instance;const det=m[0]*(m[5]*m[10]-m[6]*m[9])-m[1]*(m[4]*m[10]-m[6]*m[8])+m[2]*(m[4]*m[9]-m[5]*m[8]);assert.ok(Math.abs(det)>1e-12,name);instances++;}
    if(p.tint){assert.equal(p.tint.length,4);assert.ok(p.tint.every(Number.isFinite));}
    vertices+=p.positions.length;
  }
  meshCount++;
}
let pngCount=0;
const origins={};
for(let start=0;start<sprites.length;start+=64)await Promise.all(sprites.slice(start,start+64).map(async s=>{
  assert.equal(s.file,`sprites/${s.climate}/${s.id}.png`);assert.ok(s.climate>=0&&s.climate<4);
  const bytes=await readFile(path.join(root,s.file));assert.equal(bytes.subarray(0,8).toString('hex'),'89504e470d0a1a0a');assert.equal(bytes.readUInt32BE(16),s.width);assert.equal(bytes.readUInt32BE(20),s.height);assert.equal(bytes[25],6,'RGBA PNG');
  origins[s.origin]=(origins[s.origin]||0)+1;pngCount++;
}));
console.log(JSON.stringify({status:'PASS',rows:rows.length,categories:report.categories,mesh_files:meshCount,vertices,instances,empty_states:emptyStates,png_files:pngCount,origins,absent_models:report.absent,source_unmapped:0,export_pending:0},null,2));
