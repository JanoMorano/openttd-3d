import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
import {joinSprites,traceMapObject} from './sprite-trace-export.mjs';
import {decodePNG} from './png-rgba.mjs';
import {render} from './iso-render.mjs';

const root='models/v2/OBJECT-CATALOG-20261101/all-export-10';
const {rows}=JSON.parse(readFileSync(root+'/catalog.json'));
const references={
  20:[3981,[[2651,3,3],[2663,0,15]]],
  32:[3981,[[2601,7,7],[2663,0,0]]],
  44:[3981,[[2633,0,0]]],
  47:[2634,[[2651,3,3]]],
  53:[2634,[[4982,6,10],[2663,0,15]]],54:[2634,[[4982,6,10],[2664,0,0]]],55:[2634,[[4982,6,10]]],
  57:[2649,[[2664,0,0],[2663,0,15]]],58:[2649,[[2663,0,15],[2664,15,0]]],
  59:[2649,[[2664,0,0],[2663,0,0]]],60:[2649,[[2663,0,0],[2664,15,0]]],
  61:[2634,[[4982,6,10],[2663,0,0],[2664,15,0]]],62:[2634,[[2663,0,0],[2663,0,15]]],
  63:[2634,[[2664,0,0],[2663,0,0],[2095,3,3]]],64:[2634,[[2664,0,0],[2095,3,3]]],
  66:[2634,[[2663,0,15],[2664,15,0]],[[5966,1,0,2]]],
  67:[2634,[[2663,0,15],[2664,0,0]],[[5966,1,0,2]]],68:[2634,[[2664,0,0]],[[5966,1,0,2]]],
  69:[2634,[[2095,3,3]]],70:[2634,[[2663,0,0],[2664,15,0]]],71:[2634,[],[[5968,0,0,0]]],72:[2634,[],[[5967,0,0,0]]],
};

