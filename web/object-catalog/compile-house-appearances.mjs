// GPL-2.0-only. Stage the alternate catalog models alongside the intact originals.
import fs from 'node:fs/promises';
import path from 'node:path';
import assert from 'node:assert/strict';
import {exportHouse} from './sprite-trace-export.mjs';
import {ALTERNATE_HOUSE_TRACES} from './sprite-trace.mjs';

const parent=path.resolve('models/v2/OBJECT-CATALOG-20261101');
const pointer=path.join(parent,'active-proposals.json');
const baseline=await fs.readFile(pointer,'utf8');
const {input,directory}=JSON.parse(baseline);
const available=await fs.statfs(parent);
assert(available.bavail*available.bsize>=5e9,'Catalog needs 5 GB of free space');
const output=await fs.mkdtemp(path.join(parent,'house-appearances-'));
const appearances=Object.fromEntries(Object.entries(ALTERNATE_HOUSE_TRACES).map(([id,models])=>
  ['house-'+id,Object.keys(models).map(Number)]));

async function linkTree(source,target){
  for(const entry of await fs.readdir(source,{withFileTypes:true})){
    if(source===directory&&['index.json','.active-pointer.json'].includes(entry.name))continue;
    const slots=appearances[path.basename(source)];
    if(slots?.some(slot=>entry.name==='appearance-'+slot))continue;
    const src=path.join(source,entry.name),dst=path.join(target,entry.name);
    if(entry.isDirectory()){
      await fs.mkdir(dst);
      await linkTree(src,dst);
    }else await fs.link(src,dst);
  }
}
await linkTree(directory,output);
const index=JSON.parse(await fs.readFile(path.join(directory,'index.json'),'utf8'));
for(const [id,slots] of Object.entries(appearances))for(const slot of slots){
  const manifest=exportHouse(Number(id.slice(6)),path.join(output,id,'appearance-'+slot),slot);
  console.log(id,slot,manifest.primary_sprite,manifest.trace.silhouette_iou_snapped);
}
index.alternate_appearances=appearances;
await fs.writeFile(path.join(output,'index.json'),JSON.stringify(index,null,2)+'\n',{flag:'wx'});
console.log(JSON.stringify({input,directory:output,previous:directory}));
