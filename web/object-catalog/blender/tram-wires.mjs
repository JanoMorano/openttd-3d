// GPL-2.0-only. Tram overhead wires of one tile for RoadBits 1..15, read off the
// native sprites 5986+_road_backpole_sprites_1 and 5986+_road_frontwire_sprites_1.
// x,z 0..16 on the tile, y up in screen pixels; screen = (2x-2z, x+z-y).
//
// Every connected tile edge carries one gantry: a post on the edge beside the road,
// an arm over both tracks, a stay from the post top to the arm's end and two hangers.
// The gantry stands exactly on the edge, so two neighbouring tiles draw the same one
// in the same place, as the game does. Corners have a longer arm from one post to
// the middle of the tile, which pulls the outer wire of the bend outwards.
const WIRE=13.9,ARM=18.2,TOP=26,STAY=25.7;          // heights of wire, arm, post and stay foot on the post
const T=.35,THIN=.27,POST=.55;                     // thickness of wires and arms, of stays and hangers, of posts
// Across the tile: [post, inner hanger, outer hanger, end of the arm]. The drawing
// has the gantries of the two axes one pixel apart, hence two sets of numbers.
const ALONG_X=[.45,5.4,10.4,11.6],ALONG_Z=[1.58,6.05,10.85,12.02];
const GATE={
  nw:{bit:1,at:(v,y)=>[0,y,v],row:ALONG_X,edge:[0,0,1]},
  sw:{bit:2,at:(v,y)=>[v,y,16],row:ALONG_Z,edge:[1,0,0]},
  se:{bit:4,at:(v,y)=>[16,y,v],row:ALONG_X,edge:[0,0,1]},
  ne:{bit:8,at:(v,y)=>[v,y,0],row:ALONG_Z,edge:[1,0,0]},
};
const wire=(gate,i)=>GATE[gate].at(GATE[gate].row[i],WIRE);
// Bends: inner wire straight across the corner, outer wire over the point where the
// long arm holds it. `post` is where that arm starts; 9 and 12 use a post of a side
// that has no road (9 on the south-west, 12 on the south-east edge of the tile).
const BEND={
  3:{gates:['nw','sw'],inner:[2,1],outer:[1,2],hold:[8.4,8.1],post:'sw'},
  6:{gates:['sw','se'],inner:[2,2],outer:[1,1],hold:[8.9,8.6],post:'sw'},
  9:{gates:['nw','ne'],inner:[1,1],outer:[2,2],hold:[7.9,7.6],post:'sw'},
  12:{gates:['ne','se'],inner:[2,1],outer:[1,2],hold:[8.6,7.9],post:'se'},
};

const sub=(a,b)=>a.map((v,k)=>v-b[k]),dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const unit=a=>{const n=Math.hypot(...a);return a.map(v=>v/n);};
const round=f=>f.map(p=>p.map(v=>+v.toFixed(4)));
/** Closed four-sided bar through `points`; `across` is the sideways vector at each of them. */
function tube(points,across,up,w){
  const rings=points.map((p,i)=>[[-1,-1],[1,-1],[1,1],[-1,1]].map(([s,u])=>p.map((v,k)=>v+(s*across[i][k]+u*up[k])*w/2)));
  const faces=[rings[0],rings.at(-1)];
  for(let i=0;i+1<rings.length;i++)for(let k=0;k<4;k++)faces.push([rings[i][k],rings[i][(k+1)%4],rings[i+1][(k+1)%4],rings[i+1][k]]);
  // Outward means away from the middle of the piece of bar the face belongs to.
  return faces.map((f,n)=>{
    const i=n===0?0:n===1?rings.length-2:Math.floor((n-2)/4),mid=points[i].map((v,k)=>(v+points[i+1][k])/2);
    const c=[0,1,2].map(k=>f.reduce((s,p)=>s+p[k],0)/4);
    return round(dot(cross(sub(f[1],f[0]),sub(f[2],f[1])),sub(c,mid))<0?f.toReversed():f);
  });
}
/** Straight bar from a to b, square across. */
function bar(a,b,w=T){
  const d=unit(sub(b,a)),side=Math.abs(d[1])>.999?[1,0,0]:unit(cross([0,1,0],d));
  return tube([a,b],[side,side],cross(d,side),w);
}
/** Level wire; its ends are cut along the tile edge so that neighbours continue it. */
function level(points,ends){
  const last=points.length-1;
  return tube(points,points.map((p,i)=>{
    const side=unit(cross([0,1,0],sub(points[Math.min(i+1,last)],points[Math.max(i-1,0)]))),end=i===0?ends[0]:i===last?ends[1]:null;
    return !end?side:dot(end,side)<0?end.map(v=>-v):end;
  }),[0,1,0],T);
}

