// GPL-2.0-only. OBJ round trip between the catalog and Blender keeps trace units.
import test from 'node:test';
import assert from 'node:assert/strict';
import {catalogToOBJ,objToParts} from './obj-format.mjs';
import {build} from '../sprite-trace.mjs';

const model={parts:[
  {name:'wall',positions:[[0,0,0],[1,0,0],[1,.5,0],[0,.5,0]],indices:[0,1,2,0,2,3]},
  {name:'ground',positions:[[0,0,0],[1,0,0],[1,0,1]],indices:[0,1,2]},
]};

test('catalog tile units become trace units and come back as mesh parts',()=>{
  const parts=objToParts(catalogToOBJ(model,{skip:['ground']}));
  assert.deepEqual(parts.map(p=>p.name),['wall']);
  assert.deepEqual(parts[0].faces,[[[0,0,0],[16,0,0],[16,16,0]],[[0,0,0],[16,16,0],[0,16,0]]]);
});

test('Blender quads stay quads, n-gons become fans, negative indices resolve',()=>{
  const parts=objToParts('o a\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv .5 1.5 0\nf 1 2 3 4\nf -5/1/1 -4 -3 -1 -2\n');
  assert.equal(parts[0].faces.length,1+3);
  assert.equal(parts[0].faces[0].length,4);
});

test('mesh parts build into named quads with normals',()=>{
  const quads=build([{kind:'mesh',name:'roof',faces:[[[0,8,0],[0,8,16],[16,8,16],[16,8,0]]]}]);
  assert.equal(quads[0].part,'roof');
  assert.deepEqual(quads[0].normal.map(Math.round),[0,1,0]);
});
