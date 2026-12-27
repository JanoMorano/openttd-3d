import test from 'node:test';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {mkdir,mkdtemp,readFile,readdir,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {createInterface} from 'node:readline';

test('model choice and note are saved per appearance and leave approvals alone',{timeout:10000},async t=>{
  const root=await mkdtemp('build/v2/model-choice-test-'),input=path.join(root,'export');
  await mkdir(input);
  await writeFile(path.join(input,'catalog.json'),JSON.stringify({rows:[{id:'house-6'}]}));
  const server=spawn(process.execPath,['web/object-catalog/server.mjs',input],{
    env:{...process.env,OPENTTD_CATALOG_PORT:'0'},stdio:['ignore','pipe','inherit'],
  });
  const closed=once(server,'exit');
  t.after(async()=>{server.kill();await closed;});
  const [line]=await once(createInterface({input:server.stdout}),'line'),url=line.split(' ').at(-1);
  const post=(body,id='house-6',origin=url)=>fetch(`${url}/model-choices/${id}.json`,{
    method:'POST',headers:{'Content-Type':'application/json',Origin:origin},body:JSON.stringify(body),
  });
  const list=async()=>(await (await fetch(url+'/model-choices.json')).json()).objects;
  assert.deepEqual(await list(),{});
  for(const body of [null,{},{appearance:0},{appearance:4,model:'new'},{appearance:0,model:'other'},{appearance:0,note:5},{appearance:0,note:'x'.repeat(4001)}])
    assert.equal((await post(body)).status,400,JSON.stringify(body)?.slice(0,60));
  assert.equal((await post({appearance:0,model:'new'},'house-6','https://example.invalid')).status,400);
  assert.equal((await post({appearance:0,model:'new'},'unknown')).status,404);
  assert.deepEqual(await list(),{});
  // Changes sent at once must not overwrite each other.
  const all=await Promise.all([post({appearance:0,model:'blender'}),post({appearance:0,note:' světlejší střecha\n'}),post({appearance:2,model:'new'}),post({appearance:0,note:'x'.repeat(4000)}),post({appearance:0,note:'světlejší střecha'})]);
  assert(all.every(r=>r.status===200));
  let saved=(await list())['house-6'];
  assert.equal(saved[0].model,'blender');assert.equal(saved[0].note,'světlejší střecha');
  assert.equal(saved[2].model,'new');assert.equal(saved[2].note,'');
  assert.equal((await post({appearance:0,model:null})).status,200);
  saved=(await list())['house-6'];
  assert.equal(saved[0].model,null);assert.equal(saved[0].note,'světlejší střecha');
  assert.equal(JSON.parse(await readFile(path.join(root,'model-choices/house-6.json'),'utf8')).object,'house-6');
  assert.deepEqual((await readdir(root)).sort(),['export','model-choices']);
});
