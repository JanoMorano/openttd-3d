import test from 'node:test';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {createHash} from 'node:crypto';
import {once} from 'node:events';
import {mkdir,mkdtemp,readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {createInterface} from 'node:readline';
import {assertCatalogEditable,isApproved} from './catalog-approvals.mjs';

test('catalog approval persists, locks a saved variant, and can be revoked', {timeout:10000}, async t=>{
  const root=await mkdtemp('build/v2/catalog-approval-test-'),input=path.join(root,'export');
  await mkdir(input);
  await writeFile(path.join(input,'catalog.json'),JSON.stringify({rows:[{id:'house-2'},{id:'house-3'}]}));
  const batch=path.resolve(root,'proposals'),modelFile=path.join(batch,'model.json'),model='{"parts":[]}';
  await mkdir(batch);
  await writeFile(path.join(batch,'index.json'),JSON.stringify({rows:[{id:'house-2',status:'automatic-uv',file:'entry.json'}]}));
  await writeFile(path.join(batch,'entry.json'),JSON.stringify({variants:[{file:'model.json'}]}));
  await writeFile(modelFile,model);
  await writeFile(path.join(root,'active-proposals.json'),JSON.stringify({input:path.resolve(input),directory:batch}));
  const server=spawn(process.execPath,['web/object-catalog/server.mjs',input],{
    env:{...process.env,OPENTTD_CATALOG_PORT:'0'},stdio:['ignore','pipe','inherit'],
  });
  const closed=once(server,'exit'),output=createInterface({input:server.stdout});
  t.after(async()=>{server.kill();await closed;});
  const url=await Promise.race([
    once(output,'line').then(([line])=>line.split(' ').at(-1)),
    closed.then(([code])=>{throw Error('Catalog server exited: '+code);}),
  ]);
  const post=(pathname,body,origin=url)=>fetch(url+pathname,{
    method:'POST',headers:{'Content-Type':'application/json',Origin:origin},body:JSON.stringify(body),
  });
  const list=async()=>(await (await fetch(url+'/catalog-approvals.json')).json()).approved;
  const approval='/catalog-approvals/house-2.json',review='/assembly-reviews/house-2/0.json';
  const history=async()=>(await (await fetch(url+'/catalog-history/house-2.json')).json());
  const record={schema:1,object:'house-2',variant:0,active:null,variants:[]};
  assert.deepEqual(await list(),[]);
  assert.equal((await post(approval,{approved:'true'})).status,400);
  assert.equal((await post(approval,{approved:true,selection:{variant:-1,appearance:0}})).status,400);
  assert.equal((await post(approval,{approved:true},'https://example.invalid')).status,400);
  assert.equal((await post('/catalog-approvals/unknown.json',{approved:true})).status,404);
  assert.equal((await post(review,record)).status,200);
  assert.equal((await post(approval,{approved:true,selection:{variant:0,appearance:0}})).status,200);
  assert.equal((await post(approval,{approved:true})).status,200);
  assert.deepEqual(await list(),['house-2']);
  const first=await history();
  assert.equal(first.current.approved,true);
  assert.equal(first.history.length,1);
  assert.equal(first.history[0].kind,'approval');
  assert.deepEqual(first.history[0].selected_preview,{appearance:0,variant:0});
  const digest=source=>createHash('sha256').update(source).digest('hex');
  assert.equal(first.history[0].proposal.finished[0].files.find(f=>f.file==='model.json').sha256,digest(model));
  assert(await isApproved(root,'house-2'));
  assert.equal(await readFile(path.join(root,'catalog-approvals/house-2.approved'),'utf8'),'');
  await assert.rejects(assertCatalogEditable(root,new Set(['house-2','house-3'])),/house-2/);
  await assert.rejects(assertCatalogEditable(root),/house-2/);
  await assertCatalogEditable(root,new Set(['house-3']));
  assert.equal((await post(review,record)).status,409);
  assert.deepEqual(await (await fetch(url+review)).json(),record);
  assert.equal((await post(approval,{approved:false})).status,200);
  assert.deepEqual(await list(),[]);
  const unlocked=await history();
  assert.equal(unlocked.current.approved,false);
  assert.deepEqual(unlocked.history,first.history);
  const revised='{"parts":[],"revised":true}';
  await writeFile(modelFile,revised);
  assert.equal((await post(review,record)).status,200);
  assert.equal((await post(approval,{approved:true})).status,200);
  const records=(await history()).history;
  assert.equal(records.length,2);
  assert.deepEqual(records[0],first.history[0]);
  assert.equal(records[1].proposal.finished[0].files.find(f=>f.file==='model.json').sha256,digest(revised));
});
