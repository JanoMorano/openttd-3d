import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {buildDraft} from './proposal-geometry.mjs';
import {render} from './iso-render.mjs';

const image={width:4,height:4,rgba:Buffer.from(Array.from({length:16},(_,i)=>[20+i*10,40+i*5,60+i*3,255]).flat()),source_sprite:7,source_file:'sprites/7.png',sha256:'fixture-pattern'};
// Mean linear RGB of the full pattern, so matching selects its complete 4×4 patch.
const part=(height=1,instance)=>({positions:[[0,0,0],[1,0,0],[0,height,0]],normals:Array(3).fill([0,0,1]),colours:Array(3).fill([.14857178266821844,.08318880079411256,.08837852067328374,1]),uv0:Array(3).fill([0,0]),indices:[0,1,2],...(instance?{instance}:{})});
const close=(actual,want)=>assert(Math.abs(actual-want)<1e-10,`${actual} != ${want}`);

test('automatic patches repeat at the same world density on tall and short triangles without changing geometry',()=>{
  const model={parts:[part(2),part(.2)]},before=structuredClone(model),draft=buildDraft(model,[image]);
  for(let i=0;i<2;i++){
    const p=draft.model.parts[i];assert(p.uv_repeat0,'Missing repeating UVs');
    assert.deepEqual(p.uv_repeat0,[[0,0],[10,0],[0,i===0?20:2]]);
    assert.deepEqual(p.positions,before.parts[i].positions);assert.deepEqual(p.normals,before.parts[i].normals);assert.deepEqual(p.indices,before.parts[i].indices);
    assert.deepEqual(p.uv0,[[8.5/48,8.5/48],[39.5/48,8.5/48],[8.5/48,39.5/48]],'Legacy UV mapping changed');
    assert.deepEqual(p.uv_rect,Array(3).fill([8.5/48,8.5/48,31/48,31/48]));
  }
  assert.deepEqual(model,before);assert.deepEqual(draft,buildDraft(model,[image]));
  assert.equal(draft.atlas.width,48);assert.equal(draft.atlas.height,48);
  assert.equal(draft.patches[0].source_sprite,7);assert.deepEqual(draft.patches[0].source_rect,[0,0,4,4]);
  for(let y=0;y<32;y++)for(let x=0;x<32;x++)assert.deepEqual(draft.atlas.rgba.subarray(((y+8)*48+x+8)*4,((y+8)*48+x+8)*4+4),image.rgba.subarray((Math.floor(y/8)*4+Math.floor(x/8))*4,(Math.floor(y/8)*4+Math.floor(x/8))*4+4));
});

test('world projection includes affine translation, scale and rotation and retains instance metadata',()=>{
  for(const [matrix,want] of [
    [[2,0,0,3,0,3,0,-2,0,0,4,5],[[30,-20],[50,-20],[30,10]]],
    [[0,0,-2,3,0,3,0,-2,2,0,0,5],[[-20,50],[-20,70],[10,50]]]
  ]){
    const p=part(1,matrix),before=structuredClone(p),out=buildDraft({parts:[p]},[image]).model.parts[0];
    assert.deepEqual(out.uv_repeat0,want);assert.deepEqual(out.instance,matrix);assert.deepEqual(p,before);
  }
});

test('CPU rasterizer samples repeated actual source pixels and preserves ordinary UV fallback',()=>{
  const draft=buildDraft({parts:[part(2)]},[image]),frame={left:0,top:-32,width:32,height:48};
  const result=render(draft.model,draft.atlas,frame);
  // Pixel centre (4.5,-23.5) is world (.140625,1.609375,0).
  // At 10 repeats/unit its phase is (.40625,.09375), source texel (1,0).
  assert.deepEqual([...result.rgba.subarray((8*32+4)*4,(8*32+4)*4+4)],[30,45,63,255]);
  const legacy=structuredClone(draft.model);delete legacy.parts[0].uv_repeat0;delete legacy.parts[0].uv_rect;
  legacy.parts[0].uv0=Array(3).fill([8.5/48,8.5/48]);
  const fallback=render(legacy,draft.atlas,frame);assert.deepEqual([...fallback.rgba.subarray((8*32+4)*4,(8*32+4)*4+4)],[20,40,60,255]);
  const transformed={parts:[{...draft.model.parts[0],instance:[1,0,0,1,0,1,0,0,0,0,1,0]}]};
  assert.deepEqual(render(transformed,draft.atlas,{...frame,left:32,top:-16}).rgba,result.rgba,'CPU instance placement differs from web');
});

test('repeat rectangles never sample outside the selected source patch, including negative phases',()=>{
  const d=buildDraft({parts:[part()]},[image]),p=d.model.parts[0];assert(p.uv_rect,'Missing repeat rectangles');
  for(const coordinate of [-100.75,-1,-.001,0,.001,.2,.999,1,30.67])for(let k=0;k<2;k++){
    const uv=p.uv_rect[0][k]+(coordinate-Math.floor(coordinate))*p.uv_rect[0][k+2],pixel=Math.floor(uv*48);
    assert(pixel>=8&&pixel<40);close((p.uv_repeat0[1][0]-p.uv_repeat0[0][0])*4,40);
  }
  for(const images of [[],[{...image,rgba:Buffer.alloc(64)}]]){
    const model={parts:[part()]},d=buildDraft(model,images);assert.equal(d.status,'needs-uv');assert.equal(d.atlas,null);assert.deepEqual(d.model,model);
  }
});

test('web renderer binds repeats with zero fallback and samples the repeating rectangle',async()=>{
  const source=await readFile(new URL('./renderer.js',import.meta.url),'utf8');
  assert.match(source,/fract\(repeatUV\)/);assert.match(source,/rectUV\.zw/);assert.match(source,/rectUV\.z>0\./);
  assert.match(source,/part\.uv_repeat0\?\.\[i\]/);assert.match(source,/part\.uv_rect\?\.\[i\]/);
});
