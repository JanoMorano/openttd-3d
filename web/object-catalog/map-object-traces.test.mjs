import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {mkdirSync,mkdtempSync,readFileSync} from 'node:fs';
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
import {PLASTIC_FOUNTAIN_TRACES} from './industry-plastic-fountain.mjs';
import {COAL_MINE_TRACES} from './industry-coal-mine.mjs';
import {traceMapObject,textureMaterialObject,slopedGroundObject} from './sprite-trace-export.mjs';
import {decodePNG} from './png-rgba.mjs';
import {describePreview,loadPreview} from './catalog-preview.js';
import {describeObject} from './assembly-source.js';
import {render} from './iso-render.mjs';
import {assembleAirportLayout} from './airport-layout-export.mjs';
import {cutTile} from './cut-tile.mjs';
import {engineClimates} from './blender/engine-climates.mjs';
import {turned} from './blender/vehicle.mjs';
import {trackMeshes,trackSprites} from './blender/tracks.mjs';
import {FRAMED,STRUCTURES,structureLayers} from './blender/structures.mjs';
import {POWER_STATION_TRACES} from './industry-power-station.mjs';
import {stages as nativeStages,buildingScore} from './blender/tile.mjs';
import {rowSprite,target as shapeTarget} from './blender/fit-shape.mjs';
import {sceneTiles} from './blender/scene.mjs';
import {COMPOSED,composedIndustry,composeIndustry,nativeLayouts} from './industry-layouts.mjs';
import {compileMapObject} from './compile-map-object.mjs';
import {modelBounds} from './assembly-model.js';
import {build} from './sprite-trace.mjs';

const root='models/v2/OBJECT-CATALOG-20261101/all-export-10';
const {rows}=JSON.parse(readFileSync(root+'/catalog.json'));
const spritesFor=id=>new Map(rows.find(row=>row.id===id).sprites.map(meta=>
  [meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));

// Tiles shaped in Blender carry meshes on one ground sprite; recipe tiles
// carry boxes and rings with a materialGround list. Same facts, two forms.
const tileGround=frame=>frame.materialGround??[[0,0,frame.ground]];
const partPoints=p=>p.rings?.flat()??p.faces?.flat()??[[p.x0,p.y0,p.z0],[p.x1,p.y1,p.z1]];
const extent=(parts,axis)=>{const v=parts.flatMap(partPoints).map(c=>c[axis]);return [Math.min(...v),Math.max(...v)];};
/** Separate solids in a part: faces that share corners belong together. */
const solids=parts=>{let groups=[];for(const f of parts.flatMap(p=>p.faces)){const keys=new Set(f.map(v=>v.map(c=>c.toFixed(3)).join()));
  const hit=groups.filter(g=>[...keys].some(k=>g.has(k)));groups=[...groups.filter(g=>!hit.includes(g)),new Set([...keys,...hit.flatMap(g=>[...g])])];}return groups.length;};

// Mines and the rig are one scene over many tiles (blender/scene.mjs): its
// parts by name, the native drawings under it, and its relief as built.
const RELIEF=/^(grass|rock|dirt|water|sand|blue-ground)/;
const sceneParts=frame=>Object.groupBy(frame.components.flatMap(c=>c.parts()),p=>p.name);
const heightsOf=parts=>{const v=parts.flatMap(partPoints).map(c=>c[1]);return [Math.min(...v),Math.max(...v)];};
const run=(from,length)=>Array.from({length},(_,i)=>from+i);
function checkScene(id,frame,sprites,tiles){
  const {model,atlas}=traceMapObject(frame,n=>sprites.get(n),'atlas');
  let up=0;
  for(const part of model.parts.filter(p=>RELIEF.test(p.name.replace(/^\d+-/,''))))for(let i=0;i<part.indices.length;i+=3){
    const [a,b,c]=part.indices.slice(i,i+3).map(k=>part.positions[k]),seen=((b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]))/2;
    assert(seen>-1e-9,`${id}: the relief always faces up`);up+=seen;
  }
  assert(Math.abs(up-tiles)<1e-3,`${id}: the relief covers all ${tiles} tiles once (${up})`);
  // Every opaque texel is a colour of the scene's own drawings.
  const palette=new Set(),collect=(rgba,visit)=>{for(let i=0;i<rgba.length;i+=4)if(rgba[i+3]===255)visit(rgba.readUInt32BE(i));};
  for(const n of frame.sources)collect(sprites.get(n).rgba,c=>palette.add(c));
  let foreign=0;collect(atlas.rgba,c=>{if(!palette.has(c))foreign++;});
  assert.equal(foreign,0,`${id}: only original pixels`);
  return {model,atlas};
}

test('Reserved fence slot has no model or UV work in the catalog',async()=>{
  const row=rows.find(row=>row.id==='scenery-fence_sprites-6');
  const entry=await compileMapObject(root,'unused',row,{});
  assert.equal(entry.status,'empty');
  assert.deepEqual(entry.sprites,[]);
  assert.deepEqual(entry.variants,[]);
  const preview=await describePreview(row,entry,()=>assert.fail('Empty rows require no model files'));
  assert.deepEqual(preview.variants,[]);
});

test('The bulldozer reuses all four source directions on one solid tracked vehicle',()=>{
  const id='effect-8',sprites=spritesFor(id),trace=MAP_OBJECT_TRACES[id];
  assert(trace?.material,'Expected a textured bulldozer proposal');
  assert.deepEqual(Object.keys(trace.nativeSprites).map(Number),[1416,1417,1418,1419]);
  const {model,atlas}=textureMaterialObject(trace,id=>sprites.get(id),'atlas');
  const tracks=model.parts.filter(part=>part.name.startsWith('track-'));
  assert.equal(tracks.length,2);
  assert(tracks.every(part=>Math.min(...part.positions.map(([,y])=>y))===0));
  const blade=model.parts.find(part=>part.name==='blade');
  assert(blade&&Math.min(...blade.positions.map(p=>p[2]))<Math.min(...tracks.flatMap(p=>p.positions.map(v=>v[2]))));
  const sources=new Set();
  for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
    const [sprite,x,y]=part.source_pixels[i],source=sprites.get(sprite);
    assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
      source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
    sources.add(sprite);
  }
  assert.deepEqual([...sources].sort(),[1416,1417,1418,1419]);
});

test('Both submarines preserve their exposed sail, periscope and four OpenGFX source directions',()=>{
  for(const [id,base] of [['disaster-13',3910],['disaster-14',3914]]){
    const sprites=spritesFor(id),trace=MAP_OBJECT_TRACES[id],large=base===3914;
    assert(trace?.material,`${id} should have a textured submarine proposal`);
    assert.deepEqual(Object.keys(trace.nativeSprites).map(Number),[base,base+1,base+2,base+3]);
    const {model,atlas}=textureMaterialObject(trace,id=>sprites.get(id),'atlas');
    const sail=model.parts.find(part=>part.name==='sail'), scope=model.parts.find(part=>part.name==='periscope');
    const waterline=model.parts.find(part=>part.name==='waterline');
    const height=part=>Math.max(...part.positions.map(([,y])=>y));
    assert(waterline&&sail&&scope&&height(waterline)<height(sail)&&height(sail)<height(scope));
    assert.equal(model.parts.some(part=>part.name.startsWith('antenna-lattice')),large);
    assert.equal(Math.min(...model.parts.flatMap(p=>p.positions.map(([,y])=>y))),0);
    const sources=new Set();
    for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
      const [sprite,x,y]=part.source_pixels[i],sample=sprites.get(sprite);
      assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
        sample.rgba.readUInt32BE((y*sample.width+x)*4),part.name);
      sources.add(sprite);
    }
    assert.deepEqual([...sources].sort(),[base,base+1,base+2,base+3]);
  }
});

test('Both UFOs have solid discs and the scout has two native lamp states',()=>{
  for(const [id,count] of [['disaster-2',2],['disaster-9',1]]){
    const trace=MAP_OBJECT_TRACES[id];
    assert(trace,`${id} should have a textured UFO proposal`);
    const poses=trace.frames??[{}];
    assert.equal(poses.length,count);
    const variants=poses.map(frame=>{
      const recipe={...trace,...frame};
      assert.equal(typeof recipe.material,'function');
      const load=id=>({id,...decodePNG(readFileSync(`${root}/sprites/0/${id}.png`))});
      return textureMaterialObject(recipe,load,'atlas');
    });
    const {model,atlas}=variants[0],hull=model.parts.find(p=>p.name==='hull');
    assert(hull&&new Set(hull.positions.map(v=>v[1])).size>=3);
    const alpha=azimuth=>render(model,atlas,{left:-22,top:-10,width:44,height:60},{sy:32,azimuth}).rgba.filter((_,i)=>i%4===3);
    for(const angle of [1,2,3])assert.deepEqual(alpha(angle),alpha(0),id);
    if(count===2){
      assert.deepEqual(variants[1].model.parts.map(p=>p.positions),model.parts.map(p=>p.positions));
      assert(!variants[1].atlas.rgba.equals(atlas.rgba));
    }
  }
});

test('Airframes have opposed wings or a tail boom and the rotor has three distinct poses',()=>{
  for(const id of ['disaster-4','disaster-6','disaster-8','disaster-11']){
    const trace=MAP_OBJECT_TRACES[id],rotor=id==='disaster-8';
    assert(trace,`${id} should have an authored airframe or rotor`);
    const frames=trace.frames??[{}];
    assert.equal(frames.length,rotor||id==='disaster-6'?3:1);
    const models=frames.map(pose=>textureMaterialObject({...trace,...pose},id=>({id,...decodePNG(readFileSync(`${root}/sprites/0/${id}.png`))}),'atlas').model);
    const names=models[0].parts.map(p=>p.name);
    if(rotor){
      assert.deepEqual(frames.map(f=>f.sources[0]),[3902,3903,3904]);
      const positions=models.map(m=>JSON.stringify(m.parts.filter(p=>p.name.startsWith('blade')).map(p=>p.positions)));
      assert.equal(new Set(positions).size,3);
    }else if(id==='disaster-6'){
      assert(names.includes('cab')&&names.includes('tail-boom')&&names.includes('rotor-seat')&&names.includes('blade-right'));
    }else{
      assert(names.includes('wing-left')&&names.includes('wing-right')&&names.includes('fuselage'));
    }
  }
});

test('Rotor blade UV follows its span through shared vertices in every native pose',()=>{
  const load=id=>({id,...decodePNG(readFileSync(`${root}/sprites/0/${id}.png`))});
  for(const id of ['disaster-6','disaster-8']){
    const trace=MAP_OBJECT_TRACES[id];
    for(const frame of trace.frames){
      const {model,atlas}=textureMaterialObject({...trace,...frame},load,'atlas');
      const hub=model.parts.find(p=>p.name==='hub');
      const colour=([u,v])=>atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4);
      for(const blade of model.parts.filter(p=>p.name.startsWith('blade-'))){
        const shared=new Map();
        for(const [i,position] of blade.positions.entries()){
          const key=position.join(','),uv=blade.uv0[i];
          if(shared.has(key))assert.deepEqual(uv,shared.get(key),`${id} ${frame.label} blade seam`);
          else shared.set(key,uv);
        }
        assert(new Set([...shared.values()].map(colour)).size>=2,'The blade keeps its own spanwise paint');
        assert.notDeepEqual(hub.source_pixels[0],blade.source_pixels[0],'The hub uses its own centre pixels');
        const {sprite,strip}=frame.material(blade.name,[0,1,0]),source=load(sprite);
        const [x,z]=strip.from,dx=strip.to[0]-x,dz=strip.to[1]-z;
        const projected=blade.positions.map(([px,,pz],i)=>({i,along:(px*16-x)*dx+(pz*16-z)*dz}));
        projected.sort((a,b)=>a.along-b.along);
        for(const [vertex,[sx,sy]] of [[projected[0],strip.pixels[0]],[projected.at(-1),strip.pixels.at(-1)]]){
          assert.equal(colour(blade.uv0[vertex.i]),source.rgba.readUInt32BE((sy*source.width+sx)*4),'Original paint from root to tip');
        }
      }
    }
  }
});

test('Aircraft paint follows shared geometric axes across adjacent faces',()=>{
  const load=id=>({id,...decodePNG(readFileSync(`${root}/sprites/0/${id}.png`))});
  for(const [object,sprite,names,underside] of [
    ['disaster-6',3922,['body','cab','tail-boom','skid-left','skid-right'],-.42],
    ['disaster-11',3921,['fuselage','wing-left','wing-right'],-.45],
  ]){
    const trace=MAP_OBJECT_TRACES[object],source=load(sprite);
    for(const frame of trace.frames??[trace]){
      const {model,atlas}=textureMaterialObject({...trace,...frame},load,'atlas');
      const faces=build(frame.parts());
      for(const name of names){
        const {positions,uv0,source_pixels}=model.parts.find(p=>p.name===name);
        const axis=name.startsWith('wing-')?0:2;
        const stations=new Map();
        let vertex=0;
        for(const face of faces.filter(f=>f.part===name)){
          const [,y]=face.normal,side=name==='cab'?'glass':y>.45?'top':y<underside?'base':'side';
          for(const _ of face.corners){
            const station=`${side}/${positions[vertex][axis]}`,uv=uv0[vertex];
            if(stations.has(station))assert.deepEqual(uv,stations.get(station),`${name} paint at ${station}`);
            else stations.set(station,uv);
            const [id,sx,sy]=source_pixels[vertex++];
            assert.equal(id,sprite);
            const offset=(Math.floor(uv[1]*atlas.height)*atlas.width+Math.floor(uv[0]*atlas.width))*4;
            assert.equal(atlas.rgba.readUInt32BE(offset),source.rgba.readUInt32BE((sy*source.width+sx)*4));
          }
        }
      }
    }
  }
});

test('SkyRanger material patches keep the painted brightness of each surface',()=>{
  const trace=MAP_OBJECT_TRACES['disaster-11'],sprite=spritesFor('disaster-11').get(3921);
  for(const [part,normal,low,high] of [
    ['wing-left',[0,1,0],200,245],['fuselage',[0,1,0],180,245],
    ['fuselage',[1,0,0],100,165],['fuselage',[0,-1,0],55,95],
    ['tail-fin',[1,0,0],30,80],['cockpit',[0,1,0],10,55],
  ]){
    const {rect,strip}=trace.material(part,normal);
    const pixels=strip?.pixels??Array.from({length:rect[2]*rect[3]},(_,i)=>[rect[0]+i%rect[2],rect[1]+Math.floor(i/rect[2])]);
    for(const [col,row] of pixels){
      const offset=(row*sprite.width+col)*4;
      const [r,g,b,a]=sprite.rgba.subarray(offset,offset+4),light=(r+g+b)/3;
      assert(a===255&&light>=low&&light<=high,`${part} sampled ${light} at ${col}/${row}`);
    }
  }
});

test('The airship uses three native poses with an open shell on the wreck',()=>{
  const trace=MAP_OBJECT_TRACES['disaster-0'];
  assert(trace?.frames,'Expected a staged airship');
  assert.deepEqual(trace.frames.map(f=>f.sources[0]),[3905,3906,3907]);
  const variants=trace.frames.map(pose=>textureMaterialObject({...trace,...pose},
    id=>({id,...decodePNG(readFileSync(`${root}/sprites/0/${id}.png`))}),'atlas').model);
  assert(variants[0].parts.some(p=>p.name==='envelope'));
  assert.notDeepEqual(variants[0].preview_bounds,variants[1].preview_bounds);
  assert(variants[2].parts.some(p=>p.name==='opened-shell'));
  assert(!variants[2].parts.some(p=>p.name==='envelope'));
});

