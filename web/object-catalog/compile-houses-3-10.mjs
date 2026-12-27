// Replace only the eight requested studies; preserve every earlier batch and other object.
import {readFile,writeFile,cp,rename,statfs} from 'node:fs/promises';
import path from 'node:path';
import assert from 'node:assert/strict';
import {fileURLToPath} from 'node:url';
import {compileAuthoredHouse} from './compile-authored-house.mjs';
import {assertCatalogEditable} from './catalog-approvals.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url)),parent=path.join(root,'models/v2/OBJECT-CATALOG-20261101'),pointer=path.join(parent,'active-proposals.json');
const objects=new Set(Array.from({length:8},(_,i)=>'house-'+(i+2)));
await assertCatalogEditable(parent,objects);
const active=JSON.parse(await readFile(pointer)),output=path.join(parent,'all-proposals-houses-3-10-'+Date.now()),disk=await statfs(parent);
assert(disk.bavail*disk.bsize>10*1024**3);
const replace=id=>/^house-[2-9]$/.test(id);
await cp(active.directory,output,{recursive:true,errorOnExist:true,force:false,filter:source=>{
  const rel=path.relative(active.directory,source),bits=rel.split(path.sep);
  return rel!=='index.json'&&!replace(bits[0])&&!(bits[0]==='objects'&&replace((bits[1]||'').replace('.json','')));
}});
const index=JSON.parse(await readFile(path.join(active.directory,'index.json'))),catalog=JSON.parse(await readFile(path.join(active.input,'catalog.json')));
for(let id=2;id<=9;id++){
  const object='house-'+id;await compileAuthoredHouse(active.input,path.join(output,object),id);
  const row=catalog.rows.find(r=>r.id===object),entry={...row,source_status:row.source_status,status:'authored',variants:[],scope:'Individually authored structural study; pending visual review.',approved:false,href:'/'+object+'-study.html'};
  await writeFile(path.join(output,'objects',object+'.json'),JSON.stringify(entry)+'\n',{flag:'wx'});
  const target=index.rows.find(r=>r.id===object);target.status='authored';target.href=entry.href;
  console.log('Compiled '+object);
}
index.report={};for(const row of index.rows)index.report[row.status]=(index.report[row.status]||0)+1;
index.parent_batch=active.directory;index.authored_update='house-2 through house-9';
// The copied assembly inventory is from the parent geometry. Do not advertise it as current.
index.assembly_inventory_requires_update=['house-2','house-3','house-4','house-5','house-6','house-7','house-8','house-9'];
await writeFile(path.join(output,'index.json'),JSON.stringify(index,null,2)+'\n',{flag:'wx'});
const next=path.join(output,'.active-pointer.json');await writeFile(next,JSON.stringify({input:active.input,directory:output})+'\n',{flag:'wx'});
await assertCatalogEditable(parent,objects);await rename(next,pointer);
console.log('PASS '+output+' '+JSON.stringify(index.report));