for(const [number,[ground,solids,overlays=[]]] of Object.entries(references))test(`airport-tile-${number} keeps the original layers at their native anchors`,()=>{
  const id=`airport-tile-${number}`,trace=MAP_OBJECT_TRACES[id];
  assert(trace,'Missing layered proposal');
  const sprites=new Map(rows.find(row=>row.id===id).sprites.map(meta=>
    [meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  assert.equal(trace.ground,ground);
  assert.deepEqual(trace.components.map(({sprite,anchor:[x,z]})=>[sprite,x,z]),solids);
  assert.deepEqual(trace.groundOverlays??[],overlays);
  const {model,atlas}=traceMapObject(trace,id=>sprites.get(id),'atlas');
  assert.deepEqual(model.preview_bounds.map(([x,,z])=>[x,z]),[[0,0],[1,1]]);
  const posts=model.parts.filter(p=>p.name.includes('fence-post'));
  assert.equal(posts.length,solids.filter(([sprite])=>sprite===2663||sprite===2664).length*9);
  assert(posts.every(p=>p.positions.some(([,y])=>y===0)));
  for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
    const [sprite,x,y]=part.source_pixels[i],source=sprites.get(sprite);
    const pixel=atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4);
    assert.equal(pixel,source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
  }
  if(overlays.length){
    const source=joinSprites([[ground,0,0,0],...overlays].map(([sprite,x,z,y])=>({sprite:sprites.get(sprite),dx:2*(x-z),dy:x+z-y})));
    const [left,top]=source.meta.offset,{width,height}=source;
    const {rgba}=render({...model,parts:model.parts.filter(p=>p.name==='ground')},atlas,{left,top,width,height},{sy:32});
    let matching=0;
    for(let i=0;i<rgba.length;i+=4){
      if(rgba[i+3]!==255||source.rgba[i+3]!==255)continue;
      assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),`${id} pixel ${i/4}`);
      if(source.owner(i/4%width,Math.floor(i/4/width)).sprite.id!==ground)matching++;
    }
    assert(matching>20,'The overlay must remain visible on the tile');
  }
  if(solids.some(([sprite])=>sprite===4982)){
    const pad=model.parts.find(p=>p.name.includes('helipad'));
    assert(pad?.positions.some(([,y])=>y===0)&&pad.positions.some(([,y])=>y>0));
    assert(model.trace.components.find(c=>c.sprite===4982).silhouette_iou_read>=.90);
  }
  const tower=model.trace.components.find(c=>c.sprite===2651),office=model.trace.components.find(c=>c.sprite===2095);
  if(tower){
    assert(tower.silhouette_iou_read>=.925);
    assert(model.parts.some(p=>p.name.endsWith('control-deck')));
    assert.equal(model.parts.filter(p=>p.name.includes('control-aerial')).length,5);
  }
  if(office){
    assert(office.silhouette_iou_read>=.94);
    assert(model.parts.some(p=>p.name.endsWith('roof-access'))&&model.parts.some(p=>p.name.endsWith('roof-plant')));
    const walls=model.parts.find(p=>p.name.endsWith('office-windows'));
    for(let i=0;i<walls.positions.length;i+=4){
      if(walls.normals[i][1]!==0)continue;
      const [[u0,v0],,[u1,v1]]=walls.uv0.slice(i,i+4);
      const [left,top,right,bottom]=[u0*atlas.width,v0*atlas.height,u1*atlas.width,v1*atlas.height].map(Math.round);
      const height=(bottom-top)/atlas.scale;
      const start=top+Math.round(.15*height)*atlas.scale,end=top+Math.round(.30*height)*atlas.scale;
      for(let y=top;y<bottom;y++)for(let x=left;x<right;x++){
        const offset=(y*atlas.width+x)*4,[r,g,b]=atlas.rgba.subarray(offset,offset+3);
        assert.equal(r>g+11&&g>b+9,y>=start&&y<end,`${id} aligns the trim around all four walls`);
      }
    }
    const plant=model.parts.find(p=>p.name.endsWith('roof-plant'));
    for(let i=0;i<plant.positions.length;i+=4){
      const [x,y,z]=plant.normals[i];
      if(y!==0)continue;
      const [a,,c]=plant.uv0.slice(i,i+4);
      const [left,top,right,bottom]=[a[0]*atlas.width,a[1]*atlas.height,c[0]*atlas.width,c[1]*atlas.height].map(Math.round);
      const height=(bottom-top)/atlas.scale;
      const start=top+Math.round(.08*height)*atlas.scale,end=top+Math.round(.35*height)*atlas.scale;
      for(let v=top;v<bottom;v++)for(let u=left;u<right;u++){
        const offset=(v*atlas.width+u)*4,[r,g,b]=atlas.rgba.subarray(offset,offset+3);
        assert.equal(b>g+25&&g>r+16,v>=start&&v<end,`${id} roof plant has a level blue band on ${x}/${z}`);
        if(v>=start&&v<end)assert.equal(atlas.rgba.readUInt32BE(offset),x?0x64ace0ff:0x3878bcff);
      }
    }
    const bluePixels=(suffix,azimuth)=>{
      const {rgba}=render({parts:model.parts.filter(p=>p.name.endsWith(suffix))},atlas,
        {left:-40,top:-36,width:85,height:80},{azimuth,sy:32});
      return rgba.filter((r,i)=>i%4===0&&rgba[i+3]===255&&rgba[i+2]>rgba[i+1]+25&&rgba[i+1]>r+16).length;
    };
    for(let azimuth=0;azimuth<4;azimuth++){
      assert.equal(bluePixels('-office-roof',azimuth),0,id+' grey main roof');
      assert(bluePixels('-roof-plant',azimuth)>=8,id+' blue band belongs to the roof plant');
    }
  }
  const rooftop=model.trace.components.find(c=>c.sprite===2633);
  if(rooftop){
    assert(rooftop.silhouette_iou_read>=.95);
    const lights=model.parts.filter(p=>p.name.includes('heliport-light-'));
    assert.equal(lights.length,8);
    assert(lights.every(p=>Math.max(...p.positions.map(([,y])=>y))===1.875));
    for(let azimuth=0;azimuth<4;azimuth++){
      const {rgba}=render(model,atlas,{left:-36,top:-62,width:72,height:96},{azimuth,sy:32});
      assert(rgba.some((r,i)=>i%4===0&&r===240&&rgba[i+1]===208&&rgba[i+2]===0),id+' roof lights from '+azimuth);
    }
  }
});

const structures={
  19:{reference:[2650,0,2],fit:.927},21:{reference:[2652,1,0],fit:.945},
  22:{reference:[2653,3,3],fit:.94},23:{reference:[2654,3,0],fit:.965},
  24:{layers:[[2656,0,0,0],[2655,0,14,0]],fit:.96},
  25:{reference:[2659,11,7],fit:.99},26:{reference:[2660,7,2],fit:.955},
  27:{reference:[2661,2,3],fit:.955},28:{reference:[2662,8,0],fit:.935},
  43:{layers:[[2658,0,0,0],[2657,0,14,0]],fit:.96},
};