test('Native particle frames have spatial depth and preserve the original pixels from the source angle',async()=>{
  const range=(start,count)=>Array.from({length:count},(_,i)=>start+i);
  const groups=new Map([[0,range(3701,8)],[1,range(3079,5)],[2,range(3073,6)],[3,range(3084,6)],
    [4,range(2040,5)],[5,range(3709,14)],[6,range(3737,4)],[7,range(3725,12)],
    [9,[...range(4751,3),...range(4748,3),...range(4755,3),...range(4758,5)]],[10,range(2040,5)],[11,range(2040,5)]]);
  for(const [kind,expected] of groups){
    const id=`effect-${kind}`;
    const trace=MAP_OBJECT_TRACES[id];
    assert(trace?.frames,`${id} should have volumetric particle frames`);
    assert.deepEqual(trace.frames.map(f=>f.particle),expected);
  }
  const {voxelParticle}=await import('./particle-volume.mjs');
  for(const [kind,expected] of groups){
    const id=`effect-${kind}`,trace=MAP_OBJECT_TRACES[id],sprites=spritesFor(kind===10?'effect-4':id);
    for(const [i,sprite] of expected.entries()){
      const source=sprites.get(sprite);
      const {model,atlas}=voxelParticle(source,'atlas');
      const [left,top]=source.meta.offset;
      const frame={left,top:top+16,width:source.width,height:source.height};
      assert.deepEqual(render(model,atlas,frame,{sy:32}).rgba,source.rgba,id+' '+trace.frames[i].label);
      assert(model.trace.max_depth>0);
      for(const azimuth of [1,2,3]){
        const side=render(model,atlas,{left:-128,top:-128,width:256,height:256},{sy:32,azimuth});
        assert(side.rgba.some((value,j)=>j%4===3&&value),`${id} must have a visible side at ${azimuth}`);
      }
    }
  }
});

test('Sparse particle frames keep their spread through both side views',async()=>{
  const {voxelParticle}=await import('./particle-volume.mjs');
  const examples=[[0,3708],[1,3083],[2,3078],[3,3089],[4,2044],[5,3722],
    [6,3740],[7,3736],[9,4762],[10,2044],[11,2044]];
  for(const [kind,sprite] of examples){
    const id=`effect-${kind}`,source=spritesFor(kind===10?'effect-4':id).get(sprite);
    const {model,atlas}=voxelParticle(source,'atlas');
    const frame={left:-96,top:-96,width:192,height:192};
    const coverage=[];
    for(const azimuth of [1,3]){
      const side=render(model,atlas,frame,{azimuth,sy:32});
      const columns=new Set();
      let occupied=0;
      for(let i=3;i<side.rgba.length;i+=4)if(side.rgba[i]){
        columns.add(((i-3)/4)%frame.width);
        occupied++;
      }
      assert(columns.size>=Math.ceil(source.width*.5),`${id} collapses to ${columns.size}/${source.width} columns at ${azimuth*90}°`);
      coverage.push(occupied);
    }
    assert(Math.max(...coverage)<2*Math.min(...coverage),`${id} has a stretched profile at one of the side angles`);
  }
});

test('Particle and rotor previews hold the camera steady as their geometry changes',async()=>{
  const output=mkdtempSync('build/v2/animated-framing-test-');
  for(const dir of ['meshes','atlases'])mkdirSync(`${output}/${dir}`);
  const lock=JSON.parse(readFileSync('tools/world3d/opengfx-8.0.lock.json'));
  for(const id of ['effect-5','disaster-6','disaster-8']){
    const row=rows.find(row=>row.id===id);
    const entry=await compileMapObject(root,output,row,lock);
    const models=entry.variants.map(({file})=>JSON.parse(readFileSync(`${output}/${file}`)));
    const bounds=models.map(modelBounds);
    assert(bounds.some(b=>JSON.stringify(b)!==JSON.stringify(bounds[0])),id);
    const shared=[Math.min,Math.max].map((fn,end)=>bounds[0][end].map((_,axis)=>fn(...bounds.map(b=>b[end][axis]))));
    for(const model of models)assert.deepEqual(model.preview_bounds,shared,id);
  }
});

test('Airborne shadows project the native mask onto the ground and darken it by one quarter',async()=>{
  for(const [id,sprite] of [[1,3905],[3,3908],[5,3918],[7,3922],[10,3920],[12,3921]]){
    const key=`disaster-${id}`,trace=MAP_OBJECT_TRACES[key];
    assert.equal(trace?.shadow,sprite,`${key} should use the native shadow mask`);
    const {groundShadow}=await import('./projected-shadow.mjs');
    const source=spritesFor(key).get(sprite);
    const {model,atlas}=groundShadow(source,'atlas');
    assert.equal(model.shadow_opacity,.25);
    assert(model.parts.every(p=>p.positions.every(([,y])=>y===0)));
    const [left,top]=source.meta.offset;
    const frame={left,top:top+16,width:source.width,height:source.height};
    const view=render(model,atlas,frame,{sy:32});
    assert.deepEqual(view.rgba.filter((_,i)=>i%4===3),source.rgba.filter((_,i)=>i%4===3),key);
  }
});

test('The oil rig keeps its native 2 by 3 water footprint and distinct construction geometry',()=>{
  const trace=MAP_OBJECT_TRACES['industry-5'];
  assert(trace?.frames,'Expected an authored oil rig');
  assert.deepEqual(trace.frames.map(f=>f.sources.slice(1).sort()),[[2096,2097,2098,2099],[2103,2104,2105],[2100,2101,2102]]);
  const sprites=spritesFor('industry-5');
  const [finished,piles,buildStage]=trace.frames.map(frame=>{checkScene('industry-5',frame,sprites,6);return sceneParts(frame);});
  for(const stage of [finished,piles,buildStage]){
    // Each leg is a shaft with a wider head: four shafts stand in the water.
    assert.equal(solids(stage.leg.map(p=>({faces:p.faces.filter(f=>f.some(v=>v[1]<=0))}))),4);
    assert.deepEqual(heightsOf(stage.water),[0,0]);
    assert(heightsOf(stage.leg)[0]<=0,'The legs reach the water');
  }
  assert.deepEqual(Object.keys(piles).sort(),['leg','water']);
  assert(buildStage.ecrane&&buildStage.deck1&&!buildStage.derrick&&!buildStage.heli);
  assert(finished.derrick&&!finished.ecrane);
  assert(heightsOf(finished.heli)[0]>heightsOf(finished.truss)[1],'The helipad stands clear above the deck');
});

test('Oil wells retain both native footprints, construction and the 12-step rocking cycle',async()=>{
  const id='industry-11',trace=MAP_OBJECT_TRACES[id];
  assert(trace?.frames,'Expected an individually authored oil-well proposal');
  const layouts=[[0,0,1,0,2,0,0,1,0,2],[0,0,1,0,1,1,2,2,2,3]];
  const cycle=[2174,2175,2176,2177,2178,2179,2179,2178,2177,2176,2175,2174];
  assert.equal(trace.frames.length,28);
  for(const [layout,xy] of layouts.entries()){
    const poses=trace.frames.slice(layout*14,(layout+1)*14);
    const ground=sprite=>Array.from({length:5},(_,i)=>[16*xy[i*2+1],16*xy[i*2],sprite]);
    const [idle,building,...moving]=poses;
    assert.deepEqual(building.materialGround,ground(2022));
    assert.deepEqual(building.parts(),[]);
    assert.deepEqual(idle.materialGround,ground(2173));
    assert.deepEqual(moving.map(phase=>phase.sources.at(-1)),cycle);
    const fixed=pose=>pose.parts().filter(p=>['support','motor','pivot','base'].includes(p.name));
    const movingHead=pose=>pose.parts().filter(p=>p.name==='horsehead');
    assert.equal(movingHead(idle).length,5);
    assert(fixed(idle).length>5,'Every pump has a separate frame, pivot and motor');
    for(const frame of moving){
      assert.deepEqual(frame.materialGround,idle.materialGround);
      assert.deepEqual(fixed(frame),fixed(idle));
    }
    const headHeight=pose=>Math.max(...movingHead(pose)[0].rings.flat().map(([,y])=>y));
    const heights=moving.slice(0,6).map(headHeight);
    assert(heights.every((y,i)=>!i||y<heights[i-1]),'The head lowers through six distinct poses');
    assert.deepEqual(movingHead(moving[0]),movingHead(idle));
  }
  for(const [index,sources] of [[29,[2174,2022]],[30,cycle.slice(0,4)],[31,cycle.slice(4,8)],[32,cycle.slice(8)]]){
    const tile=MAP_OBJECT_TRACES[`industry-tile-${index}`];
    assert(tile?.frames,`Expected close-up of oil-well tile ${index}`);
    assert.deepEqual(tile.frames.map(f=>f.sources.at(-1)),sources);
    for(const frame of tile.frames){
      assert.equal(frame.materialGround.length,1);
      if(frame.sources.includes(2022))assert.deepEqual(frame.parts(),[]);
      else{
        const samePose=trace.frames.find(p=>p.sources.at(-1)===frame.sources.at(-1));
        assert.deepEqual(frame.parts(),samePose.parts().slice(0,frame.parts().length));
      }
    }
  }

  const output=mkdtempSync('build/v2/oil-well-test-');
  for(const dir of ['meshes','atlases'])mkdirSync(`${output}/${dir}`);
  const lock=JSON.parse(readFileSync('tools/world3d/opengfx-8.0.lock.json'));
  const entry=await compileMapObject(root,output,rows.find(r=>r.id===id),lock);
  assert.equal(entry.status,'authored-object');
  assert.deepEqual(entry.sprites.map(s=>s.id),[2022,2173,2174,2175,2176,2177,2178,2179]);
  const {variants}=entry;
  const first=JSON.parse(readFileSync(`${output}/${variants[0].file}`));
  for(const [i,{file,texture_file,patches}] of variants.entries()){
    const model=JSON.parse(readFileSync(`${output}/${file}`));
    assert.deepEqual(model.preview_bounds,first.preview_bounds);
    assert.equal(model.parts.filter(part=>part.name==='ground').length,5);
    assert.equal(model.parts.some(part=>part.name==='horsehead'),i%14!==1);
    const atlas=decodePNG(readFileSync(`${output}/${texture_file}`));
    const source=new Map(patches.map(p=>[p.source_sprite,decodePNG(readFileSync(`${root}/${p.source_file}`))]));
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],image=source.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),image.rgba.readUInt32BE((y*image.width+x)*4),part.name);
    }
  }
});

test('The temperate bank joins both native tiles into one roof and entrance',()=>{
  const trace=MAP_OBJECT_TRACES['industry-12'];
  assert(trace?.frames,'Expected an individually authored temperate bank');
  const [finished,construction]=trace.frames;
  assert.deepEqual(finished.materialGround,[[0,0,2182],[0,16,2183]]);
  assert.deepEqual(construction.materialGround,[[0,0,2022],[0,16,2022]]);
  assert.deepEqual(finished.parts(),construction.parts(),'Construction uses the same superstructure');
  assert(finished.parts().some(p=>p.name==='entrance'&&p.z0<16&&p.z1>16),'The portal must span both native tiles');
  assert.equal(finished.parts().filter(p=>p.name==='glazed-roof').length,3);
  for(const [i,nativeId] of [58,59].entries()){
    const tile=MAP_OBJECT_TRACES[`industry-tile-${nativeId}`];
    assert.deepEqual(tileGround(tile.frames[0]),[[0,0,2182+i]]);
    assert.deepEqual(tileGround(tile.frames[1]),[[0,0,2022]]);
    // Both halves of the portal roof reach the shared edge at one height.
    const portal=tile.frames[0].parts().filter(p=>p.name==='centreroof');
    assert.equal(portal.length,1);
    const [z0,z1]=extent(portal,2);
    assert(z0>=0&&z1<=16&&Math.abs(i?z0:16-z1)<.01);
    assert.deepEqual(extent(portal,1).map(Math.round),[21,22]);
  }
  const sprites=spritesFor('industry-12');
  const {model,atlas}=textureMaterialObject({...trace,...finished},id=>sprites.get(id),'atlas');
  for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
    const [sprite,x,y]=part.source_pixels[i],source=sprites.get(sprite),at=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
    assert.equal(atlas.rgba.readUInt32BE(at),source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
  }
  for(const azimuth of [0,1,2,3]){
    const view=render(model,atlas,{left:-105,top:-55,width:210,height:140},{azimuth,sy:32});
    assert(view.rgba.filter((a,i)=>i%4===3&&a===255).length>1450);
  }
});

test('The arctic and tropical bank keeps its shared portal, parapet and developed paving',()=>{
  const trace=MAP_OBJECT_TRACES['industry-16'];
  assert(trace?.frames,'Expected a separate authored arctic and tropical bank');
  const [finished,construction]=trace.frames;
  assert.deepEqual(finished.materialGround,[[0,0,2184],[0,16,2185]]);
  assert.deepEqual(construction.materialGround,[[0,0,2022],[0,16,2022]]);
  assert.deepEqual(finished.parts(),construction.parts());
  const parts=finished.parts(),portal=parts.find(p=>p.name==='glass'),pilasters=parts.filter(p=>p.name==='stone-column');
  assert(portal.z0<16&&portal.z1>16&&portal.y1-portal.y0>20);
  assert.equal(pilasters.length,4);
  assert(pilasters.every(p=>p.x0>portal.x1),'Columns project in front of the glazing');
  for(const [i,tile] of [89,90].entries()){
    const [done,bare]=MAP_OBJECT_TRACES[`industry-tile-${tile}`].frames;
    assert.deepEqual(tileGround(done),[[0,0,2184+i]]);
    assert.deepEqual(tileGround(bare),[[0,0,2022]]);
    // Both halves of the glazed centre reach the shared edge with one section.
    const centre=done.parts().filter(p=>p.name==='centre'),[z0,z1]=extent(centre,2);
    assert(Math.abs(i?z0:16-z1)<.01);
    assert.deepEqual([...extent(centre,0),...extent(centre,1)].map(v=>+v.toFixed(2)),[.5,8.5,0,23.6]);
  }
  const sprites=spritesFor('industry-16');
  const {model,atlas}=textureMaterialObject({...trace,...finished},id=>sprites.get(id),'atlas');
  for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
    const [sprite,x,y]=part.source_pixels[i],source=sprites.get(sprite),at=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
    assert.equal(atlas.rgba.readUInt32BE(at),source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
  }
});

test('Food processing plants assemble both native layouts with separately textured construction phases',()=>{
  const trace=MAP_OBJECT_TRACES['industry-13'];
  assert(trace?.frames,'Expected an individually authored food processing plant');
  const sprites=spritesFor('industry-13');
  const native=readFileSync('src/table/build_industry.h','utf8');
  assert.equal(trace.frames.length,6);
  for(const [layout,size] of [[0,12],[1,14]]){
    const [finished,frame,foundations]=trace.frames.slice(layout*3,layout*3+3);
    assert.deepEqual(finished.sources,[2022,2190,2193,2196,2199]);
    assert.deepEqual(frame.sources,[2022,2189,2192,2195,2198]);
    assert.deepEqual(foundations.sources,[2022,2188,2191,2194,2197]);
    assert.deepEqual(finished.materialGround,frame.materialGround);
    assert.deepEqual(frame.materialGround,foundations.materialGround);
    assert.equal(new Set(finished.materialGround.map(tile=>tile.join(','))).size,size);
    const table=native.split(`_tile_table_food_process_${layout} {`)[1].split('};')[0];
    const tiles=[...table.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)].map(([,x,y])=>[16*Number(y),16*Number(x),2022]);
    assert.deepEqual(finished.materialGround,tiles);
    const parts=finished.parts();
    assert(parts.some(p=>p.name==='60-roof'&&p.kind==='gable'));
    assert(parts.some(p=>p.name==='61-chimney'));
    assert(parts.some(p=>p.name==='62-ladder'));
    assert(parts.some(p=>p.name==='63-load'));
    assert(!frame.parts().some(p=>['60-roof','61-chimney','62-ladder'].includes(p.name)));
    assert(foundations.parts().some(p=>p.name==='60-frame'));
    assert(!foundations.parts().some(p=>p.name==='63-wall'));
    for(const phase of [finished,frame,foundations]){
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      assert.equal(model.parts.filter(part=>part.name==='ground').length,size);
      for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[i],source=sprites.get(id),at=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
      }
    }
  }
  for(const id of [60,61,62,63]){
    const tile=MAP_OBJECT_TRACES[`industry-tile-${id}`];
    assert.deepEqual(tile.frames.map(f=>f.sources.at(-1)),[2190,2189,2188].map(n=>n+3*(id-60)));
    for(const f of tile.frames)assert.deepEqual(tileGround(f),[[0,0,2022]]);
  }
});