const post=(gate,y=TOP)=>bar(GATE[gate].at(GATE[gate].row[0],0),GATE[gate].at(GATE[gate].row[0],y),POST);

/** Named faces of the posts and wires over a road or tram track with these RoadBits. */
export function tramWires(bits){
  const b={1:5,4:5,2:10,8:10}[bits]??bits,out={};   // a dead end is drawn like the straight piece
  if(!(b>=1&&b<=15))throw Error(`No overhead wires for RoadBits ${bits}`);
  for(const [name,{bit,at,row:[p,near,far,end]}] of Object.entries(GATE))if(b&bit){
    out[`post-${name}`]=post(name);
    out[`stay-${name}`]=bar(at(p,STAY),at(end-.1,ARM+.45),THIN);
    out[`arm-${name}`]=bar(at(p,ARM),at(end,ARM));
    out[`hanger-${name}-0`]=bar(at(near,ARM),at(near,WIRE),THIN);
    out[`hanger-${name}-1`]=bar(at(far,ARM),at(far,WIRE),THIN);
  }
  // Straight wires; on a three-way junction the wires of the side road end on the
  // farther wire of the through road.
  const x=[1,4].map(v=>b&v),z=[8,2].map(v=>b&v),through=[x[0]&&x[1],z[0]&&z[1]];
  for(const i of [1,2]){
    if(through[0]||through[1]&&(x[0]||x[1])){
      const v=ALONG_X[i],from=x[0]?0:ALONG_Z[1],to=x[1]?16:ALONG_Z[2];
      out[`wire-x-${i-1}`]=level([[from,WIRE,v],[to,WIRE,v]],[[0,0,1],[0,0,1]]);
    }
    if(through[1]||through[0]&&(z[0]||z[1])){
      const v=ALONG_Z[i],from=z[0]?0:ALONG_X[1],to=z[1]?16:ALONG_X[2];
      out[`wire-z-${i-1}`]=level([[v,WIRE,from],[v,WIRE,to]],[[1,0,0],[1,0,0]]);
    }
  }
  for(const [key,{gates:[g,h],inner,outer,hold,post:from}] of Object.entries(BEND))if((b&key)===+key){
    const ends=[GATE[g].edge,GATE[h].edge];
    out[`wire-${g}-${h}-inner`]=level([wire(g,inner[0]),wire(h,inner[1])],ends);
    if(b!==+key)continue;                            // the outer bend and its long arm are only on plain corners
    const [hx,hz]=hold,start=GATE[from].at(GATE[from].row[0],0),up=y=>[start[0],y,start[2]];
    out[`wire-${g}-${h}-outer`]=level([wire(g,outer[0]),[hx,WIRE,hz],wire(h,outer[1])],ends);
    out[`post-${from}`]??=post(from);
    out['arm-middle']=bar(up(ARM),[hx,ARM,hz]);
    out['stay-middle']=bar(up(STAY),[hx,ARM+.45,hz],THIN);
    out['hanger-middle']=bar([hx,ARM,hz],[hx,WIRE,hz],THIN);
  }
  return out;
}

/** One opaque pixel [sprite, px, py] of each kind of part; the kind is the part name up to the first dash. */
export const tramSwatches={post:[6070,21,5],stay:[6070,17,3],arm:[6070,17,9],hanger:[6070,12,13],wire:[6070,19,20]};
