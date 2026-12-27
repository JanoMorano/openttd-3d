// GPL-2.0-only. Acceptance metric: render a model under OpenTTD's own isometric
// projection and compare it with the sprite it was derived from.
//
// Projection (src/viewport.cpp RemapCoords, ZOOM_BASE 1, TILE_SIZE 16):
//   screen.x = (wy - wx) * 2        screen.y = (wy + wx) - wz
// Catalog meshes are y-up with x/z spanning one tile, so wx=z*16, wy=x*16 and
//   screen.x = (x - z) * 32         screen.y = (x + z) * 16 - y * sy
// sy is the one unknown: how many world units one model y unit stands for.
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {render} from './iso-render.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));

/** Place a decoded sprite into screen space using its own native offset. */
const placed=(image,offset)=>({...image,left:offset[0],top:offset[1]});

/** Paint sprites back-to-front into one screen-space RGBA frame. */
function composite(layers,frame){
  const rgba=Buffer.alloc(frame.width*frame.height*4);
  for(const layer of layers)for(let y=0;y<layer.height;y++)for(let x=0;x<layer.width;x++){
    const s=(y*layer.width+x)*4;if(layer.rgba[s+3]===0)continue;
    const fx=layer.left+x-frame.left,fy=layer.top+y-frame.top;
    if(fx<0||fy<0||fx>=frame.width||fy>=frame.height)continue;
    layer.rgba.copy(rgba,(fy*frame.width+fx)*4,s,s+4);
  }
  return {...frame,rgba};
}

/** Silhouette agreement and mean colour distance over the overlap. */
function compare(source,target){
  let both=0,only_source=0,only_target=0,delta=0;
  for(let i=0;i<source.width*source.height;i++){
    const a=source.rgba[i*4+3]>0,b=target.rgba[i*4+3]>0;
    if(a&&b){both++;delta+=Math.hypot(source.rgba[i*4]-target.rgba[i*4],source.rgba[i*4+1]-target.rgba[i*4+1],source.rgba[i*4+2]-target.rgba[i*4+2]);}
    else if(a)only_source++;else if(b)only_target++;
  }
  const union=both+only_source+only_target;
  return {iou:union?both/union:0,covered:both,missing:only_source,extra:only_target,colour_delta:both?delta/both/441.67:0};
}

/** Source | render | overlay, enlarged, for eyeballing next to the numbers. */
function contactSheet(source,target,scale){
  const w=source.width*3+4,h=source.height,rgba=Buffer.alloc(w*h*4);
  for(let y=0;y<h;y++)for(let x=0;x<source.width;x++){
    const i=(y*source.width+x)*4;
    source.rgba.copy(rgba,(y*w+x)*4,i,i+4);
    target.rgba.copy(rgba,(y*w+source.width+2+x)*4,i,i+4);
    const a=source.rgba[i+3]>0,b=target.rgba[i+3]>0,at=(y*w+source.width*2+4+x)*4;
    if(a||b){rgba[at]=b?0:255;rgba[at+1]=a&&b?255:0;rgba[at+2]=a?0:255;rgba[at+3]=255;}
  }
  const big=Buffer.alloc(w*scale*h*scale*4);
  for(let y=0;y<h*scale;y++)for(let x=0;x<w*scale;x++){
    const s=(Math.floor(y/scale)*w+Math.floor(x/scale))*4;rgba.copy(big,(y*w*scale+x)*4,s,s+4);
  }
  return {width:w*scale,height:h*scale,rgba:big};
}

