import assert from 'node:assert/strict';
import {mkdir,mkdtemp,readFile} from 'node:fs/promises';
import path from 'node:path';
import test from 'node:test';
import {compileMapObject} from './compile-map-object.mjs';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
import {decodePNG} from './png-rgba.mjs';
import {render} from './iso-render.mjs';

const input='models/v2/OBJECT-CATALOG-20261101/all-export-10';
const {rows}=JSON.parse(await readFile(path.join(input,'catalog.json')));
const lock=JSON.parse(await readFile('tools/world3d/opengfx-8.0.lock.json'));
const families=[[31,3981,[0,15],2680,12,[7,7]],[51,2634,[0,15],2680,12,[7,7]],
  [52,2634,[0,0],2680,12,[7,7]],[39,2672,[0,0],2676,4,[11,4]],[73,3981,[0,0],2676,4,[11,4]]];

test('Moving airport objects map every native frame to the correct ground, fence and anchor',()=>{
  for(const [number,ground,fence,start,count,anchor] of families){
    const id=`airport-tile-${number}`,recipe=MAP_OBJECT_TRACES[id];
    assert.equal(recipe?.ground,ground,id);
    assert.equal(recipe.frames.length,count,id);
    for(const [frame,variant] of recipe.frames.entries()){
      assert.deepEqual(variant.components.map(({sprite,anchor})=>[sprite,anchor]),[[start+frame,anchor],[2663,fence]],id);
    }
  }
});

for(const [number,ground,,start,count] of [families[0],families[3]])test(`airport-tile-${number} exports each pose with its own model, atlas, and original pixels`,async()=>{
  const id=`airport-tile-${number}`,output=await mkdtemp('build/v2/airport-moving-test-');
  await Promise.all(['meshes','atlases'].map(dir=>mkdir(path.join(output,dir))));
  const entry=await compileMapObject(input,output,rows.find(r=>r.id===id),lock);
  assert.equal(entry.variants.length,count);
  const shapes=new Set();
  const previewFrames=new Set();
  const pedestalFootprints=new Set();
  const pedestalMaterials=new Set();
  for(const [i,variant] of entry.variants.entries()){
    const sprite=start+i;
    assert.equal(variant.file,`meshes/${id}-${i}.json`);
    assert.equal(variant.texture_file,`atlases/${id}-${i}.png`);
    assert.deepEqual(new Set(variant.patches.map(p=>p.source_sprite)),new Set([ground,2663,sprite]));
    assert.equal(variant.method.registration.components[0].sprite,sprite);
    const model=JSON.parse(await readFile(path.join(output,variant.file)));
    const atlas=decodePNG(await readFile(path.join(output,variant.texture_file)));
    const src=decodePNG(await readFile(path.join(input,`sprites/0/${sprite}.png`)));
    assert.equal(model.texture_file,variant.texture_file);
    previewFrames.add(JSON.stringify(model.preview_bounds));
    if(number===31){
      for(const rail of model.parts.filter(part=>part.name.startsWith('1-radar-rail-'))){
        // The two long vertical sides are quads 0 and 2, with opposite winding.
        const face=[0,8].find(v=>rail.normals[v][0]+rail.normals[v][2]<-1e-4);
        if(face===undefined)continue;
        const [left,right]=rail.uv0.slice(face,face+2);
        const paint=Array.from({length:12},(_,band)=>{
          const t=(band+.5)/12;
          const [u,v]=left.map((n,k)=>n+(right[k]-n)*t);
          const [r,g,b]=atlas.rgba.subarray((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4);
          return r>g*1.5&&r>b*1.5;
        });
        assert(paint.every((red,band)=>!band||red!==paint[band-1]),`${rail.name}, pose ${i}: paint bands must alternate along the hidden face`);
      }
      const shaft=model.parts.find(part=>part.name==='1-radar-pedestal');
      const footprint=[...new Set(shaft.positions.filter(([,y])=>y===0).map(([x,,z])=>`${x},${z}`))].sort();
      assert.equal(footprint.length,4);
      pedestalFootprints.add(footprint.join(' / '));
      const signature=[];
      for(let face=0;face<4;face++){
        const [u0,v0]=shaft.uv0[face*4],[u1,v1]=shaft.uv0[face*4+2];
        const [left,bottom,right,top]=[u0*atlas.width,v0*atlas.height,u1*atlas.width,v1*atlas.height].map(Math.round);
        const first=(bottom*atlas.width+left)*4,row=atlas.rgba.subarray(first,first+(right-left)*4);
        for(let y=bottom;y<top;y++){
          const offset=(y*atlas.width+left)*4;
          assert(row.equals(atlas.rgba.subarray(offset,offset+row.length)),`Radar shaft face ${face}, pose ${i}, carries stray texture from the rotating head`);
        }
        signature.push(row.toString('hex'));
      }
      pedestalMaterials.add(signature.join('/'));
    }
    const parts=model.parts.filter(p=>p.name.startsWith('1-'));
    assert(parts.some(p=>p.positions.some(([,y])=>y===0)),'The mast must touch ground');
    shapes.add(JSON.stringify(parts.map(p=>p.positions)));
    for(const part of parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v];
      assert.equal(id,sprite);
      assert.equal(atlas.rgba.readUInt32BE((Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
        src.rgba.readUInt32BE((y*src.width+x)*4));
    }
    for(let azimuth=0;azimuth<4;azimuth++){
      const {rgba}=render({parts},atlas,{left:-36,top:-36,width:72,height:72},{azimuth,sy:32});
      assert(rgba.some((value,at)=>at%4===3&&value===255),`${id} frame ${i} yaw ${azimuth}`);
    }
  }
  assert(shapes.size>1,'Native poses must vary geometry');
  if(number===31){
    assert.equal(previewFrames.size,1,'Radar poses must keep the same camera frame');
    assert.equal(pedestalFootprints.size,1,'The radar pedestal must keep one footprint');
    assert.equal(pedestalMaterials.size,1,'The fixed shaft must keep one texture throughout the rotation');
  }
});
