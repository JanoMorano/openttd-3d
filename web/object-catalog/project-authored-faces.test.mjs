import test from 'node:test';
import assert from 'node:assert/strict';
import {bakePartiallyExposedFaces,projectAuthoredFaces} from './project-authored-faces.mjs';

test('sprite UVs replace only the front opaque face on a shared projection', () => {
  const back = [[.25,.10,.35],[.25,.10,.20],[.25,.25,.20],[.25,.25,.35]];
  const front = back.map(point => point.map(value => value + .125));
  const makePart = () => ({
    positions: [...back, ...front],
    normals: Array(8).fill([1,0,0]),
    uv0: Array(8).fill([0,0]),
    source_pixels: Array(8).fill([9, 1, 1]),
  });
  const source = {id:17, width:64, height:64, rgba:Buffer.alloc(64 * 64 * 4, 255)};
  const offset = [-15,-15], rect = [8,8,256,256], atlas = {width:272,height:272};
  const part = makePart();

  assert.equal(projectAuthoredFaces(part, source, offset, rect, 4, atlas), 1);
  assert.deepEqual(part.uv0.slice(0,4), Array(4).fill([0,0]));
  assert.deepEqual(part.source_pixels[4], [17,11,21]);
  assert(part.uv0.slice(4).every(([u,v]) => u > 0 && v > 0));

  // This transparent pixel is in the front face's bounding rectangle,
  // but above the sloping top edge of the face itself.
  source.rgba[(14 * source.width + 11) * 4 + 3] = 0;
  const clearFace = makePart();
  assert.equal(projectAuthoredFaces(clearFace, source, offset, rect, 4, atlas), 1);
  assert.deepEqual(clearFace.uv0, part.uv0);

  source.rgba[(21 * source.width + 11) * 4 + 3] = 0;
  const withHole = makePart();
  assert.equal(projectAuthoredFaces(withHole, source, offset, rect, 4, atlas), 0);
  assert.deepEqual(withHole.uv0, Array(8).fill([0,0]));
});

test('a partly covered facade uses source pixels only in its exposed area',()=>{
  const back=[[.25,.10,.35],[.25,.10,.20],[.25,.25,.20],[.25,.25,.35]];
  const front=back.map(([x,y,z])=>[x+.125,.175+(y-.10)/2+.125,z+.125]);
  const fallback=Buffer.from([90,100,110,255]),source={id:1472,width:64,height:64,offset:[-15,-15],materialTop:0,rgba:Buffer.alloc(64*64*4,255)};
  fallback.copy(source.rgba);
  const atlas={width:64,height:1,rgba:Buffer.alloc(64*4)};
  for(let i=0;i<atlas.rgba.length;i+=4)fallback.copy(atlas.rgba,i);
  const part={positions:[...back,...front],normals:Array(8).fill([1,0,0]),uv0:Array(8).fill([0,0]),source_pixels:Array(8).fill([1472,0,0])};
  const model={material_source:1472,parts:[part]},baked=bakePartiallyExposedFaces([model],atlas,()=>source);
  assert.equal(model.partially_projected_faces,2);
  const rgba=vertex=>{
    const [u,v]=part.uv0[vertex],at=(Math.floor(v*baked.height)*baked.width+Math.floor(u*baked.width))*4;
    return baked.rgba.subarray(at,at+4);
  };
  assert.deepEqual(rgba(0),Buffer.from([255,255,255,255]));
  assert.deepEqual(rgba(3),fallback);
  assert.deepEqual(part.source_pixels[3],[1472,0,0]);
  assert.deepEqual(rgba(7),Buffer.from([255,255,255,255]));
});
