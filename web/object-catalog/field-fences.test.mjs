import assert from 'node:assert/strict';
import {readFileSync as read} from 'node:fs';
import test from 'node:test';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
import {traceMapObject} from './sprite-trace-export.mjs';
import {decodePNG} from './png-rgba.mjs';
import {render} from './iso-render.mjs';

const root='models/v2/OBJECT-CATALOG-20261101/all-export-10';
const {rows}=JSON.parse(read(`${root}/catalog.json`));

for(let style=0;style<6;style++)test(`Farm fence ${style} keeps six native outlines and source UV`,()=>{
  const id=`scenery-fence_sprites-${style}`,trace=MAP_OBJECT_TRACES[id];
  assert(trace?.frames,id+' missing native fence proposal');
  const sprites=new Map(rows.find(row=>row.id===id).sprites.map(meta=>
    [meta.id,{id:meta.id,meta,...decodePNG(read(`${root}/${meta.file}`))}]));
  assert.deepEqual(trace.frames.map(f=>f.sprite),[...sprites.keys()]);
  for(const [pose,frame] of trace.frames.entries()){
    const source=sprites.get(frame.sprite),[left,top]=source.meta.offset;
    const {model,atlas}=traceMapObject({...trace,...frame},id=>sprites.get(id),'atlas');
    assert(model.parts.length>0&&model.parts.every(p=>p.name!=='ground'));
    if(style===1||style===2)assert.equal(model.parts.filter(p=>p.name.startsWith('rail-')).length,2);
    if(style===2)assert(model.parts.filter(p=>p.name.startsWith('post-')).length>=4);
    const dimensions=model.preview_bounds[1].map((v,i)=>v-model.preview_bounds[0][i]);
    assert(dimensions[pose%2===0?0:2]>.9&&dimensions[pose%2===0?2:0]<.16);
    assert(dimensions[1]>(pose<2?.08:.3));
    for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[i];
      assert.equal(id,source.id);
      assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
        source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
    }
    const {rgba}=render(model,atlas,{left:left-3,top:top-3,width:source.width+6,height:source.height+6},{sy:32});
    let union=0,overlap=0;
    for(let y=0;y<source.height+6;y++)for(let x=0;x<source.width+6;x++){
      const inSource=x>=3&&y>=3&&x<source.width+3&&y<source.height+3&&source.rgba[((y-3)*source.width+x-3)*4+3]>0;
      const inModel=rgba[(y*(source.width+6)+x)*4+3]>0;
      if(inSource||inModel)union++;
      if(inSource&&inModel){
        overlap++;
        assert.equal(rgba.readUInt32BE((y*(source.width+6)+x)*4),
          source.rgba.readUInt32BE(((y-3)*source.width+x-3)*4),`${frame.sprite} exact RGB`);
      }
    }
    assert(overlap/union>=.92,`${frame.sprite} silhouette IoU ${overlap/union}`);
    for(const azimuth of [1,2,3]){
      const {rgba}=render(model,atlas,{left:-36,top:-17,width:72,height:66},{azimuth,sy:32});
      assert(rgba.filter((a,i)=>i%4===3&&a===255).length>45,`${frame.sprite} yaw ${azimuth}`);
    }
  }
});
