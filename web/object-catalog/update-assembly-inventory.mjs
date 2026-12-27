// Revalidate changed objects only, then aggregate the copied, previously audited inventory.
import {readFile,realpath,writeFile} from 'node:fs/promises';
import assert from 'node:assert/strict';
import path from 'node:path';
import {describeObject,loadObject} from './assembly-source.js';
import {modelBounds,cellBounds,panelBounds,clipModel} from './assembly-model.js';
const active=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json')),cache=new Map(),ids=process.argv.slice(2);
if(ids[0]==='--batch'){
  const directory=await realpath(ids[1]);
  assert(path.dirname(directory)===path.dirname(active.directory),'Select a staged batch in the catalog directory');
  active.directory=directory;
  ids.splice(0,2);
}
const json=async url=>{if(!cache.has(url))cache.set(url,JSON.parse(await readFile(url.startsWith('/proposal-data/')?active.directory+'/'+url.slice(15):active.input+'/'+url.slice(6))));return cache.get(url);};
const index=await json('/proposal-data/index.json');
assert(ids.length,'List changed object IDs explicitly');
for(const id of ids){
  const d=await describeObject(id,json),record={object:id,status:d.status,variants:[]};
  for(let variant=0;variant<d.variants.length;variant++){
    const model=await loadObject(d,variant,json,async()=>null),bounds=modelBounds(model);let repeat=false,open=false;
    for(const p of model.parts){for(const field of ['positions','normals','colours','uv0','uv_repeat0','uv_rect'])if(p[field]){assert.equal(p[field].length,p.positions.length);assert(p[field].flat().every(Number.isFinite));}if(p.uv_rect){repeat=true;assert(p.uv_rect.every(([u,v,w,h])=>u>=0&&v>=0&&w>0&&h>0&&u+w<=1+1e-9&&v+h<=1+1e-9));}}
    const cells=[];for(let piece=0;piece<8;piece++){
      const b=cellBounds(bounds,piece),cut=clipModel(model,b);for(const p of cut.parts)assert(p.positions.every(v=>v.every((x,k)=>x>=b[0][k]-1e-7&&x<=b[1][k]+1e-7)),id+' variant'+variant+' piece'+piece);
      open||=cut.cut_surface_status==='open-triangle-cuts';cells.push({piece,bounds:b,triangles:cut.parts.reduce((n,p)=>n+p.indices.length/3,0),cut_surface_status:cut.cut_surface_status});
    }
    record.variants.push({variant,bounds,cells,panels:Array.from({length:16},(_,piece)=>({piece,bounds:panelBounds(bounds,piece)})),repeat_uv:repeat,open_cuts:open});
  }
  await writeFile(active.directory+'/assembly/objects/'+id+'.json',JSON.stringify(record)+'\n');console.log('PASS '+id+' '+record.variants.length+' variants');
}
const report={objects:0,variants:0,repeat_variants:0,cells:0,open_cut_variants:0,unavailable:0,proxy:0,errors:[],rows:[],incrementally_revalidated:ids};
for(const row of index.rows){
  const record=JSON.parse(await readFile(active.directory+'/assembly/objects/'+row.id+'.json'));report.objects++;if(record.status==='proxy')report.proxy++;if(!record.variants.length)report.unavailable++;
  for(const v of record.variants){if(v.error)report.errors.push({object:row.id,variant:v.variant,error:v.error});if(v.cells){report.variants++;report.cells+=v.cells.length;if(v.repeat_uv)report.repeat_variants++;if(v.open_cuts)report.open_cut_variants++;}}
  report.rows.push({object:row.id,status:record.status,variants:record.variants.length,file:'assembly/objects/'+row.id+'.json'});
}
await writeFile(active.directory+'/assembly/index.json',JSON.stringify(report,null,2)+'\n');
delete index.assembly_inventory_requires_update;await writeFile(active.directory+'/index.json',JSON.stringify(index,null,2)+'\n');
console.log(JSON.stringify({...report,rows:undefined}));if(report.errors.length)process.exitCode=1;
