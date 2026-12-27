import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
import {mkdtemp,readFile} from 'node:fs/promises';
import {compileHouse0} from './compile-house-0.mjs';

test('quarter 4 is a closed mirrored volume with upright geometry and correct winding/UV',async()=>{
  assert(existsSync(new URL('./segment-model.js',import.meta.url)),'Missing mirrored segment compositor');
  const {composeSegments,segmentAt,screenSegment,choiceKey,readChoice,applyChoice}=await import('./segment-model.js');
  assert.deepEqual([[.25,.75],[.75,.75],[.75,.25],[.25,.25]].map(p=>segmentAt(...p)),[1,2,3,4]);
  assert.deepEqual([[-20,0],[0,20],[20,0],[0,-20]].map(([x,y])=>screenSegment(x,y,0,0)),[1,2,3,4]);
  const active=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json'));
  // Quarter composition accepts closed box modules from the authored study.
  const authored0=(await mkdtemp('build/v2/segment-model-test-'))+'/house-0';
  const house0=await compileHouse0(active.input,authored0);
  for(const id of ['house-0','house-1']){
    const dir=id==='house-0'?authored0:active.directory+'/'+id;
    const manifest=id==='house-0'?house0:JSON.parse(await readFile(dir+'/manifest.json'));
    for(const native of manifest.native){
      const m=JSON.parse(await readFile(dir+'/'+native.file)),before=JSON.stringify(m);
      if(id==='house-1'&&native.state===3){const c=composeSegments(m,m,2);assert(c.parts.filter(p=>p.segment===3).every(p=>p.positions.every(v=>v[1]<.9)),'A roof overhang sliver is floating above the lower wing after removing quarter 4');}
      const volume=parts=>parts.reduce((total,p)=>{for(let i=0;i<p.positions.length;i+=24){const box=p.positions.slice(i,i+24);total+=[0,1,2].reduce((v,k)=>v*(Math.max(...box.map(p=>p[k]))-Math.min(...box.map(p=>p[k]))),1);}return total;},0);
      assert(Math.abs(volume(composeSegments(m,m,4).parts)-volume(m.parts))<1e-8,'Partition changed the original solid volume');
      for(const q of [1,2,3,4]){
        const c=composeSegments(m,m,q);assert.equal(JSON.stringify(m),before,'Input modified');
        assert(c.parts.some(p=>p.segment===4));assert.deepEqual([...new Set(c.parts.map(p=>p.segment))].sort(),[1,2,3,4]);
        for(const p of c.parts){
          assert(p.positions.flat().every(Number.isFinite));assert.equal(p.positions.length%24,0);
          assert(p.positions.every(([x,y,z])=>(p.segment===2||p.segment===3?x>=.48-1e-9:x<=.52+1e-9)&&(p.segment===1||p.segment===2?z>=.48-1e-9:z<=.52+1e-9)),'Body crossed quadrant bounds beyond a roof-edge overhang');
          assert(p.uv0.flat().every(v=>v>=0&&v<=1));
          for(let i=0;i<p.indices.length;i+=3){const [a,b,d]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=d.map((v,k)=>v-a[k]),cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],n=p.normals[p.indices[i]];assert(cross.reduce((s,x,k)=>s+x*n[k],0)>0,'Reflected winding reversed');}
        }
      }
    }
  }
  const config={mode:'mirror',source:'house-1',segment:2},data=new Map([[choiceKey('house-0',3),JSON.stringify(config)]]),storage={getItem:key=>data.get(key)};
  assert.deepEqual(readChoice('house-0',3,storage),config);assert.equal(readChoice('house-0',2,storage),null);assert.equal(readChoice('house-1',3,storage),null);
  const m=JSON.parse(await readFile(authored0+'/'+house0.native[3].file)),texture={width:536,height:2664};
  const fixture={...m,parts:[Object.fromEntries(['positions','normals','uv0','colours'].map(k=>[k,structuredClone(m.parts[0][k].slice(0,24))]).concat([['indices',m.parts[0].indices.slice(0,36)]]))]};
  fixture.parts[0].uv0.splice(0,4,[.1,.1],[.4,.1],[.2,.25],[.1,.4]);
  const corner=fixture.parts[0].positions[2],normal=fixture.parts[0].normals[2],partition=composeSegments(fixture,fixture,4),part=partition.parts.find(p=>p.segment===2),at=part.positions.findIndex((p,i)=>p.every((v,k)=>v===corner[k])&&part.normals[i].every((v,k)=>v===normal[k]));
  assert(at>=0);assert(part.uv0[at].every((v,k)=>Math.abs(v-[.2,.25][k])<1e-12),'Quad corner 2 was replaced with an affine estimate instead of its actual source UV');
  const applied=await applyChoice({...m,texture},{mode:'mirror',source:'house-0',segment:2},3,async url=>JSON.parse(await readFile(authored0+'/'+url.split('/').at(-1))),async()=>texture);
  assert.equal(applied.segment_choice.source_object,'house-0');assert.equal(applied.segment_choice.source_segment,2);assert.equal(applied.texture,texture);
});
