// GPL-2.0-only. Refresh named, unapproved scenery rows in the local catalog.
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {link,mkdir,mkdtemp,readdir,readFile,rename,statfs,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {assertCatalogEditable,listApprovals} from './catalog-approvals.mjs';
import {recordCatalogEvidence} from './catalog-history.mjs';
import {compileMapObject} from './compile-map-object.mjs';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const parent=path.join(root,'models/v2/OBJECT-CATALOG-20261101');
const pointer=path.join(parent,'active-proposals.json');
const ids=process.argv.slice(2),changed=new Set(ids);
assert(ids.length&&ids.length===changed.size&&ids.every(id=>Object.hasOwn(MAP_OBJECT_TRACES,id)),
  'List the distinct object IDs to refresh');
await assertCatalogEditable(parent,changed);
const approved=await listApprovals(parent);
const disk=await statfs(parent);
assert(disk.bavail*disk.bsize>10*1024**3,'Keep at least 10 GiB free');
const json=async file=>JSON.parse(await readFile(file));
const active=await json(pointer);
assert.equal(path.dirname(active.directory),parent);
assert.equal(path.dirname(active.input),parent);
const [catalog,index,lock]=await Promise.all([
  json(path.join(active.input,'catalog.json')),
  json(path.join(active.directory,'index.json')),
  json(path.join(root,'tools/world3d/opengfx-8.0.lock.json')),
]);
for(const pin of lock.files.filter(pin=>pin.path.endsWith('.grf'))){
  const contents=await readFile(path.join(root,lock.source_directory,pin.path));
  assert.equal(createHash('sha256').update(contents).digest('hex'),pin.sha256,pin.path);
}
const directory=await mkdtemp(path.join(parent,'catalog-refinement-'));
const skipped=new Set(['.active-pointer.json','index.json','assembly/index.json']);
for(const id of ids){
  const file=`objects/${id}.json`,previous=await json(path.join(active.directory,file));
  skipped.add(file);
  skipped.add(`assembly/objects/${id}.json`);
  for(const [i,variant] of previous.variants.entries()){
    if(variant.file===`meshes/${id}-${i}.json`)skipped.add(variant.file);
    if(variant.texture_file===`atlases/${id}-${i}.png`)skipped.add(variant.texture_file);
  }
}
async function linkTree(relative=''){
  const source=path.join(active.directory,relative);
  for(const item of await readdir(source,{withFileTypes:true})){
    const key=path.join(relative,item.name),target=path.join(directory,key);
    if(skipped.has(key))continue;
    if(item.isDirectory()){
      await mkdir(target);
      await linkTree(key);
    }else{
      assert(item.isFile(),key);
      await link(path.join(source,item.name),target);
    }
  }
}
await linkTree();
for(const id of ids){
  const row=index.rows.find(row=>row.id===id);
  assert(row,'Missing catalog proposal '+id);
  const entry=await compileMapObject(active.input,directory,catalog.rows.find(row=>row.id===id),lock);
  index.report[row.status]--;
  row.status=entry.status;
  row.name=entry.name;
  row.href=entry.href;
  index.report[row.status]=(index.report[row.status]??0)+1;
  await writeFile(path.join(directory,row.file),JSON.stringify(entry)+'\n',{flag:'wx'});
}
Object.assign(index,{parent_batch:active.directory,authored_update:ids,assembly_inventory_requires_update:ids});
const stagedIndex=path.join(directory,'index.json');
await writeFile(stagedIndex,JSON.stringify(index,null,2)+'\n',{flag:'wx'});
process.stdout.write(execFileSync(process.execPath,[path.join(root,'web/object-catalog/update-assembly-inventory.mjs'),'--batch',directory,...ids],{cwd:root}));
const inventory=await json(path.join(directory,'assembly/index.json'));
assert.deepEqual(inventory.errors,[]);
assert.deepEqual(inventory.incrementally_revalidated,ids);
for(const id of ids)await recordCatalogEvidence(active.input,directory,id,'proposal');
await assertCatalogEditable(parent,changed);
assert.deepEqual(await listApprovals(parent),approved);
assert.deepEqual(await json(pointer),active);
const next=path.join(directory,'.active-pointer.json');
await writeFile(next,JSON.stringify({...active,directory})+'\n',{flag:'wx'});
await rename(next,pointer);
console.log(JSON.stringify({directory,updated:ids,approved:approved.length}));
