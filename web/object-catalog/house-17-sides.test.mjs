// GPL-2.0-only. House-17 sides seen at 90° and 270° reuse the drawn faces.
import test from 'node:test';
import assert from 'node:assert/strict';
import {buildHouse17Stages,mirrorHouse17Rear} from './house-17-geometry.mjs';

test('every module takes its hidden -X and -Z textures from +Z and +X',()=>{
  // One box in authoredMesh face order +X,-X,+Y,-Y,+Z,-Z, four corners each.
  const uv0=Array.from({length:24},(_,i)=>[i,0]),source_pixels=Array.from({length:24},(_,i)=>[1472,i,0]);
  const model={stage:4,modules:[{kind:'central-floor',bounds:[[.3,.3,.3],[.7,.4,.7]]}],
    parts:[{positions:Array.from({length:24},()=>[0,0,0]),normals:Array.from({length:24},()=>[0,1,0]),
      indices:[],uv0,source_pixels,colours:Array.from({length:24},()=>[1,1,1,1])}]};
  mirrorHouse17Rear(model);
  for(let i=0;i<4;i++){
    assert.deepEqual(uv0[4+i],[19-i,0],'-X from +Z');
    assert.deepEqual(uv0[20+i],[3-i,0],'-Z from +X');
    assert.deepEqual(source_pixels[4+i],[1472,19-i,0]);
  }
  assert.deepEqual(uv0.slice(0,4),[[0,0],[1,0],[2,0],[3,0]],'drawn +X unchanged');
});

test('finished side previews turn the approved body a quarter while keeping both masts fixed',async()=>{
  const material={source_sprite:1472,source_rect:[0,0,1,1]};
  const roles='foundation trim white mast-stone mast-light mast-shadow blue bay-stone dark cabin-blue cabin-shadow cabin-roof';
  const stages=buildHouse17Stages(Object.fromEntries(roles.split(' ').map(role=>[role,material])));
  for(const model of stages)mirrorHouse17Rear(model);
  const {modules,parts:[body]}=stages[4];
  const mastVertices=modules.flatMap(({kind},i)=>kind.startsWith('stack-')?[i*24]:[]);
  assert.equal(mastVertices.length,12);
  assert.deepEqual(body.preview_side_fixed_vertices,[mastVertices[0],mastVertices.at(-1)+24],
    'Only the finished model mast vertices keep their side orientation');
  for(const {parts:[part]} of stages.slice(0,4))assert.equal(part.preview_side_fixed_vertices,undefined);

  const {previewSidePart}=await import('./renderer.js');
  for(const yaw of [0,180])assert.equal(previewSidePart(body,yaw,[.5,0,.5]),body);
  for(const yaw of [90,270]){
    const side=previewSidePart(body,yaw,[.5,0,.5]);
    assert.equal(side.uv0,body.uv0);
    assert.equal(side.normals,body.normals,'Textured views use the light from the approved face');
    for(const [i,[x,y,z]] of body.positions.entries()){
      const mast=i>=mastVertices[0]&&i<mastVertices.at(-1)+24;
      assert.deepEqual(side.positions[i],mast?body.positions[i]:[z,y,1-x]);
    }
    const geometry=previewSidePart(body,yaw,[.5,0,.5],true);
    assert.deepEqual(geometry.normals[mastVertices[0]],body.normals[mastVertices[0]]);
    assert.deepEqual(geometry.normals[0],[body.normals[0][2],body.normals[0][1],-body.normals[0][0]]);
  }
});
