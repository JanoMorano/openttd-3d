import test from 'node:test';
import assert from 'node:assert/strict';
import {render} from './iso-render.mjs';

test('a transparent face does not hide the solid face behind it', () => {
  const positions = [[0,0,0],[.25,0,0],[0,0,.25]];
  const triangle = (offset, u) => ({
    positions: positions.map(p=>p.map(v=>v+offset)),
    uv0: positions.map(()=>[u,.5]),
    indices: [0,1,2],
  });
  const opaque = triangle(0,.75), near = triangle(.25,.25);
  const atlas = {width:2,height:1,rgba:Buffer.from([255,255,255,0,200,90,35,255])};
  const frame = {left:-8,top:0,width:16,height:8};
  const raster = parts => render({parts},atlas,frame,{sy:32}).rgba;
  const expected = raster([opaque]);
  assert.ok(expected.some((a,i)=>i%4===3&&a===255));
  for(const alpha of [0,64]){
    atlas.rgba[3]=alpha;
    assert.deepEqual(raster([near,opaque]),expected);
    assert.deepEqual(raster([opaque,near]),expected);
  }
});
