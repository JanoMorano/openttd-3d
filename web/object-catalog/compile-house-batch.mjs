// Compile an explicit set of authored houses into a new copy-on-write catalog batch.
import {readFile,writeFile,cp,rename,statfs} from 'node:fs/promises';
import {constants,existsSync} from 'node:fs';import path from 'node:path';import assert from 'node:assert/strict';import {fileURLToPath} from 'node:url';
import {compileAuthoredHouse} from './compile-authored-house.mjs';
import {assertCatalogEditable} from './catalog-approvals.mjs';
const args=process.argv.slice(2),stage=args[0]==='--stage';
const root=fileURLToPath(new URL('../../',import.meta.url)),parent=path.join(root,'models/v2/OBJECT-CATALOG-20261101'),pointer=path.join(parent,'active-proposals.json'),ids=[...new Set(args.slice(stage?1:0).map(Number))],pins=JSON.parse(await readFile(new URL('./authored-house-sources.json',import.meta.url)));
const {TRACES}=await import('./sprite-trace.mjs');
const {exportHouse}=await import('./sprite-trace-export.mjs');
assert(ids.length&&ids.every(id=>Number.isInteger(id)&&(TRACES[id]||pins[id]&&pins[id].catalog_ready!==false)),'List catalog-ready house IDs');
const objects=new Set(ids.map(id=>'house-'+id));
await assertCatalogEditable(parent,objects);
const active=JSON.parse(await readFile(pointer)),output=path.join(parent,'all-proposals-manual-'+ids[0]+'-'+ids.at(-1)+'-'+Date.now()),disk=await statfs(parent);assert(disk.bavail*disk.bsize>10*1024**3);
await cp(active.directory,output,{recursive:true,mode:constants.COPYFILE_FICLONE,errorOnExist:true,force:false,filter:source=>{const rel=path.relative(active.directory,source),bits=rel.split(path.sep);return rel!=='index.json'&&!objects.has(bits[0])&&!(bits[0]==='objects'&&objects.has((bits[1]||'').replace('.json','')));}});
const index=JSON.parse(await readFile(path.join(active.directory,'index.json'))),catalog=JSON.parse(await readFile(path.join(active.input,'catalog.json')));
for(const id of ids){
  const object='house-'+id,dir=path.join(output,object);
  if(TRACES[id])exportHouse(id,dir);
  else await compileAuthoredHouse(active.input,dir,id);
  const row=catalog.rows.find(r=>r.id===object);assert(row);
  const page=object+'-study.html',href=existsSync(new URL(page,import.meta.url))?'/'+page:'/house-study.html?id='+object;
  const entry={...row,source_status:row.source_status,status:'authored',variants:[],scope:'Individually authored structural study; pending visual review.',approved:false,href};
  await writeFile(path.join(output,'objects',object+'.json'),JSON.stringify(entry)+'\n',{flag:'wx'});const target=index.rows.find(r=>r.id===object);target.status='authored';target.href=entry.href;console.log('Compiled '+object);
}
index.report={};for(const row of index.rows)index.report[row.status]=(index.report[row.status]||0)+1;index.parent_batch=active.directory;index.authored_update=ids.map(id=>'house-'+id);index.assembly_inventory_requires_update=[...objects];
await assertCatalogEditable(parent,objects);
await writeFile(path.join(output,'index.json'),JSON.stringify(index,null,2)+'\n',{flag:'wx'});
if(!stage){
  const next=path.join(output,'.active-pointer.json');
  await writeFile(next,JSON.stringify({input:active.input,directory:output})+'\n',{flag:'wx'});
  await assertCatalogEditable(parent,objects);
  await rename(next,pointer);
}
console.log((stage?'STAGED ':'PASS ')+output+' '+JSON.stringify(index.report));