test('Country airfield retains separate textured terminal slices and their native grass',()=>{
  for(const [number,ground,sources] of [[33,2665,[2665]],[34,2666,[2666]],[35,2667,[2667,2668]]]){
    const id=`airport-tile-${number}`,trace=MAP_OBJECT_TRACES[id];
    assert(trace,id+' missing country airfield slice');
    const sprites=new Map(rows.find(row=>row.id===id).sprites.map(meta=>
      [meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
    assert.equal(trace.ground,ground,id);
    assert.deepEqual([...new Set(trace.components.map(c=>c.sprite))],sources,id);
    for(const {anchor} of trace.components)assert.deepEqual(anchor,[0,0],id);
    const {model,atlas}=traceMapObject(trace,id=>sprites.get(id),'atlas');
    const terminal=model.parts.filter(p=>p.name!=='ground');
    assert(terminal.some(p=>p.positions.some(([,y])=>y>.38)),id+' above-ground structure');
    if(number===35){
      assert(terminal.some(p=>p.name.endsWith('-control-cab')));
      assert(terminal.some(p=>p.name.endsWith('-water-tank')));
      assert.equal(terminal.filter(p=>p.name.includes('-tank-leg-')).length,4);
      for(const azimuth of [0,1,2,3]){
        const material=(suffix,predicate)=>{
          const parts=terminal.filter(p=>p.name.endsWith(suffix));
          const {rgba}=render({parts},atlas,{left:-48,top:-55,width:96,height:106},{sy:32,azimuth});
          return rgba.filter((r,i)=>i%4===0&&rgba[i+3]===255&&predicate(r,rgba[i+1],rgba[i+2])).length;
        };
        const blue=(r,g,b)=>b>r+15&&b>g+15;
        assert.equal(material('control-cab-roof',(r,g,b)=>Math.max(r,g,b)-Math.min(r,g,b)>20),0,'Concrete roof keeps its grey material');
        assert.equal(material('control-tower-cornice',blue),0,'The lower cornice does not borrow glass');
        assert(material('control-cab',blue)>40,'Glass remains visible in the cabin');
      }
    }
    for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
      const [source,x,y]=part.source_pixels[i],sprite=sprites.get(source);
      if(source===ground)assert.equal(trace.groundMask(x,y,sprite),part.name==='ground',part.name);
      assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
        sprite.rgba.readUInt32BE((y*sprite.width+x)*4),part.name);
    }
    for(const part of terminal.filter(p=>/^1-(terminal|entrance)-wing$/.test(p.name))){
      const ends=part.indices.filter((_,i)=>Math.abs(part.normals[part.indices[i-i%3]][2])>.99);
      const seen=new Map();
      assert.equal(ends.length,18,'Each brick gable contains three triangles');
      for(let i=0;i<ends.length;i+=3){
        const vertices=ends.slice(i,i+3);
        const colour=weights=>{
          const [u,v]=[0,1].map(k=>vertices.reduce((sum,n,j)=>sum+part.uv0[n][k]*weights[j],0));
          const at=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
          return atlas.rgba.readUInt32BE(at);
        };
        for(const weights of [[.33,.33,.34],[.2,.3,.5],[.6,.2,.2],[.2,.6,.2]]){
          const rgb=colour(weights),[r,g,b]=[rgb>>>24,rgb>>>16&255,rgb>>>8&255];
          assert(r>g+12&&g>b+6,`${id} ${part.name}: the gable must carry brick, not roof or glazing`);
        }
        if(part.normals[vertices[0]][2]>0)continue;
        for(const [j,vertex] of vertices.entries()){
          const key=part.positions[vertex].join(','),rgb=colour([0,1,2].map(n=>Number(n===j)));
          if(seen.has(key))assert.equal(rgb,seen.get(key),`${id} ${part.name}: gable textures must join across the triangulation`);
          seen.set(key,rgb);
        }
      }
    }
    const source=sprites.get(ground),{width,height}=source,[left,top]=source.meta.offset;
    const groundModel={parts:model.parts.filter(p=>p.name==='ground')};
    const {rgba}=render(groundModel,atlas,{left,top,width,height},{sy:32});
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const offset=(y*width+x)*4;
      if(rgba[offset+3]!==255)continue;
      if(source.rgba[offset+3]&&trace.groundMask(x,y,source)){
        assert.equal(rgba.readUInt32BE(offset),source.rgba.readUInt32BE(offset),`${id} native ground ${x}/${y}`);
      }else{
        const [r,g,b]=rgba.subarray(offset,offset+3);
        assert(g>=r-12&&g>b+8,`${id} inferred grass ${x}/${y}`);
      }
    }
    const slopes=terminal.filter(p=>/^1-(terminal|entrance)-wing$/.test(p.name)).map(p=>({...p,
      indices:p.indices.filter((_,i)=>p.normals[p.indices[i-i%3]][1]>.3),
    }));
    for(const azimuth of [0,1,2,3]){
      const {rgba}=render({...model,parts:terminal},atlas,{left:-50,top:-55,width:100,height:105},{azimuth,sy:32});
      assert(rgba.filter((a,i)=>i%4===3&&a===255).length>75,id+' quarter turn '+azimuth);
      const roof=render({parts:slopes},atlas,{left:-44,top:-36,width:86,height:85},{azimuth,sy:32});
      const tinted=roof.rgba.filter((r,i)=>i%4===0&&roof.rgba[i+3]===255&&
        Math.max(r,roof.rgba[i+1],roof.rgba[i+2])-Math.min(r,roof.rgba[i+1],roof.rgba[i+2])>30);
      assert.equal(tinted.length,0,id+' keeps wall colours off the roof at '+azimuth);
    }
  }
});

