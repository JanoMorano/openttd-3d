// GPL-2.0-only. Field ground follows the native slope table and GetPartialPixelZ.
import test from 'node:test';
import assert from 'node:assert/strict';
import {slopeTriangles} from './sprite-trace-export.mjs';
import {FIELD_TRACES} from './field-traces.mjs';

// src/landscape.cpp GetPartialPixelZ without the integer >>1, x/y in OpenTTD units.
const T=16,H=8;
const partial={0:()=>0,
  8:(x,y)=>x+y<=T?(T-x-y)/2:0, 4:(x,y)=>y>=x?(y-x)/2:0, 2:(x,y)=>x+y>=T?(x+y-T)/2:0, 1:(x,y)=>x>=y?(x-y)/2:0,
  12:x=>(T-x)/2, 6:(x,y)=>y/2, 3:x=>x/2, 9:(x,y)=>(T-y)/2,
  13:(x,y)=>x+y>=T?H-(x+y-T)/2:H, 14:(x,y)=>y<x?H-(x-y)/2:H, 7:(x,y)=>x+y<=T?H-(T-x-y)/2:H, 11:(x,y)=>x<y?H-(y-x)/2:H,
  10:(x,y)=>x+y<T?(T-x-y)/2:(x+y-T)/2, 5:(x,y)=>x>=y?(x-y)/2:(y-x)/2,
  29:(x,y)=>(2*T-x-y)/2, 30:(x,y)=>(T+y-x)/2, 23:(x,y)=>(x+y)/2, 27:(x,y)=>(T+x-y)/2};

function heightAt(triangles,cx,cz){
  for(const [a,b,c] of triangles){
    const d=(b[0]-a[0])*(c[2]-a[2])-(c[0]-a[0])*(b[2]-a[2]);
    const u=((cx-a[0])*(c[2]-a[2])-(c[0]-a[0])*(cz-a[2]))/d,v=((b[0]-a[0])*(cz-a[2])-(cx-a[0])*(b[2]-a[2]))/d;
    if(u>=-1e-9&&v>=-1e-9&&u+v<=1+1e-9)return a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
  }
  throw Error(`(${cx},${cz}) outside the tile`);
}

test('every native slope matches GetPartialPixelZ across the whole tile',()=>{
  for(const [slope,z] of Object.entries(partial)){
    const {triangles}=slopeTriangles(+slope);
    for(let x=0;x<=T;x++)for(let y=0;y<=T;y++)
      assert.equal(heightAt(triangles,y,x),z(x,y),`slope ${slope} at OpenTTD (${x},${y})`);
  }
});

test('ground triangles face up',()=>{
  for(const slope of Object.keys(partial))for(const [a,b,c] of slopeTriangles(+slope).triangles)
    assert(((b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]))>0,`slope ${slope}`);
});

test('fields 0-8 use their 19 farmland sprites in SlopeToSpriteOffset order',()=>{
  const offsets=[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,0,0,0,0,0,0,0,0,16,0,0,0,17,0,15,18];
  // SPR_FARMLAND_BARE, _STATE_1..7 and _HAYPACKS from src/table/sprites.h.
  const bases=[4126,4145,4164,4183,4202,4221,4240,4259,4278];
  assert.deepEqual(Object.keys(FIELD_TRACES),bases.map((_,k)=>`scenery-field_sprites-${k}`));
  for(const [k,base] of bases.entries()){
    const frames=FIELD_TRACES[`scenery-field_sprites-${k}`].frames;
    assert.equal(frames.length,19);
    for(const [i,frame] of frames.entries()){
      assert.equal(frame.ground,base+i);
      assert.equal(offsets[frame.groundSlope],i);
    }
  }
});