test('Paper mill follows its native 12-tile layout and four states, including empty building layers',()=>{
  const trace=MAP_OBJECT_TRACES['industry-14'];
  assert(trace?.frames,'Expected an individually authored paper mill');
  const nativeLayout=readFileSync('src/table/build_industry.h','utf8').split('_tile_table_paper_mill_0 {')[1].split('};')[0];
  const tiles=[...nativeLayout.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)].map(([,x,z])=>[16*Number(z),16*Number(x),2022]);
  const nativeDraw=readFileSync('src/table/industry_land.h','utf8').split('_industry_draw_tile_data')[1].split('};')[0]
    .split('\n').filter(line=>line.trimStart().startsWith('M('));
  const sprites=spritesFor('industry-14');
  assert.equal(trace.frames.length,4);
  for(const [i,phase] of trace.frames.entries()){
    assert.deepEqual(phase.materialGround,tiles);
    const stage=[3,0,1,2][i];
    for(let id=64;id<=71;id++){
      const sprite=parseInt(nativeDraw[id*4+stage].split(',')[2],16);
      const tile=MAP_OBJECT_TRACES[`industry-tile-${id}`].frames[i];
      assert.deepEqual(tile.sources,sprite?[2022,sprite]:[2022]);
      assert.equal(tile.parts().length===0,sprite===0);
    }
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    assert.equal(model.parts.filter(part=>part.name==='ground').length,12);
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],source=sprites.get(id),at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),source.rgba.readUInt32BE((y*source.width+x)*4),part.name);
    }
  }
  const done=trace.frames[0].parts();
  assert(done.some(p=>p.name==='65-canopy')&&done.some(p=>p.name==='67-pipe'));
  assert(done.some(p=>p.name==='69-roll')&&done.some(p=>p.name==='71-log'));
  const initial=trace.frames[1].parts();
  assert(initial.every(p=>p.name.startsWith('64-')||p.name.startsWith('66-')));
});

test('Gold mine keeps a continuous 16-tile excavation and adds working equipment only in the final state',()=>{
  const trace=MAP_OBJECT_TRACES['industry-15'],sprites=new Map([...spritesFor('industry-tile-88'),...spritesFor('industry-15')]);
  assert(trace?.frames,'Expected an individually authored gold mine');
  const [finished,excavation,roofed]=trace.frames.map(sceneParts);
  assert(trace.frames[0].sources.includes(2263));
  for(const [i,phase] of [[1,excavation],[2,roofed]]){
    assert(!Object.keys(phase).some(name=>/^(wheel|tower|conveyor|chute-(a|level|slope)|stay)/.test(name)));
    assert(!trace.frames[i].sources.includes(2263));
  }
  for(const name of ['wheel-front','tower-legs','conveyor','chute-slope'])assert(finished[name],name);
  assert(!Object.keys(excavation).some(name=>name.endsWith('-roof'))&&roofed['hall-roof']);
  for(const frame of trace.frames)checkScene('industry-15',frame,sprites,16);
  for(const phase of [finished,excavation,roofed]){
    assert(heightsOf(phase.dirt)[0]<=-8,'The floor is recessed below the rim');
    assert(phase.water,'The pond lies in the pit');
  }
  // Tile 88 is tile 79 with three wheel drawings: one shape, three textures.
  const machine=MAP_OBJECT_TRACES['industry-tile-88'].frames;
  assert.deepEqual(machine.map(f=>f.sources.filter(n=>n>=2263&&n<=2265)),[[2263],[2264],[2265]]);
  const cuts=machine.map(({cutTile:c})=>cutTile(traceMapObject(c.scene,n=>sprites.get(n),'atlas'),c.x,c.z,'atlas'));
  const shape=c=>c.model.parts.map(p=>[p.name,p.positions]);
  for(const cut of cuts)assert.deepEqual(shape(cut),shape(cuts[0]));
  assert.equal(new Set(cuts.map(c=>createHash('sha256').update(c.atlas.rgba).digest('hex'))).size,3);
  assert(cuts[0].model.parts.some(p=>/wheel-front/.test(p.name)));
});

test('Diamond mine keeps its fenced rock basin separate from the staged headframe',()=>{
  const trace=MAP_OBJECT_TRACES['industry-17'],sprites=spritesFor('industry-17');
  assert(trace?.frames,'Expected an individually authored diamond mine');
  assert.equal(trace.frames.length,3);
  // Sprites 2288 and 2279 carry a building; the game draws bare soil 2022 under them.
  for(const [i,first] of [[0,2284],[1,2266],[2,2275]]){
    assert.deepEqual(trace.frames[i].sources.filter(n=>n!==2022).sort(),run(first,9));
    checkScene('industry-17',trace.frames[i],sprites,9);
  }
  const [finished,initial,building]=trace.frames.map(sceneParts);
  assert(!Object.keys(initial).some(name=>/^(hall|winder|wheel|leg|stay)/.test(name)));
  assert(building['hall-wall-a']&&!building['hall-roof']&&!building.wheel);
  assert(finished.wheel&&finished.stay&&finished['hall-roof']);
  for(const phase of [finished,initial,building]){
    assert(phase['fence-post']&&phase['fence-rail']);
    assert.deepEqual(heightsOf(phase.sand),[0,0]);
    assert(heightsOf(phase.rock)[0]<=-8&&heightsOf(phase.rock)[1]>=24,'A pit and the rock mound beside it');
  }
  for(let id=91;id<=99;id++)assert.equal(MAP_OBJECT_TRACES[`industry-tile-${id}`].frames.length,3);
});

function facePixels(part,offset,atlas){
  const [u0,v0]=part.uv0[offset],[u1,v1]=part.uv0[offset+2];
  const [x0,x1]=[u0,u1].map(u=>Math.round(u*atlas.width));
  const [y0,y1]=[v0,v1].map(v=>Math.round(v*atlas.height));
  return Array.from({length:y1-y0},(_,y)=>Array.from({length:x1-x0},(_,x)=>
    atlas.rgba.readUInt32BE(((y0+y)*atlas.width+x0+x)*4)));
}

test('Tropical plantations keep the native rows of soil and use simple distinct tree forms',()=>{
  for(const [id,tile,top] of [['industry-19','industry-tile-116',2342],['industry-20','industry-tile-117',2343]]){
    const trace=MAP_OBJECT_TRACES[id];
    assert(trace?.frames,'Expected a hand-authored plantation');
    const [finished,initial]=trace.frames;
    assert.equal(trace.frames.length,2);
    assert.deepEqual(finished.sources,[2341,top]);
    assert.deepEqual(initial.sources,[2341]);
    assert.deepEqual(finished.materialGround,Array.from({length:20},(_,i)=>[16*(i%4),16*Math.floor(i/4),2341]));
    assert.equal(initial.parts().length,0);
    const parts=MAP_OBJECT_TRACES[tile].frames[0].parts();
    assert.equal(solids(parts.filter(p=>p.name==='trunk')),4,'Both sprites draw four trees');
    assert(parts.length<=15,'Simple plantation geometry');
    assert.equal(parts.some(p=>p.name==='frond'),top===2342);
    const sprites=spritesFor(id);
    const {model,atlas}=textureMaterialObject({...trace,...finished},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [i,[id,x,y]] of part.source_pixels.entries()){
      const source=sprites.get(id),[u,v]=part.uv0[i];
      const at=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),source.rgba.readUInt32BE((y*source.width+x)*4));
    }
  }
});

test('Tropical water supply keeps the native stages, pipe supports and recessed tank surface',()=>{
  const source=MAP_OBJECT_TRACES['industry-21'],tower=MAP_OBJECT_TRACES['industry-22'];
  assert(source?.frames&&tower?.frames,'Expected authored tropical waterworks');
  for(const [id,trace,tiles] of [['industry-21',source,4],['industry-22',tower,1]]){
    const sprites=spritesFor(id);
    for(const phase of trace.frames){
      assert.equal(phase.materialGround.length,tiles);
      assert(phase.materialGround.every(t=>t[2]===4550));
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
        const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      }
    }
  }
  assert.deepEqual(source.frames.map(f=>f.sources),[[4550,2349,2352],[4550,2347,2350],[4550,2348,2351]]);
  assert.deepEqual(tower.frames.map(f=>f.sources),[[4550,2346],[4550,2344],[4550,2345]]);
  const [finished,initial,building]=tower.frames.map(f=>f.parts());
  assert.equal(finished.filter(p=>p.name==='120-leg').length,3);
  assert(!initial.some(p=>p.name==='120-water')&&!building.some(p=>p.name==='120-water'));
  const lip=finished.find(p=>p.name==='120-lip'),water=finished.find(p=>p.name==='120-water');
  assert(Math.max(...water.rings.flat().map(p=>p[1]))<Math.max(...lip.rings.flat().map(p=>p[1])));
  assert(source.frames[0].parts().some(p=>p.name==='119-headframe'));
  assert(!source.frames[2].parts().some(p=>p.name==='119-headframe'));
});

test('Tropical factory follows both native layouts with an L roof and a staged crane',()=>{
  const trace=MAP_OBJECT_TRACES['industry-23'];
  assert(trace?.frames,'Expected an individually authored tropical factory');
  const native=readFileSync('src/table/build_industry.h','utf8');
  const table=readFileSync('src/table/industry_land.h','utf8').split('_industry_draw_tile_data')[1].split('};')[0]
    .split('\n').filter(line=>line.trimStart().startsWith('M('));
  const sprites=spritesFor('industry-23');
  assert.equal(trace.frames.length,6);
  for(const [index,phase] of trace.frames.entries()){
    const layout=Math.floor(index/3),stage=[3,0,1][index%3];
    const nativeLayout=native.split(`_tile_table_factory2_${layout} {`)[1].split('};')[0];
    const nativeTiles=[...nativeLayout.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)]
      .map(([,x,z,id])=>[16*Number(z),16*Number(x),Number(id)]);
    assert.deepEqual(phase.materialGround,nativeTiles.map(([x,z])=>[x,z,stage===1?2022:2156]));
    for(const [,,id] of nativeTiles){
      for(const field of [0,2]){
        const sprite=parseInt(table[id*4+stage].split(',')[field].match(/0x[0-9a-f]+/)[0],16);
        assert(!sprite||phase.sources.includes(sprite),`Missing native source ${sprite}`);
      }
    }
    const parts=phase.parts();
    assert.equal(parts.some(p=>p.name==='124-crane'),stage===1);
    if(stage===3){
      const roofs=parts.filter(p=>p.kind==='gable'&&p.name==='121-roof');
      assert.equal(roofs.length,4);
      assert.deepEqual(new Set(roofs.map(p=>p.axis)),new Set(['x','z']));
      assert.equal(parts.filter(p=>p.name==='121-stack').length,6);
    }
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Both farm climates keep all three native layouts and early buildings',()=>{
  const native=readFileSync('src/table/build_industry.h','utf8');
  for(const [id,key] of [['industry-9','farm'],['industry-24','farm2']]){
    const trace=MAP_OBJECT_TRACES[id];
    assert(trace?.frames,'Expected a hand-authored farm');
    assert.equal(trace.frames.length,6);
    const sprites=spritesFor(id);
    for(const [index,phase] of trace.frames.entries()){
      const layout=Math.floor(index/2),finished=index%2===0;
      const table=native.split(`_tile_table_${key}_${layout} {`)[1].split('};')[0];
      const tiles=[...table.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)]
        .map(([,x,z,id])=>[16*Number(z),16*Number(x),Number(id)]);
      assert.deepEqual(phase.materialGround,tiles.map(([x,z,id])=>[x,z,id>34&&!finished?2022:[2106,2107,2110,2112,2114,2116][id-33]]));
      const parts=phase.parts();
      assert(parts.some(p=>p.name==='33-roof')&&parts.some(p=>p.name==='34-roof'));
      assert.equal(parts.some(p=>p.name==='37-silo'),finished);
      assert.equal(parts.some(p=>p.name==='38-yard'),finished);
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
        const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      }
    }
  }
});

test('Lumber mill keeps the open hall and places the roof, logs and tree only at completion',()=>{
  const trace=MAP_OBJECT_TRACES['industry-25'];
  assert(trace?.frames,'Expected a hand-authored lumber mill');
  const [finished,initial,building]=trace.frames;
  assert.deepEqual(initial.sources,[2022,2353,2354,2355,2356]);
  assert.deepEqual(building.sources,[2022,2357,2358,2359,2360]);
  assert.deepEqual(finished.sources,[2022,2361,2362,2363,2364]);
  for(const [index,phase] of trace.frames.entries()){
    assert.deepEqual(phase.materialGround,[[0,0,2022],[16,0,2022],[0,16,2022],[16,16,2022]]);
    const parts=phase.parts();
    assert.equal(parts.some(p=>p.name==='126-roof'),index===0);
    assert.equal(parts.some(p=>p.name==='127-log'),index===0);
    assert.equal(parts.some(p=>p.name==='125-crown'),index===0);
    assert(parts.some(p=>p.name==='126-wall'));
    const sprites=spritesFor('industry-25');
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Candyfloss tiles source the actual Toyland sprites and keep the harvest stems',async()=>{
  const trace=MAP_OBJECT_TRACES['industry-26'];
  assert(trace?.frames,'Expected an individually authored candyfloss forest');
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),[18,18,18,18,23,23,23,23]);
  assert.deepEqual(trace.frames.slice(0,4).map(f=>f.sources.at(-1)),[2075,2072,2073,2074]);
  mkdirSync('build/v2/COTTON-CANDY-20261210',{recursive:true});
  const output=mkdtempSync('build/v2/COTTON-CANDY-20261210/test-');
  mkdirSync(output+'/meshes');mkdirSync(output+'/atlases');
  const lock=JSON.parse(readFileSync('tools/world3d/opengfx-8.0.lock.json'));
  for(const [id,count] of [[129,4],[130,1]]){
    const row=rows.find(row=>row.id===`industry-tile-${id}`);
    assert.equal(row.climate,0);
    const entry=await compileMapObject(root,output,row,lock);
    assert.equal(entry.climate,3);
    assert(entry.sprites.every(sprite=>sprite.climate===3));
    assert.equal(entry.variants.length,count);
    assert(entry.variants.every(v=>v.patches.every(p=>p.source_file.startsWith('sprites/3/'))));
  }
  const fruit=MAP_OBJECT_TRACES['industry-tile-129'].frames;
  const stems=i=>fruit[i].parts().filter(p=>p.name==='stem');
  assert.equal(solids(fruit[0].parts().filter(p=>p.name==='floss')),4);
  assert.equal(solids(stems(0)),4);
  for(const axis of [0,2])extent(stems(0),axis).forEach((v,k)=>assert(Math.abs(v-extent(stems(3),axis)[k])<2,'Growing stems stay in place'));
  const harvested=MAP_OBJECT_TRACES['industry-tile-130'].frames[0].parts();
  assert.equal(solids(harvested.filter(p=>p.name==='stem')),4);
  assert.equal(harvested.filter(p=>p.name!=='stem').length,0);
});

test('Candy factory joins three rounded buildings in each native layout',()=>{
  const trace=MAP_OBJECT_TRACES['industry-27'];
  assert(trace?.frames,'Expected an individually authored candy factory');
  assert.equal(trace.frames.length,6);
  const native=readFileSync('src/table/build_industry.h','utf8');
  for(const [index,phase] of trace.frames.entries()){
    const table=native.split(`_tile_table_candy_factory_${Math.floor(index/3)} {`)[1].split('};')[0];
    const tiles=[...table.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)]
      .map(([,x,z,id])=>[16*Number(z),16*Number(x),Number(id)]);
    if(index%3===1){
      assert.deepEqual(phase.materialGround,tiles.map(([x,z])=>[x,z,2022]));
      assert.equal(phase.parts().length,0);
    }else{
      assert.deepEqual(phase.tiles.map(t=>[t.x,t.z,t.ground]),tiles.map(([x,z])=>[x,z,2022]));
      const parts=phase.parts();
      assert.equal(parts.filter(p=>p.name==='peppermint').length,3);
      assert.equal(parts.some(p=>p.name==='wrapper'),index%3===2);
      const sprites=spritesFor('industry-27');
      const {model,atlas}=traceMapObject({...trace,...phase},id=>sprites.get(id),'atlas');
      assert(model.trace.composed_silhouette_iou>.75,`Stage ${index}: ${model.trace.composed_silhouette_iou}`);
      const dome=model.parts.find(part=>part.name==='peppermint');
      assert(dome.source_pixels.some(([id])=>id===(index%3===0?4684:4681)));
      assert(atlas.rgba.some((v,i)=>i%4===0&&v===252));
      for(const ground of model.parts.filter(p=>p.name==='ground'))
        assert(ground.source_pixels.every(([id])=>id===2022),'Candy stripes must not bleed onto the ground');
    }
  }
});

