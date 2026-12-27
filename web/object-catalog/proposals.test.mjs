import test from 'node:test';
import assert from 'node:assert/strict';
import {buildDraft} from './proposal-geometry.mjs';
import {compileProposals} from './compile-proposals.mjs';
import {readFile,writeFile,mkdir,symlink} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
test('automatic draft preserves solid geometry/instances and binds actual source UV patches',()=>{
  const p={positions:[[0,0,0],[1,0,0],[1,1,0],[0,1,0]],normals:Array(4).fill([0,0,1]),colours:Array(4).fill([.3,.2,.1,1]),uv0:Array(4).fill([0,0]),indices:[0,1,2,0,2,3],instance:[1,0,0,2,0,1,0,3,0,0,1,4]};
  const image={width:4,height:4,rgba:Buffer.from(Array.from({length:16},(_,i)=>[80+i,60+i,40+i,255]).flat()),source_sprite:1,source_file:'sprites/0/1.png',sha256:'fixture'};
  const before=JSON.stringify(p),d=buildDraft({parts:[p]},[image]);
  assert(d,'Missing per-object draft');assert.deepEqual(d.model.parts[0].indices.map(i=>d.model.parts[0].positions[i]),p.indices.map(i=>p.positions[i]));assert.deepEqual(d.model.parts[0].instance,p.instance);assert.equal(JSON.stringify(p),before,'Input was mutated');
  assert(d.model.parts[0].colours.every(c=>c.every(v=>v===1)));assert(d.model.parts[0].uv0.every(u=>u.every(v=>v>0&&v<1)));assert(new Set(d.model.parts[0].uv0.map(u=>u.join(','))).size>=3,'UV patch must have area');
  assert(d.patches.length>0);assert.equal(d.patches[0].source_sprite,1);assert(d.atlas.rgba.some(v=>v!==0));assert.deepEqual(d,buildDraft({parts:[p]},[image]),'Non-deterministic draft');
});
test('no opaque source data stays explicitly unmapped',()=>{
  const model={parts:[]},d=buildDraft(model,[]);assert.equal(d.status,'needs-uv');assert.equal(d.atlas,null);assert.deepEqual(d.model,model);
});
test('batch covers buildings, a whole factory, trees, proxy, empty and absent without fake models',async()=>{
  const root=fileURLToPath(new URL('../../',import.meta.url)),input=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10'),base=path.join(root,'build/v2/test-output/proposals-evidence/test-'+Date.now());await mkdir(base,{recursive:true});
  const catalog=JSON.parse(await readFile(path.join(input,'catalog.json'))),fixture=path.join(base,'input');await mkdir(fixture);
  catalog.rows=['house-13','industry-0','tree-0','aqueduct','effect-0'].map(id=>catalog.rows.find(r=>r.id===id)).concat(['proxy','empty'].map(status=>catalog.rows.find(r=>r.status===status)));
  // Every row but the effect takes a name the registry of finished models does not have, so finishing a model never changes this test.
  const names=['fixture-house','fixture-industry','fixture-tree','fixture-absent',null,'fixture-proxy','fixture-empty'];
  catalog.rows=catalog.rows.map((row,i)=>names[i]?{...row,id:names[i]}:row);
  await writeFile(path.join(fixture,'catalog.json'),JSON.stringify(catalog));for(const dir of ['meshes','sprites'])await symlink(path.join(input,dir),path.join(fixture,dir));
  const out=path.join(base,'a'),index=await compileProposals(fixture,out,{house0:false});assert.equal(index.rows.length,7);assert.deepEqual(index.report,{'automatic-uv':3,'authored-object':1,proxy:1,empty:1,absent:1});
  for(const row of index.rows){const e=JSON.parse(await readFile(path.join(out,row.file)));assert.equal(e.approved,false);if(['automatic-uv','authored-object'].includes(e.status)){assert(e.variants.length);for(const v of e.variants){const m=JSON.parse(await readFile(path.join(out,v.file)));assert(m.parts.length);assert(v.patches.length);assert(v.texture_file);for(const p of m.parts){assert(p.positions.flat().every(Number.isFinite));assert(p.uv0.every(uv=>uv.every(n=>n>0&&n<1)));assert(p.indices.every(i=>i>=0&&i<p.positions.length));}}}else assert.equal(e.variants.length,0);}
  const out2=path.join(base,'b');await compileProposals(fixture,out2,{house0:false});assert.equal(JSON.parse(await readFile(path.join(base,'active-proposals.json'))).directory,out2);assert.equal(JSON.parse(await readFile(path.join(out2,'notices.json'))).license,'GPL-2.0-only');for(const file of ['index.json',...index.rows.map(r=>r.file)])assert.equal(createHash('sha256').update(await readFile(path.join(out,file))).digest('hex'),createHash('sha256').update(await readFile(path.join(out2,file))).digest('hex'));
  await assert.rejects(compileProposals(fixture,out,{house0:false}),{code:'EEXIST'});console.log('Evidence:',base);
});
