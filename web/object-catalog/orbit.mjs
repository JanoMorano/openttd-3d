// GPL-2.0-only. The other three camera yaws, and how much of them is invented.
//
// A town sprite exists for one viewing angle only. Projection-mapped texture is
// therefore truthful just on the surfaces the artist actually drew; everything
// else carries pixels copied from a side the sprite never showed. Our camera
// turns, so this measures exactly how much of each yaw the viewer cannot trust.
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {render,turn,enlarge,strip} from './iso-render.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));
const YAWS=[0,1,2,3];

/** One frame wide enough for every yaw, so the contact sheet stays aligned. */
function commonFrame(model,sy){
  let left=Infinity,top=Infinity,right=-Infinity,bottom=-Infinity;
  for(const azimuth of YAWS)for(const part of model.parts)for(const position of part.positions){
    const v=turn(position,azimuth),x=(v[0]-v[2])*32,y=(v[0]+v[2])*16-v[1]*sy;
    left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);
  }
  const pad=1;
  return {left:Math.floor(left)-pad,top:Math.floor(top)-pad,
    width:Math.ceil(right-left)+pad*2+1,height:Math.ceil(bottom-top)+pad*2+1};
}

/** Green where the sprite really saw this surface, magenta where it did not. */
function trustMask(view){
  const rgba=Buffer.alloc(view.width*view.height*4);
  for(let i=0;i<view.width*view.height;i++){
    if(view.rgba[i*4+3]===0)continue;
    const made=view.fabricated[i];
    rgba[i*4]=made?255:0;rgba[i*4+1]=made?0:220;rgba[i*4+2]=made?255:0;rgba[i*4+3]=255;
  }
  return {width:view.width,height:view.height,rgba};
}

/**
 * Buildings and industry are treated as axially symmetric, so the half-turn view
 * should show the same thing as the front. How far it misses says how much the
 * recipe's own shape, not its texture, breaks that promise.
 */
function halfTurnMatch(front,back){
  let both=0,one=0,delta=0;
  for(let i=0;i<front.width*front.height;i++){
    const a=front.rgba[i*4+3]>0,b=back.rgba[i*4+3]>0;
    if(a&&b){both++;delta+=Math.hypot(front.rgba[i*4]-back.rgba[i*4],front.rgba[i*4+1]-back.rgba[i*4+1],front.rgba[i*4+2]-back.rgba[i*4+2]);}
    else if(a||b)one++;
  }
  return {colour_delta:both?Number((delta/both/441.67).toFixed(4)):0,
    silhouette_mismatch:both+one?Number((one/(both+one)).toFixed(4)):0};
}

/** Put the render row above the trust row. */
function stack(top,bottom,gap=2){
  const width=Math.max(top.width,bottom.width),height=top.height+gap+bottom.height;
  const rgba=Buffer.alloc(width*height*4);
  for(const [image,offset] of [[top,0],[bottom,top.height+gap]])
    for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
      const s=(y*image.width+x)*4;image.rgba.copy(rgba,((offset+y)*width+x)*4,s,s+4);
    }
  return {width,height,rgba};
}

export async function orbit(study,output,{sy=16,scale=4}={}){
  study=path.resolve(study);output=path.resolve(output);
  assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep)),'Output must be a new directory under project build/');
  const manifest=JSON.parse(await readFile(path.join(study,'manifest.json')));
  const atlas=decodePNG(await readFile(path.join(study,'atlas.png')));
  await mkdir(output); // Deliberately fails if a previous run is already there.
  const rows=[];
  for(const state of manifest.native){
    const model=JSON.parse(await readFile(path.join(study,state.file)));
    const frame=commonFrame(model,sy);
    const views=YAWS.map(azimuth=>render(model,atlas,frame,{sy,azimuth}));
    const yaws=views.map((view,azimuth)=>{
      let visible=0,made=0;
      for(let i=0;i<frame.width*frame.height;i++){
        if(view.rgba[i*4+3]===0)continue;visible++;if(view.fabricated[i])made++;
      }
      return {azimuth,visible,fabricated:made,fabricated_share:visible?Number((made/visible).toFixed(4)):0};
    });
    const sheet=stack(strip(views.map(v=>enlarge(v,scale))),strip(views.map(v=>enlarge(trustMask(v),scale))));
    const name=state.file.replace('.json','')+'-orbit.png';
    await writeFile(path.join(output,name),encodePNG(sheet),{flag:'wx'});
    const worst=yaws.reduce((a,b)=>b.fabricated_share>a.fabricated_share?b:a);
    const half=halfTurnMatch(views[0],views[2]);
    rows.push({state:state.state,name:state.name,model:state.file,frame:[frame.width,frame.height],
      yaws,worst_yaw:worst.azimuth,worst_fabricated_share:worst.fabricated_share,
      half_turn:half,sheet:name});
  }
  const report={schema:1,study:path.relative(root,study),yaws:YAWS,
    measure:'half_turn compares yaw 0 with yaw 2, which match for a truly symmetric object; fabricated_share is the fraction of visible pixels whose surface was back-facing in the sprite, so its texture was copied from a side the artist never drew.',
    rows};
  await writeFile(path.join(output,'orbit.json'),JSON.stringify(report,null,2)+'\n',{flag:'wx'});
  return report;
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length!==4){console.error('Usage: node web/object-catalog/orbit.mjs <study-dir> <new-build-output>');process.exitCode=1;}
  else{
    const report=await orbit(process.argv[2],process.argv[3]);
    for(const r of report.rows)console.log(`${r.model}: fabricated ${r.yaws.map(y=>(y.fabricated_share*100).toFixed(1)+'%').join(' ')} | half-turn colour ${(r.half_turn.colour_delta*100).toFixed(1)}% silhouette ${(r.half_turn.silhouette_mismatch*100).toFixed(1)}%`);
  }
}