test('Toyland battery farms and cola wells retain their native terrain and stages',()=>{
  const farm=MAP_OBJECT_TRACES['industry-28'],well=MAP_OBJECT_TRACES['industry-29'];
  assert(farm?.frames&&well?.frames,'Expected authored Toyland battery farms and cola wells');
  assert.deepEqual(farm.frames.map(f=>f.sources),[4689,4686,4687,4688].map(n=>[2077,4690,n]));
  assert(farm.frames.every(f=>f.materialGround.length===20&&f.materialGround.every(t=>t[2]===4690)));
  // The harvested field is its grooved slab alone.
  assert(extent(MAP_OBJECT_TRACES['industry-tile-136'].frames[0].parts(),1)[1]<1);
  const battery=MAP_OBJECT_TRACES['industry-tile-135'];
  assert.equal(solids(battery.frames[0].parts().filter(p=>p.name==='body')),4);
  assert(battery.frames.every(f=>solids(f.parts().filter(p=>p.name==='body'))===4));
  assert(extent(battery.frames[0].parts(),1)[1]>extent(battery.frames[1].parts(),1)[1]);
  assert.deepEqual(well.frames.map(f=>f.materialGround.length),[8,8,8,7,7,7]);
  assert.deepEqual(well.frames.slice(0,3).map(f=>f.sources),[4693,4691,4692].map(n=>[2077,n]));
  const tile=MAP_OBJECT_TRACES['industry-tile-137'];
  for(const [i,f] of tile.frames.entries()){
    const parts=f.parts();
    assert.equal(parts.some(p=>/^(pipe-red|straw)$/.test(p.name)),i!==1);
    const rim=parts.find(p=>/^(rim|slope)$/.test(p.name)),pool=parts.find(p=>/^(pool|cola|pit-floor)$/.test(p.name));
    assert(extent([pool],1)[1]<extent([rim],1)[1]);
  }
  for(const [id,trace] of [['industry-28',farm],['industry-29',well]]){
    const sprites=spritesFor(id),sources=JSON.parse(readFileSync(root+'/sprites.json'));
    if(id==='industry-28'){
      const meta=sources.find(s=>s.id===4690&&s.climate===3);
      sprites.set(meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))});
    }
    for(const phase of trace.frames){
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
        const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      }
    }
  }
});

test('Toy shop stages build a brick castle with a walk-through entrance',()=>{
  const trace=MAP_OBJECT_TRACES['industry-30'];
  assert(trace?.frames,'Expected an individually authored Toyland toy shop');
  const [finished,initial,building]=trace.frames;
  assert.deepEqual(initial.sources,[2022,4701,4699,4700]);
  assert.deepEqual(building.sources,[2022,4701,4702,4703,4704]);
  assert.deepEqual(finished.sources,[2022,4701,4705,4706,4707]);
  const towers=frame=>frame.parts().filter(p=>p.name.endsWith('-tower'));
  assert.deepEqual([initial,building,finished].map(f=>towers(f).length),[2,3,4]);
  assert(finished.parts().some(p=>p.name==='141-gate'));
  assert(!building.parts().some(p=>p.name.endsWith('-flag')));
  assert.equal(finished.parts().filter(p=>p.name.endsWith('-pole')).length,4);
  assert.equal(finished.parts().filter(p=>p.name.endsWith('-flag')).length,8);
  const gate=finished.parts().filter(p=>p.name==='141-gate');
  assert(gate.every(p=>!(p.x0<12.5&&p.x1>12.5&&p.y0<6&&p.y1>0)),'The entrance is physically open');
  for(const [id,length] of [[138,1],[139,3],[140,3],[141,3]]){
    const tile=MAP_OBJECT_TRACES[`industry-tile-${id}`];
    assert.equal(tile.sourceClimate,3);
    assert.equal(tile.frames.length,length);
  }
  const sprites=spritesFor('industry-30');
  for(const phase of trace.frames){
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      const [r,g,b]=atlas.rgba.subarray(at,at+3);
      if(part.name.startsWith('141-green'))assert(g>r+15&&r>b+15);
      if(part.name.startsWith('141-yellow'))assert(r>=g+10&&g>b+90);
    }
  }
});

test('Toy factory keeps fixed supports while the stamped object advances through the native cycle',()=>{
  const trace=MAP_OBJECT_TRACES['industry-31'],tile=MAP_OBJECT_TRACES['industry-tile-143'];
  assert(trace?.frames&&tile?.frames,'Expected an individually authored toy factory and stamping machine');
  const [finished,initial,building,...cycle]=trace.frames;
  assert.deepEqual(finished.materialGround.map(t=>t[2]),Array(8).fill(4675));
  assert.equal(initial.parts().length,0);
  assert(!building.parts().some(p=>p.name==='143-belt'));
  assert(finished.parts().some(p=>p.name==='143-belt'));
  assert.deepEqual(cycle.map(f=>f.nativeStep),[10,23,30,47,49]);
  const fixed=finished.parts().filter(p=>p.name==='143-support');
  for(const phase of cycle)assert.deepEqual(phase.parts().filter(p=>p.name==='143-support'),fixed);
  assert(cycle[0].parts().some(p=>p.name==='143-clay'));
  assert(cycle[2].parts().some(p=>p.name==='143-robot'));
  assert(!cycle[4].parts().some(p=>p.name==='143-clay'||p.name==='143-robot'));
  assert(cycle[2].parts().find(p=>p.name==='143-stamp').y0<cycle[0].parts().find(p=>p.name==='143-stamp').y0);
  assert.deepEqual(tile.frames.slice(3).map(f=>f.nativeStep),cycle.map(f=>f.nativeStep));
  const metadata=JSON.parse(readFileSync(root+'/sprites.json'));
  const sprites=new Map(metadata.filter(s=>s.climate===3&&s.id>=4675&&s.id<=4720)
    .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  for(const phase of [finished,building,...cycle]){
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Plastic fountains retain fixed nozzles and sample every source droplet in eight phases',()=>{
  const trace=MAP_OBJECT_TRACES['industry-32'];
  assert(trace?.frames,'Expected individually authored plastic fountains');
  assert.equal(trace.frames.length,18);
  for(const [i,layout] of [[[0,0],[16,0],[32,0]],[[0,0],[0,16],[0,32]]].entries()){
    const poses=trace.frames.slice(i*9,i*9+9);
    assert.deepEqual(poses.map(f=>f.materialGround.map(t=>t.slice(0,2))),Array(9).fill(layout));
    assert.deepEqual(poses[0].materialGround.map(t=>t[2]),[4721,4724,4727]);
    assert.deepEqual(poses[8].materialGround.map(t=>t[2]),[4728,4723,4726]);
    assert(poses[1].sources.every(n=>n<4729),'Construction has the original base without spray');
  }
  const metadata=JSON.parse(readFileSync(root+'/sprites.json'));
  const sprites=new Map(metadata.filter(s=>s.climate===3&&s.id>=4721&&s.id<=4736)
    .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  const load=id=>sprites.get(id);
  for(let n=0;n<8;n++){
    const tile=PLASTIC_FOUNTAIN_TRACES[`industry-tile-${148+n}`];
    assert.equal(tile.sourceClimate,3);
    const [active,initial]=tile.frames;
    const parts=active.parts(load);
    assert.equal(parts.filter(p=>p.name.endsWith('-nozzle')).length,4);
    assert.deepEqual(initial.parts(load),parts.filter(p=>!p.name.startsWith('spray-')));
    const [left,top]=load(4729+n).meta.offset;
    for(const p of parts.filter(p=>p.name.startsWith('spray-'))){
      const [,,sx,sy]=p.name.split('-').map(Number);
      const [x,y,z]=[(p.x0+p.x1)/2,(p.y0+p.y1)/2,(p.z0+p.z1)/2];
      assert(Math.abs(2*(x-z)-(sx+left+.5))<1e-8);
      assert(Math.abs(x+z-y-(sy+top+.5))<1e-8);
    }
    const {model,atlas}=textureMaterialObject({...tile,...active},load,'atlas');
    const seeds=new Set();
    for(const part of model.parts.filter(p=>p.name.startsWith('spray-')))for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=load(id);
      assert.equal(id,4729+n);
      seeds.add(`${x}/${y}`);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
    // Two pixels may have the same colour, but every source pixel gets a prism.
    const rgba=load(4729+n).rgba;
    const count=rgba.filter((a,i)=>i%4===3&&a===255).length;
    assert.equal(model.parts.filter(p=>p.name.startsWith('spray-')).length,count);
    assert(seeds.size>1);
  }
});

test('Fizzy drink and bubble industries retain the native empty tiles and open containers',()=>{
  const drink=MAP_OBJECT_TRACES['industry-33'],bubble=MAP_OBJECT_TRACES['industry-34'];
  assert(drink?.frames&&bubble?.frames,'Expected authored beverage and bubble models');
  assert.deepEqual(drink.frames.map(f=>f.sources),[
    [4676,4740,4742,4741],[4676,4737],[4676,4739,4738],
  ]);
  assert(drink.frames[0].parts().some(p=>p.name==='158-tap'));
  assert(!drink.frames[2].parts().some(p=>p.name==='158-tap'));
  assert(drink.frames[0].parts().some(p=>p.name==='159-can'));
  assert.equal(MAP_OBJECT_TRACES['industry-tile-156'].frames[0].parts().length,0);
  assert.deepEqual(MAP_OBJECT_TRACES['industry-tile-157'].frames[0].sources,[4676,4740]);
  assert.deepEqual(MAP_OBJECT_TRACES['industry-tile-158'].frames[0].sources,[4676,4742]);
  assert.deepEqual(MAP_OBJECT_TRACES['industry-tile-159'].frames[0].sources,[4676,4741]);
  assert.deepEqual(bubble.frames.map(f=>f.sources),[[4676,4675,4743,4744,4745],[4676,4675]]);
  assert(bubble.frames.every(f=>f.materialGround.length===12));
  assert.equal(bubble.frames[0].parts().filter(p=>p.name==='162-funnel').length,2);
  assert.equal(bubble.frames[1].parts().length,0);
  assert.deepEqual(MAP_OBJECT_TRACES['industry-tile-160'].frames[0].sources,[4675]);
  assert.equal(MAP_OBJECT_TRACES['industry-tile-163'].frames[0].parts().length,0);
  for(const [id,trace] of [['industry-33',drink],['industry-34',bubble]]){
    const sprites=spritesFor(id);
    for(const phase of trace.frames){
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
        const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      }
    }
  }
});

test('Toffee and sugar mines keep the native support geometry through sampled operating poses',()=>{
  const toffee=composedIndustry('industry-35'),sugar=MAP_OBJECT_TRACES['industry-36'];
  assert(toffee?.frames&&sugar?.frames,'Expected authored Toyland mines');
  assert.deepEqual(toffee.frames.map(f=>f.nativeStep),[0,4,8,12]);
  assert(toffee.frames.every(f=>f.industryLayout.length===3));
  assert.deepEqual(sugar.frames.map(f=>f.nativeStep),[0,undefined,10,26,52,84]);
  const steps=sugar.frames.map(sceneParts);
  // Child sprites of each step as the game picks them (_draw_industry_spec1).
  assert.deepEqual(sugar.frames.map(f=>f.sources.filter(n=>n>=4775).sort()),[[],[],[4775,4787],[4776,4781,4785],[4778,4783,4787],[4783]]);
  const still=parts=>Object.entries(parts).filter(([name])=>!/^(sieve|sugar-(load|pile|grain))/.test(name));
  for(const parts of steps)assert.deepEqual(still(parts),still(steps[0]));
  assert.equal(solids(steps[0]['east-post']),1);assert.equal(solids(steps[0]['west-post']),1);
  assert.deepEqual(steps.map(p=>Boolean(p['sieve-mesh'])),[true,false,true,true,true,true]);
  assert.deepEqual(steps.map(p=>Boolean(p['sugar-pile'])),[false,false,false,true,true,true]);
  assert.deepEqual(steps.map(p=>Boolean(p['sugar-grain'])),[false,false,true,true,true,false]);
  // The sieve swings by the 4 px between x=8 and x=4 of the table.
  const middle=parts=>{const [a,b]=extent(parts['sieve-mesh'],0),[c,d]=extent(parts['sieve-mesh'],2);return a+b-c-d;};
  assert(Math.abs(middle(steps[0])-middle(steps[2])-4)<.01);
  const metadata=JSON.parse(readFileSync(root+'/sprites.json'));
  const sprites=new Map(metadata.filter(s=>s.climate===3&&(s.id===3981||s.id>=4763&&s.id<=4787))
    .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  for(const phase of sugar.frames)checkScene('industry-36',phase,sprites,8);
});

test('Coal mine follows four layouts with connected headgear and coal heaps only at completion',()=>{
  const trace=MAP_OBJECT_TRACES['industry-0'];
  assert(trace?.frames,'Expected an individually authored coal mine');
  const native=readFileSync('src/table/build_industry.h','utf8');
  const table=readFileSync('src/table/industry_land.h','utf8').split('_industry_draw_tile_data')[1].split('};')[0]
    .split('\n').filter(line=>line.trimStart().startsWith('M('));
  assert.equal(trace.frames.length,16);
  for(const [i,frame] of trace.frames.entries()){
    const stage=[3,0,1,2][i%4];
    const layout=native.split(`_tile_table_coal_mine_${Math.floor(i/4)} {`)[1].split('};')[0];
    const tiles=[...layout.matchAll(/\{\{(\d+), (\d+)\}, (\d+)\}/g)]
      .map(([,x,z,id])=>[16*Number(z),16*Number(x),Number(id)]);
    assert.deepEqual(frame.materialGround.map(t=>t.slice(0,2)),tiles.map(t=>t.slice(0,2)));
    for(const [,,id] of tiles)for(const column of [0,2]){
      const sprite=parseInt(table[id*4+stage].split(',')[column],16);
      assert(!sprite||frame.sources.includes(sprite),`Missing original sprite ${sprite}`);
    }
    const parts=frame.parts();
    assert.equal(parts.some(p=>p.name.startsWith('pile-')),stage===3);
    const belts=parts.filter(p=>p.name==='belt');
    assert.equal(belts.length,stage>=2?tiles.filter(t=>t[2]===0).length*2:0);
    for(const belt of belts){
      const [x,y,z]=belt.to;
      assert(parts.some(p=>p.kind==='gable'&&p.x0<x&&p.x1>x&&p.z0<z&&p.z1>z&&p.eaves<=y&&p.ridge>=y));
    }
  }
  const sprites=spritesFor('industry-0');
  const frame=trace.frames[0],{model,atlas}=textureMaterialObject({...trace,...frame},id=>sprites.get(id),'atlas');
  for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
    const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
    const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
    assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    if(part.name.startsWith('pile-')||part.name.endsWith('-roof')){
      const channels=atlas.rgba.subarray(at,at+3);
      assert(Math.max(...channels)<112&&Math.max(...channels)-Math.min(...channels)<19);
    }
  }
});

test('Industrial tile UVs reproduce the source drawing at the building anchor',()=>{
  const failures=[];
  for(let [id,left,top] of [[1,-16,-25],[2,-24,-13],[3,-16,-17],[7,-21,-29],[8,-28,-29],[10,-23,-22]]){
    const key='industry-tile-'+id,sprites=spritesFor(key);
    const trace=MAP_OBJECT_TRACES[key];
    for(const frame of trace.frames.slice(0,id===1?3:1)){
      // Blender shapes project the sprite and sit at OpenTTD's bounding-box
      // origin, so their anchor comes from the sprite offset plus that origin.
      const source=sprites.get(trace.blender?frame.sprite:frame.sources.at(-1));
      const {model,atlas}=trace.blender?traceMapObject(frame,n=>sprites.get(n),'atlas'):
        textureMaterialObject(frame,n=>sprites.get(n),'atlas');
      if(trace.blender){
        const [ax,az]=frame.anchor;
        [left,top]=[source.meta.offset[0]+2*(ax-az),source.meta.offset[1]+ax+az];
      }
      const body={parts:model.parts.filter(p=>p.name!=='ground')};
      const view=render(body,atlas,{left:-48,top:-48,width:96,height:96},{sy:32});
      let overlap=0,exact=0,union=0;
      for(let y=0;y<96;y++)for(let x=0;x<96;x++){
        const u=x-left-48,v=y-top-48,k=4*(u+v*source.width),i=4*(x+y*96);
        const a=u>=0&&v>=0&&u<source.width&&v<source.height&&source.rgba[k+3]===255;
        const b=view.rgba[i+3]===255;
        if(a||b)union++;
        if(!a||!b)continue;
        overlap++;
        if(source.rgba.readUInt32BE(k)===view.rgba.readUInt32BE(i))exact++;
      }
      console.log(key,source.id,{exact,overlap,union});
      if(!overlap||exact<.99*overlap)failures.push(source.id);
    }
  }
  assert.deepEqual(failures,[]);
});

test('Coal mine tiles keep the wheel poses distinct and model the hall roofs from both sides',()=>{
  // The recipe itself: tile 1 in the catalog may be replaced by a Blender shape.
  const [tower,animated,longHall,raisedHall]=[0,1,2,3].map(id=>COAL_MINE_TRACES[`industry-tile-${id}`]);
  assert(tower.frames[0].parts().some(p=>p.name==='0-wheel-rim'));
  assert(!tower.frames[1].parts().some(p=>p.name==='0-wheel-rim'));
  assert.deepEqual(animated.frames.map(f=>f.sources.at(-1)),[2013,2014,2015]);
  const wheels=animated.frames.map(f=>f.parts().filter(p=>p.name==='1-wheel-spoke'));
  assert(wheels.every(parts=>parts.length===10));
  assert.equal(new Set(wheels.map(parts=>JSON.stringify(parts))).size,3);
  const fixed=animated.frames.map(f=>f.parts().filter(p=>p.name!=='1-wheel-spoke'));
  assert(fixed.every(parts=>JSON.stringify(parts)===JSON.stringify(fixed[0])));
  for(const [id,hall] of [[2,longHall],[3,raisedHall]]){
    const finished=hall.frames[0];
    assert(finished.parts().some(p=>p.name===`${id}-roof-rib`));
    for(const side of ['x0','x1'])assert(finished.parts().some(p=>p.name===`${id}-window-${side}`));
  }
});

test('Power station tiles keep the throat recessed and all transformer sparks on the same grid',()=>{
  const [cooling,hall,grid]=[7,8,10].map(id=>MAP_OBJECT_TRACES[`industry-tile-${id}`]);
  const finished=cooling.frames[0],throat=finished.parts().find(p=>p.name==='7-cooling');
  assert(throat.rings.at(-2)[0][1]-throat.rings.at(-1)[0][1]>=9);
  const interior=finished.material('7-cooling',null,'7-cooling-cap-1');
  assert.notDeepEqual(interior.rect,finished.material('7-cooling',null,'7-cooling-band-0-0').rect);
  const stack=hall.frames[0].parts().filter(p=>p.name.startsWith('chimney')),walls=hall.frames[0].parts().filter(p=>p.name==='hallwall');
  assert(extent(stack,1)[1]>2*extent(walls,1)[1],'The stack towers over the hall');
  assert(POWER_STATION_TRACES['industry-tile-9'].frames[0].parts().some(p=>p.name.startsWith('9-fin-')));
  const sprites=spritesFor('industry-tile-10');
  for(const meta of JSON.parse(readFileSync(root+'/sprites.json')).filter(s=>s.climate===0&&grid.extraSprites.includes(s.id)))
    sprites.set(meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))});
  const structure=grid.frames[0].parts();
  assert(structure.some(p=>p.name==='10-conductor'));
  for(const phase of grid.frames.slice(2)){
    const parts=phase.parts(id=>sprites.get(id));
    assert(parts.some(p=>p.name.startsWith('10-spark-')));
    assert.deepEqual(parts.filter(p=>!p.name.startsWith('10-spark-')),structure);
  }
});

