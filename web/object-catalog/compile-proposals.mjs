import {readFile,writeFile,mkdir,statfs,copyFile,realpath,rename} from 'node:fs/promises';
import {constants} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash} from 'node:crypto';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {buildDraft} from './proposal-geometry.mjs';
import {compileHouse0} from './compile-house-0.mjs';
import {compileHouse1} from './compile-house-1.mjs';
import {compileAuthoredHouse} from './compile-authored-house.mjs';
import {assertCatalogEditable} from './catalog-approvals.mjs';
import {compileMapObject} from './compile-map-object.mjs';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url)),hash=b=>createHash('sha256').update(b).digest('hex');
export async function compileProposals(input,output,{house0=true,progress=()=>{}}={}){
  input=await realpath(input);output=path.resolve(output);assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep))&&!output.startsWith(input+path.sep),'Use a new project build directory outside the original export');
  await assertCatalogEditable(path.dirname(input));
  const disk=await statfs(path.join(root,'build'));assert(disk.bavail*disk.bsize>10*1024**3,'Keep at least 10 GiB free');
  const bytes=await readFile(path.join(input,'catalog.json')),catalog=JSON.parse(bytes),lock=JSON.parse(await readFile(path.join(root,'tools/world3d/opengfx-8.0.lock.json')));
  for(const pin of lock.files.filter(f=>f.path.endsWith('.grf')))assert.equal(hash(await readFile(path.join(root,lock.source_directory,pin.path))),pin.sha256,'Pinned GRF '+pin.path);
  await mkdir(output);for(const dir of ['objects','meshes','atlases'])await mkdir(path.join(output,dir));
  if(house0&&catalog.rows.some(r=>r.id==='house-0'))await compileHouse0(input,path.join(output,'house-0'));
  if(catalog.rows.some(r=>r.id==='house-1'))await compileHouse1(input,path.join(output,'house-1'));
  const authoredRecipes=JSON.parse(await readFile(new URL('./authored-house-sources.json',import.meta.url))),authoredIds=Object.keys(authoredRecipes).map(Number).filter(id=>authoredRecipes[id].catalog_ready!==false);
  for(const id of authoredIds)if(catalog.rows.some(r=>r.id==='house-'+id))await compileAuthoredHouse(input,path.join(output,'house-'+id),id);
  const report={},rows=[],cache=new Map();let number=0;
  for(const row of catalog.rows){
    assert(/^[a-zA-Z0-9_-]+$/.test(row.id),'Unsafe catalog ID');
    const entry=Object.hasOwn(MAP_OBJECT_TRACES,row.id)?await compileMapObject(input,output,row,lock):
      {...row,source_status:row.source_status,status:(row.id==='house-0'&&house0)||row.id==='house-1'||authoredIds.some(id=>row.id==='house-'+id)?'authored':row.status==='geometry'?'automatic-uv':row.status,variants:[],scope:'Automatic UV/material proposal on existing 3D geometry; no authored reconstruction or inferred construction stages; static RGBA, no palette animation.',approved:false};
    if(entry.status==='automatic-uv'){
      const images=[];
      for(const s of row.sprites){
        assert(/^sprites\/[0-3]\/\d+\.png$/.test(s.file));assert(lock.files.some(f=>f.path===s.origin),'Unknown source origin');
        if(!cache.has(s.file)){const b=await readFile(path.join(input,s.file)),image=decodePNG(b);assert.equal(image.width,s.width);assert.equal(image.height,s.height);cache.set(s.file,{...image,source_sprite:s.id,source_file:s.file,sha256:hash(b)});if(cache.size>256)cache.delete(cache.keys().next().value);}
        images.push(cache.get(s.file));
      }
      for(const [i,variant] of row.variants.entries()){
        assert(/^meshes\/[a-zA-Z0-9_.-]+\.json$/.test(variant.file));const source=JSON.parse(await readFile(path.join(input,variant.file)));
        const draft=buildDraft(source,images),file='meshes/'+row.id+'-'+i+'.json',atlas='atlases/'+row.id+'-'+i+'.png';
        if(draft.atlas){draft.model.texture_file=atlas;await writeFile(path.join(output,atlas),encodePNG(draft.atlas),{flag:'wx'});}else entry.status='needs-uv';
        await writeFile(path.join(output,file),JSON.stringify(draft.model)+'\n',{flag:'wx'});entry.variants.push({label:variant.label,file,texture_file:draft.atlas?atlas:null,patches:draft.patches,source_mesh:variant.file});
      }
    }else if(entry.status==='authored'){entry.href='/'+row.id+'-study.html';entry.scope='Individually authored structural study; pending visual review.';}
    else if(entry.status!=='authored-object')entry.scope=row.status==='proxy'?'Only the existing diagnostic proxy; an authored model is still missing.':row.status==='empty'?'Native intentionally empty geometry.':'3D implementation is missing; no finished proposal was fabricated.';
    const file='objects/'+row.id+'.json';await writeFile(path.join(output,file),JSON.stringify(entry)+'\n',{flag:'wx'});
    rows.push({id:row.id,name:entry.name,category:row.category,status:entry.status,file,href:entry.href||'/object-study.html?id='+encodeURIComponent(row.id)});report[entry.status]=(report[entry.status]||0)+1;
    progress(++number,catalog.rows.length,row.id);
  }
  const index={schema:1,version:lock.version,input_catalog_sha256:hash(bytes),rows,report,house0:house0&&rows.some(r=>r.id==='house-0'&&r.status==='authored'),scope:'Catalog-only automatic proposals; all appearances require review.'};
  await copyFile(path.join(root,lock.source_directory,'license.txt'),path.join(output,'LICENSE.txt'),constants.COPYFILE_EXCL);
  await copyFile(path.join(root,lock.source_directory,'readme.txt'),path.join(output,'OpenGFX-README.txt'),constants.COPYFILE_EXCL);
  await writeFile(path.join(output,'notices.json'),JSON.stringify({version:lock.version,license:lock.license.spdx,source_grfs:lock.files.filter(f=>f.path.endsWith('.grf')),adaptation:index.scope},null,2)+'\n',{flag:'wx'});
  // Completion marker is written last; partial runs cannot look complete.
  await writeFile(path.join(output,'index.json'),JSON.stringify(index,null,2)+'\n',{flag:'wx'});
  await writeFile(path.join(output,'.active-pointer.json'),JSON.stringify({input,directory:output})+'\n',{flag:'wx'});
  await assertCatalogEditable(path.dirname(input));
  await rename(path.join(output,'.active-pointer.json'),path.join(input,'../active-proposals.json'));return index;
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  const input=path.resolve(process.argv[2]||path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10')),output=path.resolve(process.argv[3]||path.join(path.dirname(input),'all-proposals-'+Date.now()));
  console.log('Výstup: '+output);
  const index=await compileProposals(input,output,{progress:(n,total,id)=>{if(n%25===0||n===total)console.log(n+'/'+total+' '+id);}});
  console.log('PASS '+JSON.stringify(index.report));console.log('Web: node web/object-catalog/server.mjs '+JSON.stringify(input));console.log('http://127.0.0.1:4173/ — pokud server běží, stačí obnovit stránku.');
}
