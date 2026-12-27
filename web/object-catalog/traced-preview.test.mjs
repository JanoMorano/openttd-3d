import test from 'node:test';
import assert from 'node:assert/strict';
import {loadPreview} from './catalog-preview.js';
import {defaultRecipe} from './assembly-model.js';

test('a saved legacy facade choice cannot hide a new traced model or overwrite the choice',async()=>{
  const saved=JSON.stringify({mode:'facades',target:'house-0',pairs:[{source:'house-0',from:1,to:3}]}),reads=[];
  globalThis.window={localStorage:{getItem:()=>saved,setItem:()=>assert.fail('Saved user choices must not be changed')}};
  try{
    const model={style:'traced-from-sprite',texture_file:'atlas.png',parts:[{positions:[[0,0,0],[1,0,0],[1,1,0],[0,1,0]]}]};
    const result=await loadPreview({authored:true,object:'house-0',base:'/proposal-data/house-0/',variants:[{file:'model.json'}]},0,async url=>{
      reads.push(url);if(url.startsWith('/assembly-reviews/'))return {active:null,variants:[]};
      if(url.endsWith('manifest.json'))return {native:[{file:'model.json'}]};return model;
    },async()=>({width:1,height:1}));
    assert.deepEqual(result.parts,model.parts);assert.match(result.variant_warning,/uložen/i);
    assert.equal(window.localStorage.getItem(''),saved);
    assert(!reads.some(url=>url.endsWith('manifest.json')),'Legacy donor geometry must not be loaded');
  }finally{delete globalThis.window;}
});
test('a generic eight-cell recipe still applies to a traced model',async()=>{
  const recipe=defaultRecipe('house-0',0),texture={width:1,height:1};
  const model={style:'traced-from-sprite',texture_file:'atlas.png',parts:[{
    positions:[[0,0,0],[1,0,0],[1,1,0],[0,1,0]],normals:Array(4).fill([0,0,1]),
    colours:Array(4).fill([1,1,1,1]),uv0:[[0,0],[1,0],[1,1],[0,1]],indices:[0,1,2,0,2,3],
  }]};
  globalThis.document={createElement:()=>({getContext:()=>({fillRect(){}})})};
  try{
    const result=await loadPreview({authored:true,object:'house-0',base:'/proposal-data/house-0/',variants:[{file:'model.json'}]},0,
      async url=>url.startsWith('/assembly-reviews/')?{active:'v1',variants:[{id:'v1',recipe}]}:model,async()=>texture);
    assert.deepEqual(result.assembly_recipe,recipe,'A supported recipe must not be treated as a legacy box facade');
    assert(!result.variant_warning);assert.equal(result.texture,texture);
  }finally{delete globalThis.document;}
});