test('Power station annex has real clearance and projects the original roof and equipment',()=>{
  // The recipe itself: the catalog shows a Blender shape on the native origin instead.
  const trace=POWER_STATION_TRACES['industry-tile-9'],finished=trace.frames[0];
  assert.equal(finished.sprite,2053);
  assert(!finished.material,'The finished annex needs projected surfaces');
  const sprites=spritesFor('industry-tile-9'),read=id=>sprites.get(id);
  const {model,atlas}=traceMapObject({...trace,...finished},read,'atlas');
  assert(model.parts.some(p=>p.name==='9-roof'));
  const spans=finished.parts();
  assert(spans.some(p=>p.name==='9-post'));
  assert(!spans.some(p=>p.kind==='box'&&p.x0<5&&p.x1>5&&p.z0<4&&p.z1>4&&p.y0<6&&p.y1>0),
    'Clearance below the canopy');
  assert(spans.every(p=>p.x0>=0&&p.x1<=16&&p.z0>=0&&p.z1<=16),'Fits the original layout tile');
  assert.equal(spans.filter(p=>p.name.startsWith('9-radiator-')).length,3);
  const roof=model.parts.find(p=>p.name==='9-roof');
  assert(roof.source_pixels.some(([id])=>id===2053));
  const source=read(2053),[left,top]=source.meta.offset,pad=5;
  const frame={left:left-pad,top:top-pad,width:source.width+2*pad,height:source.height+2*pad};
  const building={parts:model.parts.filter(p=>p.name!=='ground')};
  const drawn=render(building,atlas,frame,{sy:32});
  let union=0,overlap=0,exact=0;
  for(let y=0;y<frame.height;y++)for(let x=0;x<frame.width;x++){
    const dx=x-pad,dy=y-pad;
    const pixel=dx>=0&&dx<source.width&&dy>=0&&dy<source.height?
      source.rgba.readUInt32BE((dy*source.width+dx)*4):0;
    const projected=drawn.rgba.readUInt32BE((y*frame.width+x)*4);
    union+=!!((pixel|projected)&255);
    if((pixel&projected&255)===255){overlap++;exact+=pixel===projected;}
  }
  assert(overlap/union>=.965,'The open silhouette fits the reference');
  assert(exact/overlap>=.99,'Original colour on the overlapping pixels');
  const hood={parts:building.parts.filter(p=>p.name.startsWith('9-cover-'))};
  const rear=render(hood,atlas,{left:-36,top:-17,width:73,height:55},{sy:32,azimuth:2});
  let edges=0,jumps=0;
  for(let y=0;y<rear.height-1;y++)for(let x=0;x<rear.width-1;x++){
    const at=(y*rear.width+x)*4;
    if(rear.rgba[at+3]!==255)continue;
    for(const next of [at+4,at+rear.width*4]){
      if(rear.rgba[next+3]!==255)continue;
      edges++;
      jumps+=Math.abs(rear.rgba[at]-rear.rgba[next])>66;
    }
  }
  assert(edges>150&&jumps/edges<.17,`Stray high-contrast UV transitions on the rear hoods: ${jumps}/${edges}`);
});

test('Power station keeps three native layouts, hollow cooling towers and six transformer spark shapes',()=>{
  const trace=MAP_OBJECT_TRACES['industry-1'],transformer=MAP_OBJECT_TRACES['industry-tile-10'];
  assert(trace?.frames&&transformer?.frames,'Expected an individually authored power station');
  assert.equal(trace.frames.length,12);
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),[8,8,8,8,8,8,8,8,6,6,6,6]);
  assert.deepEqual(transformer.frames.slice(2).map(f=>f.sources.at(-1)),[2055,2056,2057,2058,2059,2060]);
  assert.equal(transformer.frames[1].parts().length,0);
  const [rooftop]=trace.frames[0].parts().filter(p=>p.name==='7-cooling');
  assert(rooftop.rings.at(-1)[0][1]<rooftop.rings.at(-2)[0][1],'Open cooling-tower throat');
  const sprites=spritesFor('industry-1');
  for(const phase of trace.frames){
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Sawmill and forest keep native layouts, stages and simple timber geometry',()=>{
  const saw=MAP_OBJECT_TRACES['industry-2'],forest=MAP_OBJECT_TRACES['industry-3'];
  assert(saw?.frames&&forest?.frames,'Expected an individually authored sawmill and forest');
  assert.deepEqual(saw.frames.map(f=>f.materialGround.length),Array(8).fill(8));
  assert.deepEqual(forest.frames.map(f=>f.materialGround.length),[18,18,18,18,23,23,23,23]);
  assert(saw.frames[0].parts().some(p=>p.name==='14-cut'));
  assert(!saw.frames[3].parts().some(p=>p.name==='14-cut'));
  assert(forest.frames.every(f=>f.materialGround.every(t=>t[2]===2077)));
  const tile=MAP_OBJECT_TRACES['industry-tile-16'];
  assert.deepEqual(tile.frames.map(f=>f.sources.at(-1)),[2075,2072,2073,2074]);
  for(const phase of tile.frames)assert(phase.parts().length<=12);
  assert(MAP_OBJECT_TRACES['industry-tile-17'].frames[0].parts().every(p=>!p.name.includes('canopy')));
  for(const [id,trace] of [['industry-2',saw],['industry-3',forest]]){
    const sprites=spritesFor(id);
    for(const phase of trace.frames){
      const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
      for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
        const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
        const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
      }
    }
  }
});

test('Oil refinery keeps both native layouts, striped tanks and lit flares only at completion',()=>{
  const trace=MAP_OBJECT_TRACES['industry-4'];
  assert(trace?.frames,'Expected an individually authored refinery');
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),Array(8).fill(15));
  const sprites=spritesFor('industry-4');
  for(const [i,phase] of trace.frames.entries()){
    const finished=i%4===0,parts=phase.parts();
    assert(phase.materialGround.every(t=>t[2]===(finished?1420:3924)));
    assert.equal(parts.some(p=>p.name==='20-flame'),finished);
    if(finished)assert(parts.filter(p=>p.name==='19-band').length>=3);
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Temperate factory shares the exact native modules with the tropical factory',()=>{
  const normal=MAP_OBJECT_TRACES['industry-6'],tropical=MAP_OBJECT_TRACES['industry-23'];
  assert(normal?.frames&&tropical?.frames,'Expected an individually authored temperate factory');
  assert.deepEqual(normal.frames.map(f=>f.materialGround.length),Array(6).fill(12));
  for(let id=39;id<=42;id++){
    const tile=MAP_OBJECT_TRACES[`industry-tile-${id}`];
    const donor=MAP_OBJECT_TRACES[`industry-tile-${id+82}`];
    for(let i=0;i<3;i++){
      assert.deepEqual(tile.frames[i].sources,donor.frames[i].sources);
      assert.deepEqual(tile.frames[i].parts(),donor.frames[i].parts());
    }
  }
});

test('Printing works has both native arrangements, continuous roof trim and paper rolls',()=>{
  const trace=MAP_OBJECT_TRACES['industry-7'];
  assert(trace?.frames,'Expected an individually authored printing works');
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),Array(6).fill(12));
  const [finished,initial,building]=trace.frames;
  assert.equal(finished.parts().filter(p=>p.name==='43-chimney').length,6);
  assert(finished.parts().some(p=>p.name==='45-trim'));
  assert(finished.parts().some(p=>p.name==='46-paper'));
  assert(!initial.parts().some(p=>p.kind==='gable'));
  assert(!building.parts().some(p=>p.name==='46-paper'));
  const sprites=spritesFor('industry-7');
  for(const phase of trace.frames){
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Steel mill keeps the native plants, hollow furnace aperture and raised blue bands',()=>{
  const trace=MAP_OBJECT_TRACES['industry-8'];
  assert(trace?.frames,'Expected an individually authored steel mill');
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),[12,12,12,14,14,14]);
  const [finished,initial,building]=trace.frames;
  assert(finished.parts().some(p=>p.name==='56-fire'));
  assert(finished.parts().some(p=>p.name==='56-band'));
  assert(finished.parts().some(p=>p.name==='55-track'));
  assert(!initial.parts().some(p=>p.kind==='gable'));
  assert(!building.parts().some(p=>p.name.endsWith('-fire')));
  const sprites=spritesFor('industry-8');
  for(const phase of trace.frames){
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Copper mine aligns every headgear with its receiving hall and keeps native wheel frames',()=>{
  const trace=MAP_OBJECT_TRACES['industry-10'],animated=MAP_OBJECT_TRACES['industry-tile-48'];
  assert(trace?.frames&&animated?.frames,'Expected an authored copper mine');
  assert.deepEqual(trace.frames.map(f=>f.materialGround.length),[8,8,8,8,9,9,9,9]);
  assert.deepEqual(animated.frames.map(f=>f.sources.at(-1)),[2028,2029,2030]);
  // The Blender wheel is one solid; its turning spokes are the pixels of each native frame.
  assert.deepEqual(animated.frames.map(f=>f.sprite),[2028,2029,2030]);
  assert.equal(animated.frames[0].parts().filter(p=>p.name.startsWith('wheel-')).length,2);
  assert.deepEqual(animated.frames[0].parts(),animated.frames[2].parts());
  const sprites=spritesFor('industry-10');
  for(const [i,phase] of trace.frames.entries()){
    const parts=phase.parts(),belts=parts.filter(p=>p.name==='47-belt');
    assert.equal(belts.length,i%4===0||i%4===3?(i<4?4:6):0);
    for(const belt of belts){
      const [x,y,z]=belt.to;
      assert(parts.some(p=>p.name==='49-roof'&&p.x0<x&&p.x1>x&&p.z0<z&&p.z1>z&&p.eaves<=y&&p.ridge>=y));
    }
    const {model,atlas}=textureMaterialObject({...trace,...phase},id=>sprites.get(id),'atlas');
    for(const part of model.parts)for(const [v,[u,w]] of part.uv0.entries()){
      const [id,x,y]=part.source_pixels[v],sprite=sprites.get(id);
      const at=(Math.floor(w*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(at),sprite.rgba.readUInt32BE((y*sprite.width+x)*4));
    }
  }
});

test('Mine and oil rig tiles are cuts of the parent scene without gaps or repeats',()=>{
  const area=m=>m.parts.reduce((sum,p)=>{for(let i=0;i<p.indices.length;i+=3){
    const [a,b,c]=p.indices.slice(i,i+3).map(k=>p.positions[k]),u=b.map((v,k)=>v-a[k]),w=c.map((v,k)=>v-a[k]);
    sum+=Math.hypot(u[1]*w[2]-u[2]*w[1],u[2]*w[0]-u[0]*w[2],u[0]*w[1]-u[1]*w[0])/2;}return sum;},0);
  for(const [id,ids] of [['industry-5',[25,26,27,28]],['industry-17',run(91,9)],['industry-36',run(167,8)]]){
    const trace=MAP_OBJECT_TRACES[id],sprites=id==='industry-36'?new Map(JSON.parse(readFileSync(root+'/sprites.json')).filter(s=>s.climate===3&&(s.id===3981||s.id>=4763&&s.id<=4787))
      .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}])):spritesFor(id);
    for(const [i,frame] of trace.frames.entries()){
      const whole=traceMapObject(frame,n=>sprites.get(n),'atlas');let total=0;
      for(const [x,z,tile] of sceneTiles(id)){
        // Tile 24 is open sea with its own plain recipe.
        const recipe=tile===24?{x:x/16,z:z/16,together:false}:MAP_OBJECT_TRACES[`industry-tile-${tile}`].frames[i]?.cutTile??MAP_OBJECT_TRACES[`industry-tile-${tile}`].frames[0].cutTile;
        const {model,atlas}=cutTile(whole,x/16,z/16,'atlas',recipe);
        assert(atlas.rgba.some((a,k)=>k%4===3&&a===255));
        for(const p of model.parts)for(const k of ['normals','uv0','colours'])if(p[k])assert.equal(p[k].length,p.positions.length,`${tile} ${k}`);
        total+=area(model);
      }
      assert(Math.abs(total-area(whole.model))<1e-3,`${id} frame ${i}: ${total} of ${area(whole.model)}`);
    }
    assert(ids.every(n=>MAP_OBJECT_TRACES[`industry-tile-${n}`].frames.every(f=>f.cutTile)));
  }
});

