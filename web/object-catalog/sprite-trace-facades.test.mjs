import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync} from 'node:fs';
import * as trace from './sprite-trace.mjs';
import {authentic,mirror} from './sprite-skin-prototype.mjs';
import {project} from './sprite-skin-prototype.mjs';
import {exportHouse} from './sprite-trace-export.mjs';
import {decodePNG} from './png-rgba.mjs';

const g={x0:-.625,x1:15.875,z0:-.875,z1:15.375,eaves:42.5,xp0:1.875,zp0:1.375,x1p:14.25,z1p:7.375,hp:5.5};
const shape=q=>{const [a,b,c]=q.corners;return {a,u:b.map((v,k)=>v-a[k]),v:c.map((v,k)=>v-b[k])};};
const size=e=>Math.max(1,Math.round(Math.hypot(e[0],e[1]/2,e[2])*2));
test('the nearest hit projects back to the sampled pixel on either triangle',()=>{
  const wall=trace.build([{kind:'box',name:'wall',x0:0,y0:0,z0:0,x1:10,y1:10,z1:1}]).find(q=>q.kind==='wall-z0');
  for(const screen of [[5,-1.5],[15,3.5]]){
    const {point}=trace.surfaceAt(screen,[wall]);
    assert.deepEqual(project(point).map(v=>+v.toFixed(6)),screen);
  }
});
test('house-0 back facades preserve texel height and horizontal position across cell seams',()=>{
  const quads=trace.build(trace.TRACES[0].parts(g)),skins=new Map();
  for(const q of quads){q.seen=authentic(q.normal);if(!q.seen)continue;
    const {a,u,v}=shape(q),width=size(u),height=size(v),rgba=Buffer.alloc(width*height*4),axis=Math.abs(q.normal[0])>.99?2:0;
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const p=a.map((n,k)=>n+u[k]*(x+.5)/width+v[k]*(y+.5)/height);
      rgba.set([Math.round(p[1]*4),Math.round((p[axis]+1)*8),120,255],(y*width+x)*4);
    }skins.set(q.kind,{width,height,rgba});
  }
  for(const q of quads.filter(q=>!q.seen&&Math.abs(q.normal[1])<1e-8)){
    // The fallback is the exact pre-fix export path, so RED exercises the
    // observed stretching rather than merely complaining about a missing API.
    const texture=trace.borrowSkin?trace.borrowSkin(q,quads,skins).texture:mirror(skins.get(trace.borrowFrom(q,quads,skins)));
    const {a,u,v}=shape(q),width=size(u),height=size(v),axis=Math.abs(q.normal[0])>.99?2:0;
    assert.equal(texture.width,width,q.kind+' must keep its own texel width');
    assert.equal(texture.height,height,q.kind+' must keep its own texel height');
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const p=a.map((n,k)=>n+u[k]*(x+.5)/width+v[k]*(y+.5)/height),at=(y*width+x)*4;
      assert(Math.abs(texture.rgba[at]-p[1]*4)<4,q.kind+' borrowed a different floor');
      assert(Math.abs(texture.rgba[at+1]-(p[axis]+1)*8)<5,q.kind+' repeated another horizontal cell');
    }
  }
});

test('house-0 keeps the grey window bay across the whole left wall at 180 degrees',()=>{
  const folder=mkdtempSync('build/v2/house0-grey-wall-test-'),manifest=exportHouse(0,folder);
  const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file)),scale=manifest.scale;
  const page=surface=>manifest.texture_pages.find(p=>!p.state_sprite&&p.surface===surface);
  const donor=page('walls-1-0-x0');
  const wall=['walls-0-2-z0','walls-0-1-z0','walls-0-0-z0'].map(page);
  const texel=(p,x,y)=>{
    const [left,top]=p.atlas_rect,index=((top+y*scale)*atlas.width+left+x*scale)*4;
    return atlas.rgba.subarray(index,index+4);
  };
  let column=0;
  for(const section of wall){
    for(let x=0;x<section.texels[0];x++,column++)for(let y=0;y<section.texels[1];y++){
      assert.deepEqual(texel(section,x,y),texel(donor,5+column%6,y),`Grey window pattern changes at ${column},${y}`);
    }
  }
  assert.equal(page('walls-2-0-x0').borrowed_from,'walls-2-2-x1','Right facade must use its original donor');
});

