// Validate every available catalog variant and export its cell/panel inventory.
import {readFile,writeFile,mkdir} from 'node:fs/promises';import assert from 'node:assert/strict';
import {describeObject,loadObject} from './assembly-source.js';import {modelBounds,cellBounds,panelBounds,clipModel} from './assembly-model.js';
const active=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json')),cache=new Map(),out=active.directory+'/assembly';await mkdir(out);await mkdir(out+'/objects');
const json=async url=>{if(!cache.has(url))cache.set(url,JSON.parse(await readFile(url.startsWith('/proposal-data/')?active.directory+'/'+url.slice(15):active.input+'/'+url.slice(6))));return cache.get(url);};
const index=await json('/proposal-data/index.json'),report={objects:0,variants:0,repeat_variants:0,cells:0,open_cut_variants:0,unavailable:0,proxy:0,errors:[],rows:[]};
for(const row of index.rows){
 const d=await describeObject(row.id,json),record={object:row.id,status:d.status,variants:[]};if(d.status==='proxy')report.proxy++;
 if(!d.variants.length)report.unavailable++;
 for(let variant=0;variant<d.variants.length;variant++)try{
  const m=await loadObject(d,variant,json,async()=>null);if(!m.parts.some(p=>p.indices.length)){record.variants.push({variant,unavailable:'empty geometry'});continue;}
  const bounds=modelBounds(m);let repeat=false;
  for(const p of m.parts){for(const field of ['positions','normals','colours','uv0','uv_repeat0','uv_rect'])if(p[field]){assert.equal(p[field].length,p.positions.length);assert(p[field].flat().every(Number.isFinite));}if(p.uv_rect){repeat=true;assert(p.uv_rect.every(([u,v,w,h])=>u>=0&&v>=0&&w>0&&h>0&&u+w<=1+1e-9&&v+h<=1+1e-9));}}
  const cells=[];let open=false;for(let piece=0;piece<8;piece++){const b=cellBounds(bounds,piece),cut=clipModel(m,b),triangles=cut.parts.reduce((n,p)=>n+p.indices.length/3,0);for(const p of cut.parts)assert(p.positions.every(v=>v.every((x,k)=>x>=b[0][k]-1e-7&&x<=b[1][k]+1e-7)));open||=cut.cut_surface_status==='open-triangle-cuts';cells.push({piece,bounds:b,triangles,cut_surface_status:cut.cut_surface_status});report.cells++;}
  record.variants.push({variant,bounds,cells,panels:Array.from({length:16},(_,piece)=>({piece,bounds:panelBounds(bounds,piece)})),repeat_uv:repeat,open_cuts:open});report.variants++;if(repeat)report.repeat_variants++;if(open)report.open_cut_variants++;
 }catch(e){report.errors.push({object:row.id,variant,error:e.message});record.variants.push({variant,error:e.message});}
 await writeFile(out+'/objects/'+row.id+'.json',JSON.stringify(record)+'\n');report.rows.push({object:row.id,status:d.status,variants:record.variants.length,file:'assembly/objects/'+row.id+'.json'});report.objects++;if(report.objects%50===0)console.log(report.objects+'/'+index.rows.length+' variants='+report.variants+' errors='+report.errors.length);
 if(cache.size>50)for(const key of cache.keys())if(!['/data/catalog.json','/proposal-data/index.json'].includes(key))cache.delete(key);
}
await writeFile(out+'/index.json',JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify({...report,rows:undefined}));if(report.errors.length)process.exitCode=1;