test('Iron ore mine puts its three mine buildings above one continuous excavation',()=>{
  const trace=MAP_OBJECT_TRACES['industry-18'],sprites=spritesFor('industry-18');
  assert(trace?.frames,'Expected an individually authored iron ore mine');
  assert.equal(trace.frames.length,3);
  for(const [i,first] of [[0,2325],[1,2293],[2,2309]]){
    assert.deepEqual(trace.frames[i].sources.slice().sort(),run(first,16));
    checkScene('industry-18',trace.frames[i],sprites,16);
  }
  const [finished,initial,building]=trace.frames.map(sceneParts);
  assert(!Object.keys(initial).some(name=>/wall|shell|roof/.test(name)));
  assert(building['hall-shell']&&building['cabin-shell']&&!Object.keys(building).some(name=>name.endsWith('roof')));
  for(const name of ['hall','cabin','tower']){
    assert(finished[name+'-roof'],name);
    assert(heightsOf(finished[name+'-wall'])[0]>=0&&heightsOf(finished[name+'-legs'])[0]<=-8,`${name} stands on legs over the pit`);
  }
  for(const phase of [finished,initial,building])assert(heightsOf(phase.dirt)[0]<=-8);
  for(let id=100;id<=115;id++)assert.equal(MAP_OBJECT_TRACES[`industry-tile-${id}`].frames.length,3);
});

test('Lighthouse side faces reuse complete bands and the textured roof slope',()=>{
  const id='object-1',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  const tower=model.parts.find(p=>p.name==='tower');
  for(let band=0;band<5;band++)for(const [target,donor] of [[2,1],[3,7],[5,1],[6,7]]){
    const side=facePixels(tower,(band*8+target)*4,atlas),sample=facePixels(tower,(band*8+donor)*4,atlas);
    assert(side.length===sample.length&&side.every((row,y)=>row.length===sample[y].length&&row.every((c,x)=>c===sample[y][x])),
      `tower band ${band} face ${target} lost its full-height donor`);
  }
  const roof=model.parts.find(p=>p.name==='annex-roof');
  const side=facePixels(roof,4,atlas),sample=facePixels(roof,8,atlas);
  assert(side.every((row,y)=>row.every((c,x)=>c===sample[y][row.length-1-x])),'The rear slope must mirror the texture across the ridge');
});

test('Aircraft stand 2635 keeps its marking centered across every quarter turn',()=>{
  const id='airport-tile-3',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  const pixels=facePixels(model.parts[0],0,atlas),n=pixels.length;
  let paint=0;
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const bright=c=>(c>>>24)>=185&&(c>>>16&255)>=185&&(c>>>8&255)>=185;
    const mark=bright(pixels[y][x]);
    assert.equal(mark,bright(pixels[n-1-x][y]),`marking at ${x}, ${y} moves under a quarter turn`);
    if(mark)paint++;
  }
  assert(paint>n*n*.04&&paint<n*n*.3,'White border must remain visible');
});

test('The one-tile heliport reuses the approved rooftop heliport geometry and UV',()=>{
  const {layouts}=JSON.parse(readFileSync(root+'/airports.json')).find(airport=>airport.id===2);
  assert.deepEqual(layouts,[[[0,0,44]]]);
  const trace=MAP_OBJECT_TRACES['airport-2'];
  assert(trace?.components,'The heliport layout must use its traced rooftop model');
  const sprites=spritesFor('airport-2');
  assert.deepEqual([...sprites.keys()],[3981,2633]);
  const load=id=>sprites.get(id);
  const assembly=traceMapObject(trace,load,'atlas');
  const tile=traceMapObject(MAP_OBJECT_TRACES['airport-tile-44'],load,'atlas');
  assert.deepEqual(assembly,tile);
  assert.equal(assembly.model.parts.filter(part=>part.name.includes('heliport-light-')).length,8);
});

test('Wide airport layouts keep distinct source texels inside a compact atlas',()=>{
  const layout=[[0,0,1],[1,0,2],[2,0,3],[0,1,4],[1,1,5],[2,1,1]];
  const part={name:'surface',positions:[[0,0,0],[1,0,0],[1,0,1]],uv0:[[.25,.25],[.75,.25],[.75,.75]],indices:[0,1,2]};
  const calls=[];
  const {model,atlas}=assembleAirportLayout(layout,id=>{
    calls.push(id);
    const width=id===1?3000:4,height=id===2?3000:4;
    return {model:{parts:[part]},atlas:{width,height,rgba:Buffer.alloc(width*height*4,Buffer.from([id,120,160,255]))}};
  },'atlas');
  assert.deepEqual(calls,[1,2,3,4,5]);
  assert(atlas.width<=4096&&atlas.height<=4096);
  for(const [i,[x,y,id]] of layout.entries()){
    const p=model.parts[i];
    assert.deepEqual(p.positions,part.positions.map(([px,py,pz])=>[px+y,py,pz+x]));
    for(const [u,v] of p.uv0){
      const start=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.deepEqual([...atlas.rgba.subarray(start,start+4)],[id,120,160,255]);
    }
  }
});

for(const [id,trace] of Object.entries(MAP_OBJECT_TRACES).filter(([id,trace])=>id.startsWith('object-')&&trace.sprite))test(`${id} is a textured 3D object on its native ground`,()=>{
  const sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(trace,id=>sprites.get(id),'atlas.png');
  const minimum={ 'object-0':.94,'object-1':.87,'object-2':.96,'object-3':.89 };
  assert(model.trace.silhouette_iou_read>=minimum[id],'Native silhouette registration');
  assert.equal(model.parts.at(-1).name,'ground');
  assert(model.parts.at(-1).positions.every(([,y])=>y===-.00002));
  assert(model.parts.some(part=>part.name!=='ground'&&part.positions.some(([,y])=>y===0)));
  for(const part of model.parts){
    assert(part.positions.every(([x,y,z])=>x>=0&&x<=1&&z>=0&&z<=1&&Number.isFinite(y)));
    assert.equal(part.positions.length,part.uv0.length);
    for(const [i,[u,v]] of part.uv0.entries()){
      assert(u>0&&u<1&&v>0&&v<1);
      const [id,x,y]=part.source_pixels[i],img=sprites.get(id);
      const s=(y*img.width+x)*4,a=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      assert.equal(atlas.rgba.readUInt32BE(a),img.rgba.readUInt32BE(s));
    }
  }
});

test('Transmitter warning lights do not spread onto the backs of the dishes',()=>{
  const id='object-0',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  const dishes={...model,parts:model.parts.filter(p=>p.name.endsWith('-dish'))};
  const frame={left:-34,top:-68,width:68,height:102};
  assert.equal(dishes.parts.length,3);
  const redPixels=[0,3,2,1].map(azimuth=>{
    const {rgba}=render(dishes,atlas,frame,{azimuth,sy:32});
    let red=0;
    for(let i=0;i<rgba.length;i+=4){
      const [r,g,b,a]=rgba.subarray(i,i+4);
      if(a&&r>g+70&&r>b+70)red++;
    }
    return red;
  });
  assert.equal(redPixels[0],3,'Preserve the visible warning lights in the source angle');
  assert(redPixels.slice(1).every(n=>n<=3),'Side and back views must not duplicate native warning lights');
});

test('Company statue keeps the blue boots on the figure and the stone on the pedestal',()=>{
  const id='object-2',sprites=spritesFor(id),source=sprites.get(2632);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  const stone={...model,parts:model.parts.filter(p=>p.name==='pedestal')};
  const blue=(r,g,b)=>b>=88&&b>r*1.55&&b>g*1.3;
  for(const azimuth of [0,1,2,3]){
    const {rgba}=render(stone,atlas,{left:-34,top:-17,width:68,height:52},{azimuth,sy:32});
    for(let i=0;i<rgba.length;i+=4){
      assert(!rgba[i+3]||!blue(rgba[i],rgba[i+1],rgba[i+2]),'Company blue belongs on the figure');
    }
  }
  const [left,top]=source.meta.offset,{width,height}=source;
  const {rgba}=render(model,atlas,{left,top,width,height},{sy:32});
  for(let y=8;y<=11;y++)for(let x=0;x<width;x++){
    const i=(y*width+x)*4;
    const boot=source.rgba[i+3]&&blue(source.rgba[i],source.rgba[i+1],source.rgba[i+2]);
    if(boot)assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),'Boot texels match their native positions');
    else assert(!rgba[i+3]||!blue(rgba[i],rgba[i+1],rgba[i+2]),'The stone beside each boot has no blue paint');
  }
});

test('Company statue pedestal repeats its outline and stone bands after every quarter turn',()=>{
  const id='object-2',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  const pedestal=model.parts.find(p=>p.name==='pedestal');
  const middle=axis=>{const values=pedestal.positions.map(p=>p[axis]);return (Math.min(...values)+Math.max(...values))/2;};
  const [x,z]=[middle(0),middle(2)];
  const positions=pedestal.positions.map(([px,y,pz])=>[(px-x)*3+.5,y*3,(pz-z)*3+.5]);
  const stone={...model,parts:[{...pedestal,positions}]};
  const frame={left:-36,top:-58,width:72,height:108};
  const reference=render(stone,atlas,frame,{sy:32}).rgba;
  for(const azimuth of [1,2,3]){
    const {rgba}=render(stone,atlas,frame,{azimuth,sy:32});
    assert(rgba.equals(reference),`${azimuth*90}° must retain the same pedestal profile and stone textures`);
  }
});

test('All five headquarters preserve their native four-tile site and source layers',()=>{
  for(let id=4;id<=8;id++){
    const key='object-'+id,trace=MAP_OBJECT_TRACES[key],sprites=spritesFor(key);
    const {model,atlas}=traceMapObject(trace,id=>sprites.get(id),'atlas.png');
    assert.deepEqual(model.preview_bounds.map(([x,,z])=>[x,z]),[[0,0],[2,2]],key);
    assert.deepEqual(new Set(model.trace.source_sprites),new Set(sprites.keys()),key);
    const ground=model.parts.filter(part=>part.name==='ground');
    assert.equal(ground.length,4,key);
    assert.deepEqual(ground.map(part=>part.positions[0]),[[0,-.00002,0],[0,-.00002,1],[1,-.00002,0],[1,-.00002,1]]);
    assert(model.trace.composed_silhouette_iou>=.93,key+' registration against the full native site');
    for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
      const [source,x,y]=part.source_pixels[i],img=sprites.get(source);
      const pixel=atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4);
      assert.equal(pixel,img.rgba.readUInt32BE((y*img.width+x)*4),key+' '+part.name);
      if(part.name==='ground')assert((pixel>>>8&255)<=(pixel>>>24)*1.35||(pixel>>>8&255)<=(pixel>>>16&255)*1.2,key+' blue pixels on the parcel');
    }
  }
});

test('Object-5 uses complete facade donors on the back of both buildings',()=>{
  const id='object-5',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  for(const name of ['office','shed']){
    const part=model.parts.find(p=>p.name===name);
    for(const [rear,front] of [[8,12],[16,20]]){
      const a=facePixels(part,rear,atlas),b=facePixels(part,front,atlas);
      assert(a.length===b.length&&a.every((row,y)=>row.length===b[y].length&&row.every((c,x)=>c===b[y][x])),name);
    }
  }
});

test('Object-5 has three raised rails per edge and no white rail imprint in the ground',()=>{
  const id='object-5',sprites=spritesFor(id);
  const {model,atlas}=traceMapObject(MAP_OBJECT_TRACES[id],id=>sprites.get(id),'atlas');
  for(const side of model.parts.filter(p=>p.name==='ground')){
    const colours=facePixels(side,0,atlas).flat();
    assert(!colours.some(c=>(c>>>24)>=164&&Math.max(c>>>24,c>>>16&255,c>>>8&255)-Math.min(c>>>24,c>>>16&255,c>>>8&255)<=12),
      'Pale fence paint appeared in the ground texture');
  }
  const rails=model.parts.filter(p=>p.name.startsWith('fence-rail-'));
  assert.equal(rails.length,12);
  assert(rails.every(p=>Math.min(...p.positions.map(([,y])=>y))>0));
});

test('Flat airport tiles preserve the colour of all registered pixels on a square footprint',()=>{
  const tiles=Object.entries(MAP_OBJECT_TRACES).filter(([id,trace])=>id.startsWith('airport-tile-')&&!trace.sprite&&!trace.components&&!trace.frames);
  assert.equal(tiles.length,16);
  for(const [id,trace] of tiles){
    const [meta]=rows.find(row=>row.id===id).sprites;
    assert.equal(meta.id,trace.ground);
    const source={...decodePNG(readFileSync(root+'/'+meta.file)),meta,id:meta.id};
    const {model,atlas}=traceMapObject(trace,()=>source,'atlas.png');
    assert.deepEqual(model.preview_bounds,[[0,0,0],[1,0,1]],id);
    assert.deepEqual(model.parts[0].normals,Array.from({length:4},()=>[0,1,0]));
    const [left,top]=meta.offset,{width,height}=source;
    const palette=new Set(Array.from({length:width*height},(_,i)=>source.rgba.readUInt32BE(i*4)));
    let frontMask;
    for(let azimuth=0;azimuth<4;azimuth++){
      const {rgba}=render(model,atlas,{left,top,width,height},{azimuth});
      const mask=rgba.filter((_,i)=>i%4===3);
      if(azimuth>0){assert.deepEqual(mask,frontMask,id+' quarter turn '+azimuth);continue;}
      frontMask=mask;
      let overlap=0;
      for(let i=0;i<rgba.length;i+=4){
        if(source.rgba[i+3]!==255||rgba[i+3]!==255)continue;
        if(trace.centredGroundMarking)assert(palette.has(rgba.readUInt32BE(i)),id+' source pixel '+i/4);
        else assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),id+' source pixel '+i/4);
        overlap++;
      }
      assert.equal(overlap,992,id+' registered pixels');
    }
  }
});

test('Airport fences follow the native edge with open gaps and grounded posts',()=>{
  const tiles=Object.entries(MAP_OBJECT_TRACES).filter(([id,trace])=>id.startsWith('airport-tile-')&&trace.sprite);
  assert.equal(tiles.length,18);
  for(const [id,trace] of tiles){
    const sprites=spritesFor(id),{model}=traceMapObject(trace,id=>sprites.get(id),'atlas');
    assert(model.trace.silhouette_iou_read>=.90,id+' native fence outline');
    const posts=model.parts.filter(p=>p.name.startsWith('fence-post-'));
    assert.equal(posts.length,9,id);
    assert(posts.every(p=>p.positions.some(([,y])=>y===0)));
    assert(posts.every(p=>p.positions.every(([x,y,z])=>x>=0&&x<=1&&z>=0&&z<=1&&y>=0)),id);
    const axis=trace.sprite===2663?2:0;
    assert(posts.every(p=>p.positions.every(v=>v[axis]>=trace.anchor[axis===0?0:1]/16&&v[axis]<(trace.anchor[axis===0?0:1]+1)/16)),id);
  }
});

test('Rough land uses the native flat tile table and only the base sprite sequence on slopes',()=>{
  const flatSprites=[4000,4019,4020,4021,4022,4000,4019,4020];
  const slopes=[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,29,23,27,30];
  for(const [index,base] of flatSprites.entries()){
    const id=`scenery-rough_sprites-${index}`;
    const trace=MAP_OBJECT_TRACES[id];
    assert(trace?.frames,`${id} should have native terrain variants`);
    const sprites=spritesFor(id);
    assert.deepEqual(trace.frames.map(f=>f.groundSlope),index===0?slopes:[0]);
    assert.deepEqual(trace.frames.map(f=>f.ground),[...sprites.keys()]);
    assert.equal(trace.frames[0].ground,base);
    for(const frame of trace.frames){
      const {model,atlas}=slopedGroundObject(frame,id=>sprites.get(id),'atlas');
      const source=sprites.get(frame.ground),[left,top]=source.meta.offset;
      const {rgba}=render(model,atlas,{left,top,width:source.width,height:source.height},{sy:32});
      let overlap=0,opaque=0;
      for(let i=0;i<rgba.length;i+=4){
        if(!source.rgba[i+3])continue;
        opaque++;
        if(!rgba[i+3])continue;
        overlap++;
        assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),frame.label);
      }
      assert(overlap>=opaque*.9,`${frame.label} must cover its corresponding native ground`);
      assert.equal(model.trace.triangles,2);
    }
  }
});