test('Country airfield roofs and walls share the same atlas edge across tile cuts',()=>{
  const tiles=new Map([33,34,35].map(number=>{
    const id=`airport-tile-${number}`,row=rows.find(row=>row.id===id);
    const sprites=new Map(row.sprites.map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
    return [number,traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas')];
  }));
  function edge(number,wing,band,end){
    const {model,atlas}=tiles.get(number),part=model.parts.find(p=>p.name===`1-${wing}`);
    const i=band*4;
    const [left,right]=end?[part.uv0[i+3],part.uv0[i+2]]:part.uv0.slice(i,i+2);
    const start=Math.round(left[0]*atlas.width),width=Math.round((right[0]-left[0])*atlas.width);
    const y=Math.round(left[1]*atlas.height)-(end?1:0);
    const offset=(y*atlas.width+start)*4;
    return atlas.rgba.subarray(offset,offset+width*4);
  }
  for(const [wing,from,to] of [['terminal-wing',34,33],['entrance-wing',35,34]]){
    for(let band=0;band<4;band++){
      assert(edge(from,wing,band,true).equals(edge(to,wing,band,false)),`${wing} surface ${band} should continue across ${from}–${to}`);
    }
  }
});

for(const [number,{reference,layers,fit}] of Object.entries(structures))test(`airport-tile-${number} exports its own registered structure and atlas`,()=>{
  const id=`airport-tile-${number}`,trace=MAP_OBJECT_TRACES[id],component=trace.components[0];
  if(layers)assert.deepEqual(component.layers,layers);
  else assert.deepEqual([component.sprite,...component.anchor],reference);
  const sprites=new Map(rows.find(row=>row.id===id).sprites.map(meta=>
    [meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  const {model,atlas}=traceMapObject(trace,id=>sprites.get(id),'atlas');
  assert(model.trace.components[0].silhouette_iou_read>=fit,id+' native silhouette');
  if(layers){
    function wallFace(name,normal){
      const wall=model.parts.find(part=>part.name===name);
      const i=wall.normals.findIndex(n=>n.every((v,k)=>v===normal[k]));
      const [[u0,v0],,[u1,v1]]=wall.uv0.slice(i,i+4);
      const page=[u0*atlas.width,v0*atlas.height,u1*atlas.width,v1*atlas.height].map(Math.round);
      return {page,x0:wall.positions[i][0],x1:wall.positions[i+1][0]};
    }
    const near=wallFace('1-near-wall',[0,0,1]),far=wallFace('1-far-wall',[0,0,-1]);
    const [sideX,sideY,sideEnd,sideTop]=near.page;
    const [rearX,rearY,rearEnd,rearTop]=wallFace('1-rear-wall',[-1,0,0]).page;
    assert.equal(rearTop-rearY,sideTop-sideY,`${id} aligns the full height of rear cladding`);
    const sample=(x,y)=>atlas.rgba.readUInt32BE((y*atlas.width+x)*4);
    const glass=colour=>{
      const r=colour>>>24,g=(colour>>>16)&255,b=(colour>>>8)&255;
      return b>r+14&&b>g+16&&Math.abs(r-g)<=14;
    };
    const sampleSide=({page:[left,bottom,right,top],x0,x1},x,y)=>{
      const u=(x-x0)/(x1-x0);
      return sample(Math.floor(left+u*(right-left)),Math.floor(bottom+y*(top-bottom)));
    };
    let glazing=0,mismatches=0;
    for(let v=0;v<30;v++)for(let u=0;u<50;u++){
      const x=.1+.75*(u+.5)/50,y=(v+.5)/30;
      const front=glass(sampleSide(near,x,y)),back=glass(sampleSide(far,x,y));
      glazing+=+(front||back);
      mismatches+=+(front!==back);
    }
    assert(glazing>100&&mismatches<glazing*.07,`${id} aligns opposite glazing in world X (${mismatches}/${glazing})`);
    const rearWindowRows=[];
    for(let y=0;y<rearTop-rearY;y++){
      const colours=new Set();
      for(let x=sideX;x<sideEnd;x++)colours.add(sample(x,sideY+y));
      for(let x=rearX;x<rearEnd;x++){
        const colour=sample(x,rearY+y);
        assert(colours.has(colour),`${id} rear texel ${x}/${y} has a donor at the same height`);
        if(glass(colour))rearWindowRows[y]=true;
      }
    }
    const rows=rearWindowRows.flatMap((glass,y)=>glass?[y]:[]);
    if(id==='airport-tile-43'){
      assert(rows[0]>(rearTop-rearY)*.20&&rows.at(-1)<(rearTop-rearY)*.60);
      assert.equal(rows.at(-1)-rows[0]+1,rows.length,'The rear has one continuous glazing height');
    }else assert.equal(rows.length,0,'The large hangar has plain rear cladding');
  }
  if(id==='airport-tile-24'){
    function roofPage(name){
      const roof=model.parts.find(part=>part.name===name);
      const [[u0,v0],,[u1,v1]]=roof.uv0.filter((_,vertex)=>roof.normals[vertex][1]>.3);
      return [u0*atlas.width,v0*atlas.height,u1*atlas.width,v1*atlas.height].map(Math.round);
    }
    const [nearX,nearY,nearEnd,nearBottom]=roofPage('1-roof-near');
    const [farX,farY,farEnd,farBottom]=roofPage('1-roof-far');
    assert.equal(farEnd-farX,nearEnd-nearX,'Both slopes use the full donor width');
    assert.equal(farBottom-farY,nearBottom-nearY);
    for(let y=0;y<nearBottom-nearY;y++)for(let x=0;x<nearEnd-nearX;x++){
      const near=((nearY+y)*atlas.width+nearX+x)*4;
      const far=((farY+y)*atlas.width+farEnd-1-x)*4;
      assert.equal(atlas.rgba.readUInt32BE(far),atlas.rgba.readUInt32BE(near),`roof texel ${x}/${y}`);
    }
  }
  if(id==='airport-tile-43'){
    const roof=model.parts.find(part=>part.name==='1-roof');
    const face=predicate=>({...roof,indices:roof.indices.filter((_,i)=>predicate(roof.normals[roof.indices[i-i%3]]))});
    const frame={left:-48,top:-55,width:96,height:106};
    const slopes=face(([,y])=>y>.3);
    for(const azimuth of [0,1,2,3]){
      const {rgba}=render({parts:[slopes]},atlas,frame,{sy:32,azimuth});
      const dyed=rgba.filter((r,i)=>i%4===0&&rgba[i+3]===255&&Math.max(r,rgba[i+1],rgba[i+2])-Math.min(r,rgba[i+1],rgba[i+2])>20);
      assert.equal(dyed.length,0,'The grey slopes do not borrow paint from the blue gable or brown walls');
    }
    const gables=face(([x])=>Math.abs(x)>.99);
    const {rgba}=render({parts:[gables]},atlas,frame,{sy:32});
    assert(rgba.some((r,i)=>i%4===0&&rgba[i+3]===255&&rgba[i+2]>r+15&&rgba[i+2]>rgba[i+1]+15),'The gable keeps its blue paint');
  }
  const ground=model.parts.find(p=>p.name==='ground');
  assert.deepEqual(ground.positions.map(([x,,z])=>[x,z]),[[0,0],[1,0],[1,1],[0,1]]);
  const allowed=new Set(layers?.map(([id])=>id)??[reference[0]]);
  for(const p of model.parts.filter(p=>p.name.startsWith('1-'))){
    for(const [i,[u,v]] of p.uv0.entries()){
      const [source,x,y]=p.source_pixels[i],img=sprites.get(source);
      assert(allowed.has(source));
      assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
        img.rgba.readUInt32BE((y*img.width+x)*4));
    }
  }
  for(const azimuth of [0,1,2,3]){
    const {rgba}=render({...model,parts:model.parts.filter(p=>p.name!=='ground')},atlas,
      {left:-52,top:-68,width:106,height:115},{azimuth,sy:32});
    assert(rgba.filter((a,i)=>i%4===3&&a===255).length>75,id+' quarter turn '+azimuth);
  }
});
