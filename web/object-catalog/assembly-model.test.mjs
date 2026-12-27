import test from 'node:test';
import assert from 'node:assert/strict';
import {modelBounds,cellBounds,panelBounds,clipModel,composeAssembly,defaultRecipe} from './assembly-model.js';

function box(low=[0,0,0],high=[2,2,2],expanded=false){
  const [x,y,z]=low,[X,Y,Z]=high;
  const faces=[[[x,y,z],[x,y,Z],[x,Y,Z],[x,Y,z]],[[X,y,Z],[X,y,z],[X,Y,z],[X,Y,Z]],
    [[x,y,Z],[x,y,z],[X,y,z],[X,y,Z]],[[x,Y,z],[x,Y,Z],[X,Y,Z],[X,Y,z]],
    [[X,y,z],[x,y,z],[x,Y,z],[X,Y,z]],[[x,y,Z],[X,y,Z],[X,Y,Z],[x,Y,Z]]];
  const part={positions:[],normals:[],uv0:[],colours:[],indices:[],uv_repeat0:[],uv_rect:[]};
  for(let f=0;f<6;f++){
    const n=[[-1,0,0],[1,0,0],[0,-1,0],[0,1,0],[0,0,-1],[0,0,1]][f],offset=part.positions.length;
    for(const c of expanded?[0,1,2,0,2,3]:[0,1,2,3]){
      const p=faces[f][c];part.positions.push(p);part.normals.push(n);part.uv0.push([p[0]/2,p[1]/2]);
      part.colours.push([.8,.6,.4,1]);part.uv_repeat0.push([p[0]*20,p[1]*20]);part.uv_rect.push([.1,.2,.4,.8]);
    }
    part.indices.push(...(expanded?[0,1,2,3,4,5]:[0,1,2,0,2,3]).map(i=>offset+i));
  }
  return {parts:[part],source_key:'target:native-0',preview_bounds:[[-99,-99,-99],[99,99,99]]};
}
function triangle(){return {parts:[{positions:[[0,0,0],[2,0,0],[0,2,0]],normals:[[0,0,1],[0,0,1],[0,0,1]],
  indices:[0,1,2],uv0:[[0,0],[1,0],[0,1]],colours:[[1,0,0,1],[0,1,0,1],[0,0,1,1]],
  uv_repeat0:[[0,0],[40,0],[0,40]],uv_rect:[[.1,.2,.3,.4],[.1,.2,.3,.4],[.1,.2,.3,.4]]}]};}
function area(model){let sum=0;for(const p of model.parts)for(let i=0;i<p.indices.length;i+=3){
  const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
  sum+=Math.hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0])/2;
}return sum;}
function winding(model){for(const p of model.parts)for(let i=0;i<p.indices.length;i+=3){
  const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
  const cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
  assert(cross.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>1e-10,'normal and winding disagree');
}}
const close=(actual,expected)=>assert(actual.every((v,i)=>Math.abs(v-expected[i])<1e-9),`${actual} != ${expected}`);

test('tight world bounds and literal cell/panel orientation ignore preview framing',()=>{
  const m=box();m.parts[0].instance=[2,0,0,5,0,3,0,-1,0,0,4,9];
  assert.deepEqual(modelBounds(m),[[5,-1,9],[9,5,17]]);
  const b=[[0,0,0],[4,8,12]];
  assert.deepEqual(cellBounds(b,0),[[0,0,6],[2,4,12]]);
  assert.deepEqual(cellBounds(b,6),[[2,4,0],[4,8,6]]);
  assert.deepEqual(panelBounds(b,0),[[0,0,11.04],[2,4,12]]);
  assert.deepEqual(panelBounds(b,4),[[3.68,0,6],[4,4,12]]);
  assert.deepEqual(panelBounds(b,8),[[2,0,0],[4,4,.96]]);
  assert.deepEqual(panelBounds(b,12),[[0,0,0],[.32,4,6]]);
});