test('Rock and grass slope sets register all native sprites on two textured triangles',()=>{
  const slopes=[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,29,23,27,30];
  for(const [id,base] of [['scenery-rock_sprites-0',4023],['scenery-rock_sprites-1',4042],['terrain-slopes',3981]]){
    const trace=MAP_OBJECT_TRACES[id],sprites=spritesFor(id);
    assert(trace?.frames,`${id} should have native terrain variants`);
    assert.deepEqual(trace.frames.map(f=>f.groundSlope),slopes);
    assert.deepEqual([...sprites.keys()],slopes.map((_,i)=>base+i));
    assert.deepEqual(trace.frames.map(f=>f.ground),[...sprites.keys()]);
    for(const frame of trace.frames){
      const {model,atlas}=slopedGroundObject(frame,id=>sprites.get(id),'atlas');
      const source=sprites.get(frame.ground),[left,top]=source.meta.offset;
      const {rgba}=render(model,atlas,{left,top,width:source.width,height:source.height},{sy:32});
      let overlap=0,opaque=0;
      for(let i=0;i<rgba.length;i+=4){
        if(!source.rgba[i+3])continue;
        opaque++;
        if(!rgba[i+3])continue;
        overlap++;
        assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),`${id} ${frame.label}`);
      }
      assert(overlap>=opaque*.9,`${id} ${frame.label} must cover its corresponding native ground`);
      assert.equal(model.trace.triangles,2);
    }
  }
});

test('Water and the oilrig station use the flat source, with only native slopes for the coast',()=>{
  const shoreline=[[1,5937],[2,5938],[3,5939],[4,5940],[6,5942],[7,5943],[8,5944],[9,5945],
    [11,5947],[12,5948],[13,5949],[14,5950],[23,5936],[27,5941],[29,5946],[30,5951]];
  for(const [id,states] of [['water-0',[[0,4061]]],['water-1',[[0,4061]]],['water-2',[[0,4061]]],['water-3',shoreline],['airport-9',[[0,4061]]]]){
    const trace=MAP_OBJECT_TRACES[id],sprites=spritesFor(id);
    assert(trace?.frames,`${id} should have native water variants`);
    assert.deepEqual(trace.frames.map(f=>[f.groundSlope,f.ground]),states);
    for(const frame of trace.frames){
      const {model,atlas}=slopedGroundObject(frame,id=>sprites.get(id),'atlas');
      const source=sprites.get(frame.ground),[left,top]=source.meta.offset;
      const {rgba}=render(model,atlas,{left,top,width:source.width,height:source.height},{sy:32});
      let overlap=0,opaque=0;
      for(let i=0;i<rgba.length;i+=4){
        if(!source.rgba[i+3])continue;
        opaque++;
        if(!rgba[i+3])continue;
        overlap++;
        assert.equal(rgba.readUInt32BE(i),source.rgba.readUInt32BE(i),`${id} ${frame.label}`);
      }
      assert(overlap>=opaque*.9,`${id} ${frame.label} must cover its corresponding native ground`);
      assert.equal(model.trace.triangles,2);
    }
  }
});

