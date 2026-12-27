import test from 'node:test';import assert from 'node:assert/strict';import {mkdir,readdir} from 'node:fs/promises';
import {readReviewFile,saveReviewFile} from './assembly-review.mjs';
test('project assembly variants persist with append-only snapshots and reject invalid slots',async()=>{
 const root='build/v2/test-output/ALL-MODEL-ASSEMBLY-20261103/review-test-'+Date.now();await mkdir(root,{recursive:true});const record=await readReviewFile(root,'house-2',0);assert.equal(record.active,null);
 const entry={object:'house-2',variant:0,piece:0,rotation:0,mirror:false};record.active='a';record.variants.push({id:'a',name:'Výchozí',recipe:{slots:Array.from({length:8},(_,piece)=>({...entry,piece})),panels:Array(16).fill(null),depth:.08}});
 await saveReviewFile(root,'house-2',0,record);assert.deepEqual(await readReviewFile(root,'house-2',0),record);await saveReviewFile(root,'house-2',0,record);assert.equal((await readdir(root+'/history')).length,2);
 const bad=structuredClone(record);bad.variants[0].recipe.slots[0].piece=8;await assert.rejects(saveReviewFile(root,'house-2',0,bad),/přiřazení/);assert.deepEqual(await readReviewFile(root,'house-2',0),record);
});
