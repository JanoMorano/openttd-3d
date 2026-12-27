import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync} from 'node:fs';
import {TRACES,STATE_TRACES,ALTERNATE_HOUSE_TRACES,build,surfaceAt} from './sprite-trace.mjs';
import {exportHouse} from './sprite-trace-export.mjs';
import {buildHouse3Stages} from './house-3-geometry.mjs';

const insideXZ=(q,x,z)=>{let inside=false;const c=q.corners;for(let i=0,j=c.length-1;i<c.length;j=i++){
  const a=c[i],b=c[j];if((a[2]>z)!==(b[2]>z)&&x<(b[0]-a[0])*(z-a[2])/(b[2]-a[2])+a[0])inside=!inside;
}return inside;};
test('House-0 foundation leaves the back of the plot clear for separate posts',()=>{
  const trace=STATE_TRACES[1421],g=trace.read([-31,-6]),quads=build(trace.parts(g));
  const y=(x,z)=>Math.max(...quads.filter(q=>q.normal[1]>.99&&insideXZ(q,x,z)).flatMap(q=>q.corners.map(p=>p[1])));
  const x=g.x0+.5;
  assert.equal(y(x,3.5),0);
  assert.equal(y(x,7),g.eaves);
});
test('House-0 B grey wing has a flat crown between two shallow full-length bevels',()=>{
  const trace=ALTERNATE_HOUSE_TRACES[0][1],g=trace.read(),q=build(trace.parts(g));
  const grey=q.filter(face=>face.part==='roof-rear');
  const crown=grey.find(face=>face.kind==='roof-rear-top');
  assert(crown,'The grey wing ends in a flat roof, with an area at the crown');
  assert(crown.normal[1]>.999);
  const span=(corners,axis)=>Math.max(...corners.map(p=>p[axis]))-Math.min(...corners.map(p=>p[axis]));
  assert.equal(span(crown.corners,0),g.x1-g.x0);
  assert(span(crown.corners,2)>=(g.z1-g.split-g.z0)*.5);
  for(const side of ['z0','z1']){
    const bevel=grey.find(face=>face.kind==='roof-rear-'+side);
    assert(Math.abs(bevel.normal[2])>.15&&bevel.normal[1]>.82);
    assert.equal(span(bevel.corners,0),g.x1-g.x0);
  }
});
test('House-0 B red wing reaches the masonry boundary and the red crown in sprite 1425',()=>{
  const trace=ALTERNATE_HOUSE_TRACES[0][1],q=build(trace.parts(trace.read()));
  const hit=(x,y)=>surfaceAt([x+.5-31,y+.5-40],q).quad;
  assert.equal(hit(43,54).part,'brick-wing');
  assert.equal(hit(49,54).part,'walls-rear');
  for(const [x,y] of [[22,11],[31,17],[38,17]])assert.equal(hit(x,y).kind,'red-mansard-top');
});
test('house-2 leaves an actual L-shaped opening through walls and roof',()=>{
  const g=TRACES[2].read([-18,-15]),quads=build(TRACES[2].parts(g));
  const x=g.x1-.5,z=g.z1-.5;
  assert(!quads.some(q=>q.normal[1]>.01&&insideXZ(q,x,z)),'The corner for the wing is filled by the box or roof');
  assert(quads.some(q=>q.normal[1]>.01&&insideXZ(q,g.x0+1,g.z1-1)),'The long L wing must remain');
  assert(quads.some(q=>q.normal[1]>.01&&insideXZ(q,g.x1-1,g.z0+1)),'The perpendicular L wing must remain');
});
for(const [sprite,offset] of [[1430,[-18,2]],[1431,[-18,-13]]])test('house-2 construction '+sprite+' retains the same L opening',()=>{
  const t=STATE_TRACES[sprite],g=t.read(offset),quads=build(t.parts(g));
  assert(!quads.some(q=>q.normal[1]>.01&&insideXZ(q,g.x1-.5,g.z1-.5)),'Construction filled the completed house recess');
});
test('house-2 foundation cannot produce zero-width cells when a wall meets the recess',()=>{
  const t=STATE_TRACES[1430],g={...t.read([-18,2]),x1:12.625,z0:3.875,t:2},quads=build(t.parts(g));
  for(const q of quads){const [a,b,c]=q.corners,u=b.map((n,k)=>n-a[k]),v=c.map((n,k)=>n-a[k]);
    assert(Math.hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0])>1e-9,'Zero-area '+q.kind);
  }
});
test('house-3 is a Latin cross with a longer nave, not four equal arms',()=>{
  const m=buildHouse3Stages(Object.fromEntries(['wall','roof','trim','glass','dark','foundation','slab'].map(k=>[k,{source_sprite:1436,source_rect:[0,0,1,1]}])))[4];
  const west=m.modules.find(m=>m.kind==='west-nave-foundation'),east=m.modules.find(m=>m.kind==='east-nave-foundation'),north=m.modules.find(m=>m.kind==='north-transept-foundation');
  const span=(m,k)=>m.bounds[1][k]-m.bounds[0][k];
  assert(span(west,0)>span(east,0)*1.7,'The principal nave must extend beyond the short opposite arm');
  assert(span(west,0)>span(north,2)*1.7,'The nave must be longer than the transept');
});
test('house-4 retains separate rooftop volumes, entrance steps and piers under the overhang',()=>{
  const g=TRACES[4].read([-30,-48]),parts=TRACES[4].parts(g);
  for(const name of ['roof-access','roof-vent','entrance-step-0','portico-pier-0'])assert(parts.some(p=>p.name===name),'Missing '+name);
});
for(const id of [4,5])test(`House-${id} roof access owns the lifted roof detail and exposes all four walls`,()=>{
  const t=TRACES[id],g=t.read([-30,-48]),quads=build(t.parts(g));
  const hit=surfaceAt([24.5-30,13.5-48],quads);
  assert.equal(hit.quad.part,'roof-access','The light side of the stairwell was projected on the deck');
  const access=quads.filter(q=>q.part==='roof-access');
  for(const [x,z] of [[-1,0],[1,0],[0,-1],[0,1]]){
    const wall=access.find(q=>Math.abs(q.normal[0]-x)<.01&&Math.abs(q.normal[2]-z)<.01);
    assert(wall,`Missing roof access wall ${x},${z}`);
    const heights=wall.corners.map(p=>p[1]);
    assert.equal(Math.min(...heights),g.eaves);
    assert.ok(Math.max(...heights)-g.eaves>=4,'Roof access is too low to stand out from the deck');
  }
});
for(const [id,appearance] of [[0,0],[0,1],[18,0],[19,0],[95,0]])test(`House-${id} appearance ${appearance} ground reaches the entire base at floor level in every stage`,()=>{
  const folder=mkdtempSync(`build/v2/house${id}-ground-test-`),manifest=exportHouse(id,folder,appearance);
  for(const {file} of [...manifest.native,...manifest.phases]){
    const {parts:[building,ground]}=JSON.parse(readFileSync(folder+'/'+file));
    const base=building.positions.filter(p=>p[1]===0);
    const groundLevel=ground.positions[0][1];
    assert(groundLevel<=0&&groundLevel>=-.0001,file+' has a vertical gap under the walls');
    assert(ground.positions.every(p=>p[1]===groundLevel),file+' ground must be flat');
    if(base.length){
      for(const axis of [0,2]){
        const limits=positions=>positions.map(p=>p[axis]);
        assert(Math.min(...limits(ground.positions))<=Math.min(...limits(base)),file+' ground misses a base corner');
        assert(Math.max(...limits(ground.positions))>=Math.max(...limits(base)),file+' ground misses a base corner');
      }
    }
  }
});
test('House-4 and House-5 foundations keep separate freestanding piers',()=>{
  const trace=STATE_TRACES[1440],piers=trace.parts(trace.read()).filter(p=>p.name.startsWith('pillar'));
  assert.equal(piers.length,8);
  for(const [i,a] of piers.entries())for(const b of piers.slice(i+1)){
    assert(a.x1<b.x0||b.x1<a.x0||a.z1<b.z0||b.z1<a.z0,'Merged piers '+a.name+' and '+b.name);
  }
});
test('House-4 and House-5 frame has a raised pier inside its front wall',()=>{
  const frame=STATE_TRACES[1441],g=frame.read([-30,-48]),quads=build(frame.parts(g));
  const pier=surfaceAt([-7.5,-26.5],quads);
  const opening=surfaceAt([.5,-24.5],quads);
  assert.equal(pier.quad.part,'front-frame-pier');
  assert.equal(pier.point[1],g.eaves);
  assert.ok(opening.point[1]<g.eaves-5);
});
test('House-102 has a vaulted opening with depth at the original dark pixels',()=>{
  const t=TRACES[102],quads=build(t.parts(t.read()));
  const inside=surfaceAt([7.5,19.5],quads),overhead=surfaceAt([7.5,15.5],quads);
  assert.match(inside.quad.part,/^(igloo|entrance-floor)$/,'the ray reaches the lining or floor behind the arch');
  assert.match(overhead.quad.part,/^entrance-vault-/);
  assert(overhead.point[0]-inside.point[0]>.6,'The shell needs a recess behind the mouth of the tunnel');
});
test('House-102 has a round hemispherical profile and no visible flat crown',()=>{
  const t=TRACES[102],g=t.read(),dome=t.parts(g).find(p=>p.name==='igloo');
  assert(dome.rings.length>=7);
  assert(dome.rings[0].length>=24);
  for(const ring of dome.rings){
    const [,y,z]=ring[ring.length/4];
    assert(Math.abs(((z-g.cz)/g.rz)**2+(y/g.eaves)**2-1)<1e-8);
  }
  const crown=dome.rings.at(-1);
  assert(Math.max(...crown.map(p=>p[0]))-Math.min(...crown.map(p=>p[0]))<.25);
});
test('House-89 roof shaft has a rim above its recessed floor',()=>{
  for(const trace of [STATE_TRACES[4621],TRACES[89]]){
    const g=trace.read([-31,-35]),x=g.x0+g.plantX,z=g.z0+g.plantZ;
    const roof=build(trace.parts(g)).filter(q=>q.part==='roof-plant'&&q.normal[1]>.99);
    const highest=(dx,dz)=>Math.max(...roof.filter(q=>insideXZ(q,x+dx,z+dz)).flatMap(q=>q.corners.map(p=>p[1])));
    assert.equal(highest(.25,1.5),g.crown);
    assert.ok(highest(2.25,2.25)<g.crown-2&&highest(2.25,2.25)>g.eaves);
  }
});
test('House-89 courtyard has a parapet above the deck in both roof states',()=>{
  for(const trace of [STATE_TRACES[4621],TRACES[89]]){
    const g=trace.read([-31,-35]),quads=build(trace.parts(g));
    const top=(x,z)=>Math.max(...quads.filter(q=>q.normal[1]>.99&&insideXZ(q,x,z)).flatMap(q=>q.corners.map(p=>p[1])));
    const z=g.z0+2;
    assert.equal(top(g.x0+.25,z),g.eaves);
    assert.ok(top(g.x0+2,z)<g.eaves-1,'Deck must sit below the pale outer rim');
  }
});
test('House-89 dark entrance is recessed behind the front face',()=>{
  for(const trace of [STATE_TRACES[4621],TRACES[89]]){
    const g=trace.read([-31,-35]),quads=build(trace.parts(g));
    const doorway=surfaceAt([12.5-31,50.5-35],quads);
    const pier=surfaceAt([15.5-31,50.5-35],quads);
    assert.ok(doorway.point[2]<g.z1-.75);
    assert.ok(Math.abs(pier.point[2]-g.z1)<1e-8);
  }
});
test('House-64 and House-65 terrace paving sits below its three exposed edges',()=>{
  for(const id of [64,65]){
    const trace=TRACES[id],g=trace.read([-31,-29]),parts=trace.parts(g);
    const floor=parts.find(p=>p.name==='terrace');
    const edges=parts.filter(p=>p.name.startsWith('terrace-parapet-'));
    assert.equal(edges.length,3);
    assert.ok(edges.every(p=>p.y0===floor.y1&&p.y1>floor.y1));
  }
});
test('House-64 and House-65 have a full-width rear terrace behind the pitched roof',()=>{
  for(const id of [64,65]){
    const trace=TRACES[id],g=trace.read([-31,-29]),parts=trace.parts(g);
    const flat=parts.find(p=>p.name==='terrace'),pitched=parts.find(p=>p.name==='roof-shop');
    assert.equal(flat.z1,pitched.z0,'The flat roof must meet the back of the pitched roof');
    assert.deepEqual([flat.x0,flat.x1],[pitched.x0,pitched.x1],'The rear parapet spans the full width of the building');
    assert.equal(pitched.m,(pitched.z0+pitched.z1)/2,'The pitched roof must rise between the visible eaves');
    assert.equal(flat.kind,'box');
    assert.equal(pitched.kind,'gable');
    assert(pitched.ridge>pitched.eaves);
    for(const dormer of parts.filter(p=>p.name.startsWith('dormer-'))){
      assert(dormer.x0>=pitched.x0&&dormer.x1<=pitched.x1,'A dormer spills onto the flat roof');
      assert(dormer.z0>=pitched.z0&&dormer.z1<=pitched.z1,'A dormer spills onto the flat roof');
    }
  }
});
test('House-95 has raised antenna rails in both visible rows of sprite 4641',()=>{
  const trace=TRACES[95],quads=build(trace.parts(trace.read()));
  for(const [x,y] of [[35,0],[29,3],[36,3],[32,5],[30,13]]){
    const hit=surfaceAt([x+.5-25,y+.5-20],quads);
    assert.match(hit.quad.part,/^aerial-/,x+','+y+' is part of the antenna');
  }
});
test('House-95 ridge runs along the same axis as the striped eave in sprite 4641',()=>{
  const trace=TRACES[95],roof=trace.parts(trace.read()).find(p=>p.name==='roof-home');
  assert.equal(roof.axis,'z');
  const slope=build([roof]).find(q=>q.kind==='roof-home-roof-x1');
  assert.equal(slope.corners[0][0],slope.corners[1][0]);
  assert.equal(slope.corners[0][1],slope.corners[1][1]);
});
test('paired hotels have level long ridges and short transverse gables',()=>{
  for(const id of [66,67,68,69]){
    const roofs=TRACES[id].parts().filter(part=>part.kind==='gable');
    const along=roofs.filter(part=>part.axis==='x'),across=roofs.filter(part=>part.axis==='z');
    assert.equal(along.length,2);
    assert.equal(across.length,2,'Each detached peak in the source belongs to a cross roof');
    for(const roof of along){
      assert(!roof.ridgeAt,'The apparent diagonal is the projection of a level ridge');
      assert(roof.ridge>roof.eaves&&roof.ridge-roof.eaves<=8);
    }
    for(const roof of across)assert(roof.ridge>roof.eaves&&roof.ridge-roof.eaves<=11);
  }
});
test('House-108 connects both ends of the handle to the pot',()=>{
  const trace=TRACES[108],parts=trace.parts(trace.read());
  const pot=parts.find(p=>p.name==='pot');
  const handle=parts.find(p=>p.name==='handle');
  for(const ring of [handle.rings[0],handle.rings.at(-1)]){
    const [x,y,z]=ring[0].map((_,axis)=>ring.reduce((sum,p)=>sum+p[axis],0)/ring.length);
    const upper=pot.rings.findIndex(ring=>ring[0][1]>=y);
    assert.ok(upper>0,'The handle end must be below the rim');
    const [low,high]=pot.rings.slice(upper-1,upper+1);
    const f=(y-low[0][1])/(high[0][1]-low[0][1]);
    const edge=low.map((p,i)=>p.map((v,j)=>v+f*(high[i][j]-v)));
    assert.ok(insideXZ({corners:edge},x,z),'The handle end must enter the vessel wall');
  }
});
test('House-108 has one rounded loop handle and a hollow pouring spout',()=>{
  const t=TRACES[108],parts=t.parts(t.read());
  const handle=parts.find(p=>p.name==='handle'),spout=parts.find(p=>p.name==='spout');
  assert(handle?.rings.length>=9,'The handle has a single rounded profile');
  assert(spout.rings.length>=5,'The pouring end needs outer and inner rings');
  const distance=(ring)=>Math.hypot(...ring[0].map((n,k)=>n-ring[ring.length/2][k]));
  assert(distance(spout.rings.at(-2))<distance(spout.rings.at(-3)), 'The nozzle needs a recessed opening');
});
test('House-109 has a recessed slot along the dark diagonal in sprite 4698',()=>{
  const trace=TRACES[109],g=trace.read(),quads=build(trace.parts(g));
  const top=(x,z)=>Math.max(...quads.filter(q=>q.normal[1]>.99&&insideXZ(q,x,z)).flatMap(q=>q.corners.map(p=>p[1])));
  for(const z of [6.875,7.875,8.875]){
    assert.equal(top(7,z),g.eaves+1.5);
    assert.ok(top(8.125,z)<g.eaves+1,'the dark slot should cut through the top plane');
    assert.equal(top(9,z),g.eaves+1.5);
  }
});
test('House-109 protruding dial has an octagonal face',()=>{
  const g=TRACES[109].read();
  const face=build(TRACES[109].parts(g)).filter(q=>q.part==='dial'&&q.normal[2]>.99);
  const around=new Set(face.flatMap(q=>q.corners.map(([x,y,z])=>{
    assert.ok(z>g.z1);
    return `${x},${y}`;
  })));
  assert.equal(around.size,8);
});
test('House-83 portico pediment contains the original upper window',()=>{
  const trace=TRACES[83],g=trace.read(),quads=build(trace.parts(g));
  const window=surfaceAt([23.5-31,14.5-24],quads);
  const deck=surfaceAt([35.5-31,9.5-24],quads);
  assert.equal(window.quad.kind,'pediment-end-z1');
  assert.ok(window.point[1]>g.eaves+3);
  assert.equal(deck.point[1],g.eaves);
});
test('House-83 grey roof panel projects above the deck',()=>{
  const trace=TRACES[83],g=trace.read(),quads=build(trace.parts(g));
  const panel=surfaceAt([44.5-31,17.5-24],quads);
  assert.equal(panel.quad.kind,'roof-light-top');
  assert.ok(panel.point[1]>g.eaves+.5);
});
test('House-55 canopy carries the snow strip in front of the wall',()=>{
  const t=TRACES[55],g={...t.read([-26,-87]),x1:12.875};
  const quads=build(t.parts(g));
  for(const [x,y] of [[34,103],[43,99],[48,96]]){
    const hit=surfaceAt([x+.5-31,y+.5-87],quads);
    assert.equal(hit?.quad.kind,'entry-canopy-top',`source pixel ${x},${y}`);
    assert.ok(hit.point[0]>g.x1+1);
  }
});
test('House-55 has a separate small tree outside its entrance canopy',()=>{
  const t=TRACES[55],g={...t.read([-31,-87]),x1:12.875};
  const quads=build(t.parts(g));
  const hit=surfaceAt([.5,23.5],quads);
  assert.equal(hit?.quad.part,'entry-tree-crown');
  assert.ok(hit.point[2]>13.5,'The tree must sit beside the canopy');
});
test('House-19 grey roof strip projects as a raised flashing',()=>{
  const trace=TRACES[19],g={...trace.read([-28,-47]),x0:0,x1:16,zk:6,eaves:30.5,hk:36.25};
  const quads=build(trace.parts(g));
  for(const [x,y] of [[8,25],[16,29],[24,33]]){
    const hit=surfaceAt([x+.5-28,y+.5-47],quads);
    assert.equal(hit?.quad.part,'roof-flashing');
  }
});
test('Both House-19 roofs have level crowns between four sloped faces',()=>{
  const trace=TRACES[19],quads=build(trace.parts(trace.read([-28,-47])));
  for(const roof of ['red-roof','grey-roof']){
    const crown=quads.find(q=>q.kind===`${roof}-top`);
    assert(crown&&new Set(crown.corners.map(p=>p[1])).size===1,`${roof} has a level crown`);
    for(const name of ['x0','x1','z0','z1']){
      const slope=quads.find(q=>q.kind===`${roof}-${name}`);
      assert(slope&&slope.normal[1]>0&&slope.normal[1]<1,`${roof} has sloped face ${name}`);
    }
  }
});
test('House-64 and House-65 have both gables on the front roof slope',()=>{
  for(const id of [64,65]){
    const trace=TRACES[id],parts=trace.parts(trace.read([-31,-29])),quads=build(parts);
    for(const {name,m,z1,eaves,ridge} of parts.filter(part=>part.name.startsWith('dormer-'))){
      const hit=surfaceAt([2*(m-z1),m+z1-eaves-(ridge-eaves)/3],quads);
      assert.equal(hit?.quad.kind,name+'-end-z1');
    }
  }
});
test('House-81 primary model leaves a gap between the two roofs',()=>{
  const trace=TRACES[81],g=trace.read(),parts=trace.parts(g);
  const main=parts.find(p=>p.name==='roof-main'),wing=parts.find(p=>p.name==='roof-wing');
  assert.ok(wing.z0-main.z1>=.5,'The grassy passage must not join the two roofs');
  const hit=surfaceAt([27.5-31,13.5-1],build(parts));
  assert.notEqual(hit?.quad.part,'roof-wing');
});
test('House-81 variants C and D project the yellow entry detail onto an aboveground face',()=>{
  for(const [slot,x,y] of [[2,52.5-31,23.5-6],[3,40.5-31,24.5-5]]){
    const trace=ALTERNATE_HOUSE_TRACES[81][slot];
    const hit=surfaceAt([x,y],build(trace.parts(trace.read())));
    assert.equal(hit?.quad.part,'entry-block');
    assert.ok(hit.point[1]>1);
  }
});