test('Aqueduct has a continuous channel, four supporting pillars and source-textured railings',()=>{
  const sprites=spritesFor('aqueduct'),trace=MAP_OBJECT_TRACES.aqueduct;
  assert.deepEqual(Object.keys(trace.nativeSprites).map(Number),[...sprites.keys()]);
  const {model,atlas}=textureMaterialObject(trace,id=>sprites.get(id),'aqueduct.png');
  const water=model.parts.find(p=>p.name==='water');
  assert.deepEqual(new Set(water.positions.map(p=>p[2])),new Set([0,1]));
  const pillars=model.parts.filter(p=>p.name.startsWith('pillar-'));
  assert.equal(pillars.length,4);
  const underside=Math.min(...model.parts.find(p=>p.name==='deck').positions.map(v=>v[1]));
  assert(pillars.every(p=>Math.min(...p.positions.map(v=>v[1]))===0&&Math.max(...p.positions.map(v=>v[1]))===underside));
  assert.equal(model.parts.filter(p=>p.name.startsWith('rail-')).length,6);
  const used=new Set();
  for(const part of model.parts)for(const [i,[u,v]] of part.uv0.entries()){
    const [id,x,y]=part.source_pixels[i],img=sprites.get(id);
    assert.equal(atlas.rgba.readUInt32BE((Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4),
      img.rgba.readUInt32BE((y*img.width+x)*4),part.name);
    used.add(id);
  }
  assert.deepEqual(used,new Set(trace.sources));
});

test('Aqueduct heads preserve the level channel and support all four native approaches',()=>{
  const sprites=spritesFor('aqueduct'),trace=MAP_OBJECT_TRACES.aqueduct;
  assert.equal(trace.frames?.length,5,'Keep the middle and expose four distinct heads');
  const middle=textureMaterialObject(trace,id=>sprites.get(id),'atlas');
  const waterLevels=new Set(middle.model.parts.find(p=>p.name==='water').positions.map(p=>p[1]));
  for(const [index,frame] of trace.frames.slice(1).entries()){
    const id=5393+index,{model,atlas}=textureMaterialObject({...trace,...frame},id=>sprites.get(id),'atlas');
    const water=model.parts.find(p=>p.name==='water'),abutment=model.parts.find(p=>p.name==='abutment');
    assert.deepEqual(new Set(water.positions.map(p=>p[1])),waterLevels);
    const axis=index%2===0?2:0,mouth=index<2?1:0;
    assert.deepEqual(new Set(water.positions.map(p=>p[axis])),new Set([0,1]));
    const bottomAt=edge=>Math.min(...abutment.positions.filter(p=>p[axis]===edge).map(p=>p[1]));
    assert.equal(bottomAt(1-mouth)-bottomAt(mouth),8/32,'The abutment drops one terrain step toward the span');
    assert(model.parts.every(p=>!p.name.startsWith('pillar-')));
    assert.deepEqual(new Set(model.parts.flatMap(p=>p.source_pixels.map(s=>s[0]))),new Set([id]));
    for(const [u,v] of abutment.uv0){
      const offset=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
      const [r,g,b,a]=atlas.rgba.subarray(offset,offset+4);
      assert(a===255&&Math.max(r,g,b)-Math.min(r,g,b)<15,'Abutment UV only uses neutral stone');
    }
  }
});

test('Main catalog and assembly editor both select the authored scenery proposal',async()=>{
  const id='object-1',row=rows.find(row=>row.id===id);
  const proposal={id,status:'authored-object',file:'objects/object-1.json'};
  const files={
    '/data/catalog.json':{rows:[row]},'/proposal-data/index.json':{rows:[proposal]},
    '/proposal-data/objects/object-1.json':{variants:[{file:'meshes/new.json',label:'Ruční návrh'}]},
    '/proposal-data/meshes/new.json':{texture_file:'atlases/new.png',parts:[]},
    '/assembly-reviews/object-1/0.json':{variants:[],active:null},
  };
  const read=async file=>{assert(Object.hasOwn(files,file),file);return files[file];};
  const [preview,assembly]=await Promise.all([describePreview(row,proposal,read),describeObject(id,read)]);
  assert.deepEqual(preview.variants,assembly.variants);
  assert.deepEqual(preview.sprites,row.sprites);
  assert.deepEqual(assembly.sprites,row.sprites);
  const model=await loadPreview(preview,0,read,async file=>file);
  assert.equal(model.texture,'/proposal-data/atlases/new.png');
  const updated=[{id:3908},{id:3909}];
  files['/proposal-data/objects/object-1.json'].sprites=updated;
  const [updatedPreview,updatedAssembly]=await Promise.all([describePreview(row,proposal,read),describeObject(id,read)]);
  assert.deepEqual(updatedPreview.sprites,updated);
  assert.deepEqual(updatedAssembly.sprites,updated);
});

test('Composed industries stand on the native layouts with every tile in its place',()=>{
  // Copied by hand from src/table/build_industry.h, so a parser slip shows.
  assert.deepEqual(nativeLayouts(0)[0],[[1,1,0],[1,2,2],[0,0,5],[1,0,6],[2,0,3],[2,2,3]]);
  assert.deepEqual(nativeLayouts(29)[1],[[0,1,137],[0,2,137],[0,3,137],[1,0,137],[1,1,137],[1,2,137],[2,1,137]]);
  for(const number of COMPOSED){
    const id=`industry-${number}`,recipe=MAP_OBJECT_TRACES[id],trace=composedIndustry(id),layouts=nativeLayouts(number);
    const stages=recipe.frames.length/layouts.length;
    // The old candy factory recipe called the wrapped present bare ground.
    const renamed=l=>number===27?l.replace('Holá zem','Zabalená v dárkovém papíru').replace('Rozestavěno · obal','Rozbalená napůl'):l;
    assert.deepEqual(trace.frames.map(f=>f.label),recipe.frames.map(f=>renamed(f.label)));
    if(number===32)trace.frames.forEach((f,i)=>
      // Tile 148+k stands on ground sprite 4721+k; the recipe took its phases from the animation table.
      assert.deepEqual(f.industryLayout.map(l=>parseInt(l[2])-148+4721),recipe.frames[i].materialGround.map(g=>g[2])));
    else if(number===35)trace.frames.forEach((f,i)=>assert.deepEqual(f.industryLayout.map(l=>l[2]),[164,i?`165:${i}`:165,166]));
    else trace.frames.forEach((f,i)=>{
      const plan=layouts[Math.floor(i/stages)];
      if(i%stages===0)return assert.deepEqual(f.industryLayout,plan);
      // An unfinished industry is the same layout, every tile in the frame that draws what the old recipe drew.
      // Before the first building sprite there is only the native ground.
      if(!f.industryLayout)return assert(plan.every(l=>!nativeStages(l[2])[0].sprite)&&f===recipe.frames[i],`industry-${number} ${f.label} is still hand-made`);
      assert.deepEqual(f.industryLayout.map(([x,y,t])=>[x,y,parseInt(t)]),plan);
      if(number!==27&&(number!==31||i<3))for(const n of recipe.frames[i].sources)if(plan.some(l=>nativeStages(l[2]).some(e=>e.sprite===n)))
        // An old frame may still name a drawing that this stage has already replaced.
        assert(f.sources.includes(n)||plan.some(l=>{const q=nativeStages(l[2]),at=q.findIndex(e=>e.sprite===n);return at>=0&&q.slice(at+1).some(e=>e.sprite!==n&&f.sources.includes(e.sprite));}),`industry-${number} ${f.label}: sprite ${n} is not shown`);
    });
    // The old recipe was read off the drawings independently of the table.
    for(const [k,layout] of layouts.entries())assert.deepEqual(layout.map(([x,y])=>`${16*y},${16*x}`).sort(),
      (recipe.frames[k*stages].materialGround??recipe.frames[k*stages].tiles.map(({x,z})=>[x,z])).map(([x,z])=>`${x},${z}`).sort(),id);
  }
});

test('Composition only moves tile models and keeps every texel',()=>{
  const [layout]=nativeLayouts(25),alone=new Map();
  const {model,atlas}=composeIndustry(layout,(recipe,texture)=>{
    const id=layout[alone.size][2],sprites=spritesFor('industry-25'),built=traceMapObject(recipe,n=>sprites.get(n),texture);
    alone.set(id,built);return built;
  },'atlas');
  let at=0;
  const texel=(a,[u,v])=>a.rgba.readUInt32BE((Math.floor(v*a.height)*a.width+Math.floor(u*a.width))*4);
  for(const [x,y,id] of layout)for(const part of alone.get(id).model.parts){
    const moved=model.parts[at++];
    assert.deepEqual(moved.positions,part.positions.map(([px,py,pz])=>[px+y,py,pz+x]));
    // A lopsided inner point; the exact centre can fall on a texel border.
    for(let i=0;i<part.indices.length;i+=3){
      const inner=uv=>[0,1].map(k=>[.371,.341,.288].reduce((sum,w,j)=>sum+w*uv[part.indices[i+j]][k],0));
      assert.equal(texel(atlas,inner(moved.uv0)),texel(alone.get(id).atlas,inner(part.uv0)));
    }
  }
  assert.equal(at,model.parts.length);
});

test('Blender fountains keep one body through all phases and split it from the jets',()=>{
  const sprites=new Map(JSON.parse(readFileSync(root+'/sprites.json')).filter(s=>s.climate===3&&s.id>=4721&&s.id<=4736)
    .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  let body;
  for(let n=0;n<8;n++){
    const [active,dry]=MAP_OBJECT_TRACES[`industry-tile-${148+n}`].frames;
    assert.deepEqual([active.sources,dry.sources],[[4721+n,4729+n],[4721+n]]);
    const geometry=active.components[0].parts();
    body??=geometry;
    assert.deepEqual(geometry,body,'The jets move, the fountain does not');
    assert.deepEqual(dry.components.map(c=>c.parts()),[body]);
    assert.equal(solids(body.filter(p=>p.name==='nozzle')),4);
    const {model}=traceMapObject(active,id=>sprites.get(id),'atlas');
    for(const part of model.parts){
      const own=/spray/.test(part.name)?4729+n:4721+n;
      assert(part.source_pixels.every(([id])=>id===own),`${part.name} samples only its own drawing`);
    }
    assert(model.parts.some(p=>/spray/.test(p.name)));
  }
});

test('Cutting a scene into tiles keeps its whole surface',()=>{
  const flat=(name,x0,z0,x1,z1,y=0)=>({name,positions:[[x0,y,z0],[x0,y,z1],[x1,y,z1],[x1,y,z0]],normals:Array(4).fill([0,1,0]),
    uv0:[[0,0],[0,1],[1,1],[1,0]],indices:[0,1,2,0,2,3],source_pixels:Array(4).fill([1,0,0])});
  // Relief over 2 x 1 tiles, a hut that leans over the border, a long conveyor.
  const model={parts:[flat('1-grass',0,0,2,1),flat('1-hut',.7,.2,1.2,.6,1),flat('1-conveyor',.1,.8,1.9,.9,2)]};
  const atlas={width:2,height:2,rgba:Buffer.alloc(16,255)},area=part=>{let sum=0;for(let i=0;i<part.indices.length;i+=3){
    const [a,b,c]=part.indices.slice(i,i+3).map(k=>part.positions[k]);sum+=Math.abs((b[0]-a[0])*(c[2]-a[2])-(c[0]-a[0])*(b[2]-a[2]))/2;}return sum;};
  const cuts=[0,1].map(x=>cutTile({model,atlas},x,0,'t').model.parts.map(p=>[p.name.split(':')[1],+area(p).toFixed(6)]));
  assert.deepEqual(cuts,[[['1-grass',1],['1-hut',.2],['1-conveyor',.09]],[['1-grass',1],['1-conveyor',.09]]]);
});

test('Toy press and toffee drill keep one body while their moving parts follow the game',()=>{
  const sprites=new Map(JSON.parse(readFileSync(root+'/sprites.json')).filter(s=>s.climate===3&&(s.id===3981||s.id===4675||s.id>=4709&&s.id<=4720||s.id>=4763&&s.id<=4767))
    .map(meta=>[meta.id,{id:meta.id,meta,...decodePNG(readFileSync(root+'/'+meta.file))}]));
  const low=(parts,name)=>extent(parts[name],1)[0],still=(parts,moving)=>Object.entries(parts).filter(([n])=>!moving.test(n));
  const press=MAP_OBJECT_TRACES['industry-tile-143'].frames.filter(f=>f.components),poses=press.map(sceneParts);
  assert.deepEqual(press.map(f=>f.nativeStep),[0,10,23,30,47,49]);
  for(const p of poses)assert.deepEqual(still(p,/^(press|clay|duck)/),still(poses[0],/^(press|clay|duck)/));
  // The stamp comes down by image_3 of _industry_anim_offs_toys.
  assert.deepEqual(poses.map(p=>Math.round(low(poses[0],'press-head')-low(p,'press-head'))),[0,0,6,29,0,0]);
  assert.deepEqual(poses.map(p=>[Boolean(p.clay),Boolean(p['duck-body'])].map(Number).join('')),['00','10','10','01','01','00']);
  const drill=MAP_OBJECT_TRACES['industry-tile-165'].frames,steps=drill.map(sceneParts);
  assert.deepEqual(drill.map(f=>f.nativeStep),[0,4,8,12]);
  for(const p of steps)assert.deepEqual(still(p,/^drill-(rod|bit)/),still(steps[0],/^drill-(rod|bit)/));
  assert.deepEqual(steps.map(p=>+(2*(low(steps[0],'drill-bit')-low(p,'drill-bit'))).toFixed(2)),[0,2,10,3]);
  for(const f of [...press,...drill])for(const p of traceMapObject(f,n=>sprites.get(n),'atlas').model.parts)
    assert(p.source_pixels.every(([n])=>sprites.has(n)),p.name);
});

test('Construction stages show the same building earlier in time on the native ground',()=>{
  const list=JSON.parse(readFileSync(new URL('./blender/models/stages.json',import.meta.url))),weak=[];
  assert(list.length>=110);
  for(const {tile,also,sprite,ground,origin,at} of list){
    const drawn=nativeStages(tile).slice(0,3).filter(s=>s.sprite===sprite);
    assert(drawn.some(s=>s.ground===ground&&String(s.origin)===String(origin)),`${tile}/${sprite}`);
    for(const id of [tile,...also]){
      const key=`industry-tile-${id}`,frames=MAP_OBJECT_TRACES[key].frames.filter((f,i)=>i&&(at?i===at:f.sources?.includes(sprite)));
      assert(frames.length&&frames.every(f=>f.stage),key+' '+sprite);
    }
    const key=`industry-tile-${tile}`,frame=MAP_OBJECT_TRACES[key].frames.find(f=>f.stage&&f.sprite===sprite),load=n=>rowSprite(key,n);
    const {model,atlas}=traceMapObject(frame,load,'atlas'),im=rowSprite(key,sprite);
    for(const part of model.parts){
      assert(part.positions.flat().every(Number.isFinite),part.name);
      for(const [n,x,y] of part.source_pixels??[]){const q=load(n);assert.equal(q.rgba[(y*q.width+x)*4+3],255,`${key} ${sprite} ${part.name}`);}
    }
    const {building_iou}=buildingScore(model,atlas,shapeTarget(im,frame.anchor));
    // Drawings that show less than the shape: the bank strip beside its other half,
    // the wire glass of 104 pixels, and foundations drawn floating above the ground.
    if(building_iou<({2186:.2,4739:.35,2051:.45}[sprite]??.6))weak.push([tile,sprite,building_iou]);
  }
  assert.deepEqual(weak,[]);
});

test('The last yards and the annex are real shapes, and the annex keeps its passage',()=>{
  const faces=id=>MAP_OBJECT_TRACES['industry-tile-'+id].frames[0].parts().flatMap(p=>p.faces.map(f=>[p.name,f]));
  // A person can walk under the canopy: nothing crosses x=5, z=4 below 6 px (tile units).
  for(const [name,f] of faces(9)){
    const span=k=>[Math.min(...f.map(v=>v[k])),Math.max(...f.map(v=>v[k]))],[x,y,z]=[0,1,2].map(span);
    assert(!(x[0]<5&&x[1]>5&&z[0]<4&&z[1]>4&&y[0]<6&&y[1]>.5),'Clearance below the canopy: '+name);
  }
  for(const [id,least] of [[9,.95],[42,.92],[55,.92]]){
    const key='industry-tile-'+id,frame=MAP_OBJECT_TRACES[key].frames[0],{model,atlas}=traceMapObject(frame,n=>rowSprite(key,n),'atlas');
    const {building_iou}=buildingScore(model,atlas,shapeTarget(rowSprite(key,frame.sprite),frame.anchor));
    assert(building_iou>=least,`${key} ${building_iou}`);
  }
  assert.equal(MAP_OBJECT_TRACES['industry-tile-124'].frames[0].sprite,2149);
});

test('Depots, stations, docks and locks follow the native drawing and leave the way free',()=>{
  const rows=new Map(JSON.parse(readFileSync(root+'/catalog.json')).rows.map(r=>[r.id,r]));
  // Way through the tile in x,z: door directions NE, SE, SW, NW, or straight along z (even) or x (odd).
  const door=n=>[[5.8,0,10.2,8],[8,5.8,16,10.2],[5.8,8,10.2,16],[0,5.8,8,10.2]][n],through=n=>n%2?[0,5.8,16,10.2]:[5.8,0,10.2,16];
  const way={'rail-depot':door,'road-depot':door,'bus-stop':n=>n<4?door(n):through(n),'truck-stop':n=>n<4?door(n):through(n),
    'rail-station':through,'rail-waypoint':through,'road-waypoint':through,'ship-depot':n=>n<4?null:through(n),lock:through};
  // Lattice roofs and wire mesh are too thin for a high score; half of ship-depot-0 is drawn by its neighbour.
  const least=id=>/^rail-station-[4-7]|^ship-depot/.test(id)?.7:/^(truck-stop|lock)/.test(id)?.87:.89;
  for(const [id,[ground,...sprites]] of Object.entries(STRUCTURES)){
    const trace=MAP_OBJECT_TRACES[id],row=rows.get(id);
    assert.equal(trace.category,2,id);
    const known=new Set(row.sprites.map(s=>s.id));
    if(!id.startsWith('dock-'))assert(known.has(ground),id+' ground');
    for(const [n] of sprites)assert(known.has(n),`${id} sprite ${n}`);
    if(!sprites.length)continue;
    const load=n=>rowSprite(id,n),frame=trace.frames[0],{model,atlas}=traceMapObject(frame,load,'atlas');
    const at=structureLayers(id).all.map(([n,x,z])=>{const s=load(n);return {s,l:s.meta.offset[0]+2*(x-z),t:s.meta.offset[1]+x+z};});
    const left=Math.min(...at.map(a=>a.l)),top=Math.min(...at.map(a=>a.t));
    const box={left,top,width:Math.max(...at.map(a=>a.l+a.s.width))-left,height:Math.max(...at.map(a=>a.t+a.s.height))-top};
    const drawn=new Uint8Array(box.width*box.height);
    for(const {s,l,t} of at)for(let i=0;i<s.width*s.height;i++)if(s.rgba[i*4+3]>=250)drawn[((i/s.width|0)+t-top)*box.width+i%s.width+l-left]=1;
    const view=render(model,atlas,box,{sy:32});let both=0,either=0;
    drawn.forEach((d,i)=>{const m=view.rgba[i*4+3]>0;both+=d&&m;either+=d||m;});
    assert(both/either>=least(id),`${id} outline ${(both/either).toFixed(3)}`);
    const [kind,n]=[id.slice(0,id.lastIndexOf('-')),+id.slice(id.lastIndexOf('-')+1)],free=way[kind]?.(n);
    if(!free)continue;
    const low=kind==='lock'?9:1,[x0,z0,x1,z1]=free;
    for(const part of frame.components.flatMap(c=>c.parts()))for(const f of part.faces){
      const over=(k,a,b)=>Math.min(...f.map(v=>v[k]))<b-.01&&Math.max(...f.map(v=>v[k]))>a+.01;
      assert(!(over(0,x0,x1)&&over(2,z0,z1)&&over(1,low,low+6)),`${id}: ${part.name} blocks the way`);
    }
  }
});

test('Bridges, tunnels, signals and crossings show every state and leave room for vehicles',()=>{
  const rows=new Map(JSON.parse(readFileSync(root+'/catalog.json')).rows.map(r=>[r.id,r])),seen=new Map();
  for(const [id,{tiles,frames}] of Object.entries(FRAMED)){
    const trace=MAP_OBJECT_TRACES[id],known=new Set(rows.get(id).sprites.map(s=>s.id)),kind=id.split('-')[0];
    assert.equal(trace.category,2,id);
    assert.equal(trace.frames.length,frames.length,id);
    frames.forEach((_,k)=>{
      const layers=structureLayers(id,k),frame=trace.frames[k];
      for(const [name,list] of Object.entries(layers))if(!['ground','all'].includes(name))for(const [n] of list)assert(known.has(n),`${id} sprite ${n}`);
      // Rows that differ only by a palette share one shape.
      const key=JSON.stringify(layers.all);if(seen.has(key))return assert.equal(frame.components.length,seen.get(key));seen.set(key,frame.components.length);
      const load=n=>rowSprite(id,n),{model,atlas}=traceMapObject(frame,load,'atlas');
      const at=layers.all.map(([n,x,z])=>{const s=load(n);return {s,l:s.meta.offset[0]+2*(x-z),t:s.meta.offset[1]+x+z};});
      const left=Math.min(...at.map(a=>a.l)),top=Math.min(...at.map(a=>a.t));
      const box={left,top,width:Math.max(...at.map(a=>a.l+a.s.width))-left,height:Math.max(...at.map(a=>a.t+a.s.height))-top};
      const drawn=new Uint8Array(box.width*box.height);
      for(const {s,l,t} of at)for(let i=0;i<s.width*s.height;i++)if(s.rgba[i*4+3]>=250)drawn[((i/s.width|0)+t-top)*box.width+i%s.width+l-left]=1;
      const view=render(model,atlas,box,{sy:32});let both=0,either=0;
      drawn.forEach((d,i)=>{const m=view.rgba[i*4+3]>0;both+=d&&m;either+=d||m;});
      assert(both/either>=(kind==='tunnel'?.88:.92),`${id} frame ${k} outline ${(both/either).toFixed(3)}`);
      // Clear way as [x0,z0,x1,z1,y0,y1]: over the level deck, or in front of the tunnel mouth.
      const way=kind==='bridge'?[5.6,17,10.4,63,10,21]:kind==='tunnel'?[[6,12,10,16,1,8],[0,6,4,10,1,8],[6,0,10,4,1,8],[12,6,16,10,1,8]][k]:null;
      if(!way)return;
      const [x0,z0,x1,z1,y0,y1]=way;
      for(const part of frame.components.flatMap(c=>c.parts()))for(const f of part.faces){
        const over=(i,a,b)=>Math.min(...f.map(v=>v[i]))<b-.01&&Math.max(...f.map(v=>v[i]))>a+.01;
        assert(!(over(0,x0,x1)&&over(2,z0,z1)&&over(1,y0,y1)),`${id} frame ${k}: ${part.name} blocks the way`);
      }
    });
    assert.equal(tiles,kind==='bridge'?5:1);
  }
});

test('Tracks and roads show exactly the sprites that the game stacks',()=>{
  const rows=new Map(JSON.parse(readFileSync(root+'/catalog.json')).rows.map(r=>[r.id,r])),done=new Map();
  for(let type=0;type<4;type++)for(let bits=1;bits<64;bits++){
    const id=`rail-${type}-${bits}`,trace=MAP_OBJECT_TRACES[id];
    assert.deepEqual(trace.sources,rows.get(id).sprites.map(s=>s.id),id);
    for(const [name,faces] of Object.entries(trackMeshes(type,bits)))for(const p of faces.flat())assert(p[0]>=0&&p[0]<=16&&p[2]>=0&&p[2]<=16&&p[1]>=0&&p[1]<=1.3,`${id} ${name}`);
    const key=JSON.stringify(trackSprites(type,bits));if(done.has(key))continue;done.set(key,id);
    const load=n=>rowSprite(id,n),{model,atlas}=traceMapObject(trace.frames[0],load,'atlas'),view=render(model,atlas,{left:-32,top:0,width:64,height:32},{sy:32});
    let same=0,all=0;const drawn=Buffer.alloc(64*32*4);
    for(const n of trace.sources){const s=load(n),l=s.meta.offset[0]+32,t=s.meta.offset[1];for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){const i=(y*s.width+x)*4;if(s.rgba[i+3]>=250)s.rgba.copy(drawn,((y+t)*64+x+l)*4,i,i+4);}}
    for(let o=0;o<drawn.length;o+=4)if(drawn[o+3]){all++;same+=view.rgba.readUInt32BE(o)===drawn.readUInt32BE(o);}
    assert(same/all>=.9,`${id} shows ${(same/all).toFixed(3)} of the drawing`);
  }
  assert.equal(done.size,3*63);
  for(let bits=1;bits<16;bits++){
    const id=`road-0-${bits}`,trace=MAP_OBJECT_TRACES[id];
    assert.deepEqual([...trace.extraSprites].sort(),rows.get(id).sprites.map(s=>s.id).sort(),id);
    assert.equal(trace.frames.length,3,id);
    // Tram: every sprite of the row in one of the grounds or in the wires, and nothing across the way of a tram.
    const key=`road-1-${bits}`,tram=MAP_OBJECT_TRACES[key],shown=new Set(tram.frames.flatMap(f=>f.sources));
    assert.deepEqual(rows.get(key).sprites.map(s=>s.id).filter(n=>!shown.has(n)),[],key);
    for(const part of tram.frames[0].components[1].parts())for(const p of part.faces.flat())if(p[1]<13)assert(part.name.startsWith('post'),`${part.name} of ${key} hangs into the way`);
    // The publisher loads only the listed sources.
    traceMapObject(tram.frames[2],n=>{assert(tram.frames[2].sources.includes(n),`${key} hides sprite ${n}`);return rowSprite(key,n);},'atlas');
  }
});

for(const part of [1,2,3,4])test(`Vehicles match all eight native views and stand on their wheels, part ${part}`,()=>{
  const rows=new Map(JSON.parse(readFileSync(root+'/catalog.json')).rows.map(r=>[r.id,r])),here=new URL('./blender/models/',import.meta.url);
  const has=new Set(JSON.parse(readFileSync(new URL('vehicles.json',here))).flatMap(v=>v.uses.map(u=>u.join('@'))));
  for(const row of rows.values())if(row.id.startsWith('engine-')){ // every engine, in every climate that has it
    const n=+row.id.split('-')[1];
    for(const c of engineClimates(n))assert(has.has(`${n}@${c}`),`${row.id} has no model in climate ${c}`);
  }
  for(const {id,uses,category,sprites,loaded,loadedShape} of JSON.parse(readFileSync(new URL('vehicles.json',here))).filter((_,i)=>i%4===part-1)){
    const own=id.split('@')[0],climate=+(id.split('@')[1]??engineClimates(+own.split('-')[1])[0]);
    for(const [engine,c] of uses){
      const row='engine-'+engine;assert.equal(rows.get(row).category,category,row);
      for(const n of [...sprites,...(loaded??[])])assert(rowSprite(`${row}@${c}`,n).rgba.equals(rowSprite(id,n).rgba),`${row} in climate ${c} is drawn differently from ${id}`);
    }
    const frames=MAP_OBJECT_TRACES[own].frames.filter(f=>f.sourceClimate===climate);assert.equal(frames.length,loaded?2:1,id);
    frames.forEach((frame,k)=>{
      const load=n=>rowSprite(id,n),{model,atlas}=traceMapObject(frame,load,'atlas'),{views}=JSON.parse(readFileSync(new URL(`vehicle-${k&&loadedShape||id}.json`,here)));
      const low=Math.min(...model.parts.flatMap(p=>p.positions.map(v=>v[1])));assert(low>-1.5&&low<2.5,`${id} stands at ${low}`);
      let sum=0;
      (k?loaded:sprites).forEach((n,d)=>{
        const s=load(n),[l,t]=s.meta.offset,box={left:l-4,top:t-4,width:s.width+8,height:s.height+8},view=render(turned(model,d,views[d],-1),atlas,box,{sy:32});let both=0,either=0;
        for(let y=0;y<box.height;y++)for(let x=0;x<box.width;x++){const u=x-4,v=y-4,a=u>=0&&v>=0&&u<s.width&&v<s.height&&s.rgba[(v*s.width+u)*4+3]>=250,m=view.rgba[(y*box.width+x)*4+3]>0;both+=a&&m;either+=a||m;}
        sum+=both/either;
      });
      assert(sum/8>=.8,`${id} frame ${k} outline ${(sum/8).toFixed(3)}`);
    });
  }
});