test('a trapezoid roof uses both triangles of its UV square, including the fourth corner',()=>{
  const q=trace.build([{kind:'frustum',name:'roof',x0:2,z0:2,x1:12,z1:12,y0:10,X0:4,Z0:4,X1:10,Z1:10,y1:16}]).find(q=>q.kind==='roof-z1');
  const frame={left:-40,top:-40,width:100,height:100},sprite={width:100,height:100,rgba:Buffer.alloc(100*100*4)};
  for(let y=0;y<100;y++)for(let x=0;x<100;x++)sprite.rgba.set([x,y,0,255],(y*100+x)*4);
  for(const [samplePixelCells,sample] of [[false,Math.round],[true,Math.floor]]){
    q.samplePixelCells=samplePixelCells;
    const t=trace.skinVisible(q,[q],sprite,frame);
    for(let y=0;y<t.height;y++)for(let x=0;x<t.width;x++){
      const u=(x+.5)/t.width,v=(y+.5)/t.height,[a,b,c,d]=q.corners;
      const p=a.map((n,k)=>u>=v?n+(u-v)*(b[k]-n)+v*(c[k]-n):n+u*(c[k]-n)+(v-u)*(d[k]-n));
      const [sx,sy]=project(p),at=(y*t.width+x)*4;
      assert.equal(t.rgba[at],sample(sx-frame.left),'Roof U must follow the actual fourth corner and sampling mode');
      assert.equal(t.rgba[at+1],sample(sy-frame.top),'Roof V must follow the actual fourth corner and sampling mode');
    }
  }
});
test('the hidden L-roof slope borrows original roof pixels instead of a grey placeholder',()=>{
  const quads=trace.build(trace.TRACES[2].parts(trace.TRACES[2].read([-18,-15]))),skins=new Map();
  for(const q of quads){q.seen=authentic(q.normal);if(q.seen)skins.set(q.kind,{width:2,height:2,rgba:Buffer.from(Array(4).fill([160,90,40,255]).flat())});}
  const q=quads.find(q=>q.kind==='roof-slope-5'),borrowed=trace.borrowSkin(q,quads,skins);
  assert(borrowed.sources.length,'Unseen roof slope has no provenance-bearing donor');
  assert(borrowed.texture.rgba[0]===160&&borrowed.texture.rgba[1]===90);
});
test('House-95 keeps light grey antenna pixels off the finished blue roof',()=>{
  const folder=mkdtempSync('build/v2/house95-sheet-roof-test-'),manifest=exportHouse(95,folder);
  const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file));
  const slopes=manifest.texture_pages.filter(p=>!p.state_sprite&&/^roof-home-roof-x[01]$/.test(p.surface));
  assert.equal(slopes.length,2);
  const rear=slopes.find(p=>p.surface.endsWith('x0'));
  const front=slopes.find(p=>p.surface.endsWith('x1'));
  assert.equal(rear.borrowed_from,front.surface);
  const texel=(page,x,y)=>{
    const [left,top]=page.atlas_rect;
    const at=((top+y*manifest.scale)*atlas.width+left+x*manifest.scale)*4;
    return atlas.rgba.subarray(at,at+4);
  };
  assert.deepEqual(rear.texels,front.texels);
  for(let y=0;y<front.texels[1];y++)for(let x=0;x<front.texels[0];x++){
    assert.deepEqual(texel(rear,x,y),texel(front,front.texels[0]-1-x,y));
  }
  for(const {surface,atlas_rect:[left,top,width,height]} of slopes){
    let grey=0;
    for(let y=0;y<height;y+=manifest.scale)for(let x=0;x<width;x+=manifest.scale){
      const at=((top+y)*atlas.width+left+x)*4,[r,g,b,a]=atlas.rgba.subarray(at,at+4);
      if(a&&r>=35&&Math.max(r,g,b)-Math.min(r,g,b)<12)grey++;
    }
    assert.equal(grey,0,`${surface} contains ${grey} light grey texels`);
  }
});
test('House-0 B grey wing uses the original brown roof material on its crown and bevels',()=>{
  const folder=mkdtempSync('build/v2/house0b-crown-test-'),manifest=exportHouse(0,folder,1);
  const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file));
  const surfaces=['roof-rear-top','roof-rear-z0','roof-rear-z1'];
  for(const surface of surfaces){
    const {atlas_rect:[left,top,width,height]}=manifest.texture_pages.find(p=>p.surface===surface&&!p.state_sprite);
    for(let y=0;y<height;y+=manifest.scale)for(let x=0;x<width;x+=manifest.scale){
      const at=((top+y)*atlas.width+left+x)*4,[r,g,b,a]=atlas.rgba.subarray(at,at+4);
      assert(a===255&&r<=132&&g>=16&&r-g>=16&&g-b>=12,`${surface} contains foreign texels ${[r,g,b,a]}`);
    }
  }
});
test('House-102 does not repeat the dark entrance on the rear snow courses',()=>{
  const folder=mkdtempSync('build/v2/house102-rear-snow-test-'),manifest=exportHouse(102,folder);
  const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file));
  const rear=manifest.texture_pages.filter(p=>!p.state_sprite&&!p.from_drawing&&p.surface.startsWith('igloo-band-'));
  assert(rear.length>0);
  for(const band of [0,1,2,3,4,5]){
    const panels=manifest.texture_pages.filter(p=>!p.state_sprite&&p.surface.startsWith(`igloo-band-${band}-`));
    for(const sector of [10,11,12,13,14,15,16,17,18,19,20,21,22]){
      const panel=panels.find(p=>p.surface===`igloo-band-${band}-${sector}`);
      assert(panel&&!panel.from_drawing&&new RegExp(`^igloo-band-${band}-[2-7]$`).test(panel.borrowed_from),panel?.surface);
    }
  }
  for(const {surface,atlas_rect:[left,top,width,height]} of rear){
    for(let y=0;y<height;y+=manifest.scale)for(let x=0;x<width;x+=manifest.scale){
      const at=((top+y)*atlas.width+left+x)*4,[r,g,b,a]=atlas.rgba.subarray(at,at+4);
      assert(!a||Math.max(r,g,b)>100,`${surface} borrowed the entrance shadow`);
    }
  }
});
for(const id of [66,67,68,69])test(`House-${id} mirrors complete front facades and fits the narrow end`,()=>{
  const folder=mkdtempSync(`build/v2/hotel${id}-rear-mirror-test-`),manifest=exportHouse(id,folder);
  const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file));
  const pages=new Map(manifest.texture_pages.filter(p=>!p.state_sprite).map(p=>[p.surface,p]));
  const pixel=(page,x,y)=>atlas.rgba.readUInt32BE(((page.atlas_rect[1]+y*manifest.scale)*atlas.width+page.atlas_rect[0]+x*manifest.scale)*4);
  const pairs=[...['west','east'].flatMap((wing,w)=>Array.from({length:w?4:5},(_,i)=>[
    `walls-${wing}-0-${i}-z0`,`walls-${wing}-0-${i}-z1`,
  ])),['walls-east-0-0-x0','walls-east-0-3-x1']];
  for(const [target,source] of pairs){
    const a=pages.get(target),b=pages.get(source),[w,h]=a.texels;
    assert.equal(a.borrow_mode,'mirrored-surface',target);
    assert.equal(a.borrowed_from,source,target);
    assert.deepEqual(a.texels,b.texels,target);
    for(let y=0;y<h;y++)for(let x=0;x<w;x++)assert.equal(pixel(a,x,y),pixel(b,w-1-x,y),target);
  }
  const rear=pages.get('walls-west-0-0-x0'),[w,h]=rear.texels;
  const front=[1,2,3].map(i=>pages.get(`walls-west-0-${i}-z1`));
  const adjacent=pages.get('walls-west-0-0-z0');
  assert.equal(w,36);
  for(let y=0;y<h;y++){
    assert.equal(pixel(rear,0,y),pixel(adjacent,adjacent.texels[0]-1,y),`${rear.surface} corner, row ${y}`);
    const row=front.flatMap(p=>Array.from({length:p.texels[0]},(_,x)=>pixel(p,x,y)));
    const left=Math.floor((row.length-w)/2);
    for(let x=3;x<w;x++)assert.equal(pixel(rear,x,y),row[left+w-1-x],rear.surface);
  }
  assert.deepEqual(rear.borrowed_surfaces,[...front.map(p=>p.surface),'walls-west-0-0-z1']);
  for(const i of [1,2,3])assert.deepEqual(pages.get(`roof-east-roof-z0-${i}`).borrowed_surfaces,[`roof-east-roof-z1-${i}`]);
});