export async function reproject(study,exportDir,output){
  study=path.resolve(study);exportDir=path.resolve(exportDir);output=path.resolve(output);
  assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep)),'Output must be a new directory under project build/');
  const manifest=JSON.parse(await readFile(path.join(study,'manifest.json')));
  const sprites=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const atlas=decodePNG(await readFile(path.join(study,'atlas.png')));
  const sprite=async id=>{
    const record=sprites.find(s=>s.climate===0&&s.id===id);assert.ok(record,`Sprite ${id} missing from export`);
    return placed(decodePNG(await readFile(path.join(exportDir,record.file))),record.offset);
  };
  await mkdir(output); // Deliberately fails if a previous run is already there.
  const rows=[];
  for(const state of manifest.native){
    const model=JSON.parse(await readFile(path.join(study,state.file)));
    const ground=await sprite(state.ground_sprite),building=await sprite(state.source_sprite);
    const left=Math.min(ground.left,building.left),top=Math.min(ground.top,building.top);
    const frame={left,top,
      width:Math.max(ground.left+ground.width,building.left+building.width)-left,
      height:Math.max(ground.top+ground.height,building.top+building.height)-top};
    const source=composite([ground,building],frame);
    // One model y unit is one tile, by construction of the recipe compiler, so the
    // canonical scale is the measurement. Fitting the bounding box to -offset.y is
    // only meaningful for a full-tile footprint, where the highest point sits over
    // the north corner; for a centred building it silently rescales the model.
    const peak=Math.max(...model.parts.flatMap(p=>p.positions.map(v=>v[1])));
    const sy=16;
    const fitted_scale=Number((-building.top/peak).toFixed(3));
    const target=render(model,atlas,frame,{sy});
    const measured=compare(source,target);
    // Secondary: does a small whole-pixel shift explain part of the disagreement?
    let best={...measured,dx:0,dy:0};
    for(let dy=-3;dy<=3;dy++)for(let dx=-3;dx<=3;dx++){
      if(!dx&&!dy)continue;
      const shifted=render(model,atlas,{...frame,left:frame.left-dx,top:frame.top-dy},{sy});
      const score=compare(source,shifted);if(score.iou>best.iou)best={...score,dx,dy};
    }
    // Reference: the same model read as "one y unit is one tile", unfitted.
    const fitted=compare(source,render(model,atlas,frame,{sy:-building.top/peak}));
    const name=`${state.file.replace('.json','')}-vs-${state.source_sprite}`;
    await writeFile(path.join(output,name+'.png'),encodePNG(contactSheet(source,target,6)),{flag:'wx'});
    rows.push({state:state.state,name:state.name,model:state.file,source_sprite:state.source_sprite,ground_sprite:state.ground_sprite,
      frame:[frame.width,frame.height],model_peak:Number(peak.toFixed(4)),sy,fitted_scale,
      iou:Number(measured.iou.toFixed(4)),iou_shifted:Number(best.iou.toFixed(4)),shift:[best.dx,best.dy],
      iou_at_fitted_scale:Number(fitted.iou.toFixed(4)),
      colour_delta:Number(measured.colour_delta.toFixed(4)),pixels:{covered:measured.covered,missing:measured.missing,extra:measured.extra},
      sheet:name+'.png'});
  }
  const report={schema:1,study:path.relative(root,study),export:path.relative(root,exportDir),
    projection:'screen.x=(x-z)*32, screen.y=(x+z)*16-y*sy',
    note:'iou is measured at the canonical scale of one tile per model y unit; iou_at_fitted_scale rescales the model onto -offset.y and is only meaningful for full-tile footprints.',
    rows};
  await writeFile(path.join(output,'reprojection.json'),JSON.stringify(report,null,2)+'\n',{flag:'wx'});
  return report;
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length!==5){console.error('Usage: node web/object-catalog/reproject.mjs <study-dir> <native-export> <new-build-output>');process.exitCode=1;}
  else{
    const report=await reproject(process.argv[2],process.argv[3],process.argv[4]);
    for(const r of report.rows)console.log(`state ${r.state} ${r.model} vs ${r.source_sprite}: IoU ${r.iou.toFixed(3)} (shift ${r.shift.join(',')} -> ${r.iou_shifted.toFixed(3)}), colour ${(r.colour_delta*100).toFixed(1)}%, +${r.pixels.extra}/-${r.pixels.missing} px`);
  }
}