test('arbitrary triangles interpolate every attribute and declare uncapped cuts',()=>{
  const m=triangle(),before=structuredClone(m),out=clipModel(m,[[0,0,-1],[1,2,1]]);
  assert.equal(area(out),1.5);assert.match(out.cut_surface_status,/open|uncapped/);
  const p=out.parts[0],i=p.positions.findIndex(v=>v[0]===1&&v[1]===0);
  assert(i>=0);close(p.uv0[i],[.5,0]);close(p.colours[i],[.5,.5,0,1]);
  close(p.uv_repeat0[i],[20,0]);close(p.uv_rect[i],[.1,.2,.3,.4]);
  assert.deepEqual(m,before);winding(out);
});

test('indexed and expanded box cuts stay closed with reused faces and interpolated source UV',()=>{
  for(const expanded of [false,true]){
    const out=clipModel(box(undefined,undefined,expanded),[[0,0,1],[1,1,2]]);
    assert.match(out.cut_surface_status,/closed/);assert.equal(area(out),6);winding(out);
    assert.deepEqual(modelBounds(out),[[0,0,1],[1,1,2]]);
    for(const p of out.parts)for(let i=0;i<p.positions.length;i++)close(p.uv_repeat0[i],p.uv0[i].map(v=>v*40));
  }
});

test('affine instances bake tint and inverse transpose normals, correcting reflected winding',()=>{
  const m=triangle();m.parts[0].instance=[-2,0,0,4,0,3,0,5,1,0,4,6];m.parts[0].tint=[.5,.5,.5,.5];
  const out=clipModel(m,[[-100,-100,-100],[100,100,100]]),p=out.parts[0];
  assert.equal(p.instance,undefined);assert.equal(p.tint,undefined);assert.deepEqual(modelBounds(out),[[0,5,6],[4,11,8]]);
  close(p.normals[0],[1/Math.sqrt(5),0,2/Math.sqrt(5)]);close(p.colours[0],[.5,0,0,.5]);winding(out);
});

test('default eight-cell identity retains the exact surface and donor metadata without mutation',()=>{
  const m=box(),before=structuredClone(m),recipe=defaultRecipe('target','native-0'),sources=new Map([['target:native-0',m]]);
  assert.equal(recipe.slots.length,8);assert.equal(recipe.panels.length,16);
  const out=composeAssembly(m,recipe,sources);assert.equal(area(out),24);assert.deepEqual(modelBounds(out),[[0,0,0],[2,2,2]]);
  assert(out.parts.every(p=>p.source_key==='target:native-0'));assert.deepEqual(out.assembly_recipe,recipe);
  assert.deepEqual(m,before);assert.notEqual(out.parts[0].positions,m.parts[0].positions);winding(out);
});

test('copied cells fit unlike donor dimensions, rotation and mirror keep winding and UV attached',()=>{
  const target=box(),donor=box([10,20,30],[18,24,42]),before=structuredClone(donor),recipe=defaultRecipe('target','native-0');
  recipe.slots=Array(8).fill(null);recipe.slots[6]={object:'donor',variant:'v',piece:0,rotation:90,mirror:true};
  const out=composeAssembly(target,recipe,new Map([['donor:v',donor]]));
  modelBounds(out).forEach((b,i)=>close(b,[[1,1,0],[2,2,1]][i]));assert(out.parts.every(p=>p.source_key==='donor:v'));
  const p=out.parts.find(p=>p.positions.some(v=>Math.abs(v[0]-1)<1e-9&&Math.abs(v[1]-1)<1e-9&&Math.abs(v[2])<1e-9));
  assert(p);const at=p.positions.findIndex(v=>Math.abs(v[0]-1)<1e-9&&Math.abs(v[1]-1)<1e-9&&Math.abs(v[2])<1e-9);
  close(p.uv0[at],[5,10]);close(p.uv_repeat0[at],[200,400]);assert.deepEqual(donor,before);winding(out);
  assert.throws(()=>composeAssembly(target,recipe,new Map()),/donor|source|zdroj/i);
});