test('paired hotels do not repeat orange masonry or stretched occlusion stripes across the rear cross roofs',()=>{
  for(const id of [66,68]){
    const folder=mkdtempSync(`build/v2/hotel${id}-roof-colour-test-`),manifest=exportHouse(id,folder);
    const atlas=decodePNG(readFileSync(folder+'/'+manifest.atlas.file));
    for(const wing of ['east','west']){
      const roof=manifest.texture_pages.find(p=>p.surface===`roof-${wing}-cross-roof-x0`&&!p.state_sprite);
      assert.equal(roof?.borrowed_from,`roof-${wing}-cross-roof-x1`);
      const [left,top,width,height]=roof.atlas_rect;
      for(let x=0;x<width;x+=manifest.scale){
        let last,run=0;
        for(let y=0;y<height;y+=manifest.scale){
          const at=((top+y)*atlas.width+left+x)*4,[r,g,b,a]=atlas.rgba.subarray(at,at+4);
          assert(a&& (r<=g+18||r<=b+25),`${roof.surface} has a hole or orange masonry`);
          const colour=atlas.rgba.readUInt32BE(at);
          run=colour===last?run+1:1;
          assert(run<height/manifest.scale/2,`${roof.surface} repeats a texel over half the pitch`);
          last=colour;
        }
      }
    }
  }
});
test('house-37 split roof pitches keep original texture on the back of each roof cell',()=>{
  const t=trace.TRACES[37],geometry={...t.read([-12,-9]),xa:9.625,zb:6.125,xt:6.375,wing:6};
  const quads=trace.build(t.parts(geometry)),skins=new Map();
  for(const q of quads){q.seen=authentic(q.normal);if(q.seen)skins.set(q.kind,{width:2,height:2,rgba:Buffer.from(Array(4).fill([140,70,60,255]).flat())});}
  for(const q of quads.filter(q=>!q.seen&&q.part==='roof'&&q.normal[1]>0)){
    const source=q.kind.replace('-z0-','-z1-');
    assert.deepEqual(trace.borrowSkin(q,quads,skins).sources,[source],q.kind+' must borrow its own roof cell after snapping');
  }
});
test('unequal L-roof pitches borrow a sloping donor after source registration',()=>{
  const t=trace.TRACES[44],geometry={...t.read([-18,-3]),x0:2.125,z0:3.125,x1:12.875,xa:10.125,zb:6.625,top:9.5,ix0:.5,ix1:1.25,iz0:1,iz1:1.5};
  const quads=trace.build(t.parts(geometry)),skins=new Map();
  for(const q of quads){q.seen=authentic(q.normal);if(q.seen){
    const width=size(shape(q).u);
    skins.set(q.kind,{width,height:1,rgba:Buffer.from(Array(width).fill([125,115,65,255]).flat())});
  }}
  for(const q of quads.filter(q=>!q.seen&&q.kind.startsWith('roof-slope-'))){
    const result=trace.borrowSkin(q,quads,skins);
    assert.deepEqual(result.sources,[q.kind==='roof-slope-0'?'roof-slope-4':'roof-slope-3'],q.kind+' must borrow the longer opposite pitch');
    assert.equal(result.texture.rgba[0],125);
  }
});
test('a leaning office facade keeps its upper red donor above the lower grey facade',()=>{
  const t=trace.TRACES[19],quads=trace.build(t.parts(t.read([-28,-47]))),skins=new Map();
  for(const q of quads){q.seen=authentic(q.normal);if(q.seen)skins.set(q.kind,{width:8,height:32,rgba:Buffer.from(Array(256).fill(q.kind==='walls-front'?[180,80,50,255]:[100,110,120,255]).flat())});}
  const back=quads.find(q=>q.kind==='walls-z0-high'),result=trace.borrowSkin(back,quads,skins);
  assert(result.sources.includes('walls-front'),'The leaning red upper floor was replaced by the lower grey wall');
});