test('panels override only their skin and automatically align side normals while preserving body',()=>{
  const target=box(),donor=box([10,20,30],[18,24,42]),recipe=defaultRecipe('target','native-0');
  recipe.panels[4]={object:'donor',variant:'v',piece:0,rotation:0,mirror:false};
  const out=composeAssembly(target,recipe,new Map([['target:native-0',target],['donor:v',donor]]));
  const donated=out.parts.filter(p=>p.source_key==='donor:v'),body=out.parts.filter(p=>p.source_key==='target:native-0');
  assert(donated.length&&body.length);modelBounds({parts:donated}).forEach((b,i)=>close(b,[[1.84,0,1],[2,1,2]][i]));
  assert(body.some(p=>p.positions.some(v=>v[0]===0&&v[1]===2&&v[2]===0)));
  assert(donated.some(p=>p.normals.some(n=>n[0]>.99)));winding(out);
  const cornerUV=(parts,point)=>{for(const p of parts){const at=p.positions.findIndex(v=>v.every((x,k)=>Math.abs(x-point[k])<1e-9));if(at>=0)return p.uv0[at];}assert.fail('Missing transformed corner');};
  close(cornerUV(donated,[2,0,2]),[5,10]);
  recipe.panels[4].rotation=90;recipe.panels[4].mirror=true;
  const rotated=composeAssembly(target,recipe,new Map([['target:native-0',target],['donor:v',donor]]));winding(rotated);
  modelBounds({parts:rotated.parts.filter(p=>p.source_key==='donor:v')}).forEach((b,i)=>close(b,[[1.84,0,1],[2,1,2]][i]));
  close(cornerUV(rotated.parts.filter(p=>p.source_key==='donor:v'),[2,1,1]),[5,10]);
});

test('empty slots remain empty, invalid recipes fail explicitly, flat identity stays available',()=>{
  const m=box(),recipe=defaultRecipe('target','native-0');recipe.slots.fill(null);
  assert.equal(composeAssembly(m,recipe,new Map()).parts.length,0);
  recipe.slots[0]={object:'target',variant:'native-0',piece:8,rotation:0,mirror:false};
  assert.throws(()=>composeAssembly(m,recipe,new Map([['target:native-0',m]])),/cell|piece|díl|index/i);
  const flat=triangle();flat.source_key='flat:v';
  assert.equal(area(composeAssembly(flat,defaultRecipe('flat','v'),new Map([['flat:v',flat]]))),2);
});

test('catalog numeric variant indices reference original sources and survive recipe serialization',()=>{
  const m=box();m.source_key='target:3';const recipe=defaultRecipe('target',3);
  const out=composeAssembly(m,recipe,new Map([['target:3',m]]));
  assert.equal(area(out),24);assert.equal(out.assembly_recipe.slots[0].variant,3);assert.equal(out.parts[0].source_key,'target:3');
});

test('signal-2-0 near-parallel instance triangles stay inside cell6 after sequential plane cuts',()=>{
  // Exact triangle8 / part3 shared by both Stuj and Volno exported variants.
  const m=triangle();Object.assign(m.parts[0],{positions:[[1,0,1],[1,0,0],[1,1,0]],normals:[[1,0,0],[1,0,0],[1,0,0]],
    instance:[-1.3659808839605603e-9,0,.03125,2.6875,0,.1875,0,.3125,-.03125,0,-1.3659808839605603e-9,2.1875]});
  const bounds=[[2.703124997951029,.328125,2.0624999959020576],[2.75,.65625,2.156249997951029]],out=clipModel(m,bounds);
  // Its minimum world Z (2.156249998634019) exceeds the cell maximum: the
  // original EPS classification fabricated an intersection with this cell.
  assert.equal(out.parts.length,0);for(const p of out.parts)for(const v of p.positions)assert(v.every((x,k)=>x>=bounds[0][k]-1e-9&&x<=bounds[1][k]+1e-9),`Escaped sequential clip: ${v}`);
  for(const p of out.parts)for(const uv of p.uv0)assert(uv.every(v=>v>=-1e-9&&v<=1+1e-9),'UV was extrapolated outside the source triangle');
});
