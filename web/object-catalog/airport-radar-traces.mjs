// GPL-2.0-only. OpenGFX radar head, traced from the 12 native animation drawings.

// Each row follows the two ends of the top rail in its source image, the
// screen-x drift of the lower returns, the pedestal centre and section sizes.
// Section sizes: rail height, depth of interior/outer rails, return width
// and depth, and vertical rail pitch. The two edge
// drawings foreshorten the plane and expose the bearing behind the rails.
const broad=[.5,.115,.19,.32,.25,2];
const drawings=[
  [[.68,7.01],[3.91,.887],[.449,-1.097],3.583,[.54,.199,.226,.205,.188,2.993]],
  [[1.096,13.592],[8.571,.266],[1.01,.598],6.005,[.383,.058,.094,.257,.099,2.06]],
  [[1.827,12.298],[18.420,.202],[.733,.747],10.985,[.49,.102,.096,.338,.202,2.004]],
  [[1.35,.50],[24.65,.50],[0,0],13,broad],
  [[1.797,.325],[18.445,12.420],[-.931,-.526],9.014,[.347,.135,.131,.117,.183,2.014]],
  [[1.405,.387],[8.872,13.404],[-.565,-.897],3.981,[.23,.078,.095,.18,.128,2.026]],
  [[1.258,.838],[4.116,6.197],[1.125,-.408],1.420,[.537,.21,.215,.199,.246,3.164]],
  [[.392,13.134],[7.636,.271],[.897,2.155],5.008,[.233,.066,.092,.169,.225,2.018]],
  [[.302,12.663],[17.393,.183],[.973,1.893],9.987,[.627,.073,.076,.294,.211,2.001]],
  [[1.35,.50],[24.65,.50],[0,0],13,broad],
  [[1.455,.067],[18.656,12.739],[-.743,-1.069],9.003,[.471,.106,.107,.276,.201,2]],
  [[2.314,.068],[9.290,12.779],[-2.22,-.86],5.020,[.15,.076,.103,.166,.159,2.018]],
];

const mix=(a,b,t)=>a+(b-a)*t;

// The same two steel colours are present near the base in every pose.
const shaftPixels=[
  [4,21,4,22],[5,20,5,21],[10,20,10,21],[12,15,12,16],
  [8,20,8,21],[3,20,3,21],[0,22,0,23],[4,20,4,21],
  [9,20,9,21],[12,15,12,16],[8,20,8,21],[4,20,4,21],
];

// The wide view (2683) exposes twelve paint bands along each of the six rails.
// Use the shades of each rail from that drawing, with the current pose's palette.
const railPaint=[
  [0xd43434ff,0xb8b8b8ff],[0x800000ff,0x525052ff],[0xa00000ff,0x737573ff],
  [0xa00000ff,0x737573ff],[0xd43434ff,0x949594ff],[0xd43434ff,0xb8b8b8ff],
];

function alignHiddenRadarPaint(quads,{rgba}){
  const palette=new Set();
  for(let i=0;i<rgba.length;i+=4)palette.add(rgba.readUInt32BE(i));
  for(const [i,[red,grey]] of railPaint.entries()){
    const part=`radar-rail-${i+1}`;
    const faces=quads.filter(q=>q.part===part);
    const {corners:[end,start]}=faces.find(q=>q.kind===`${part}-band-0-0`);
    const [dx,dz]=[end[0]-start[0],end[2]-start[2]],lengthSquared=dx*dx+dz*dz;
    const texture={width:24,height:1,rgba:Buffer.alloc(24*4)};
    for(let x=0;x<texture.width;x++){
      const shade=x%4<2?red:palette.has(grey)?grey:0x737573ff;
      if(!palette.has(shade))throw Error(`Missing radar paint shade for ${part}`);
      texture.rgba.writeUInt32BE(shade,x*4);
    }
    for(const face of faces.filter(q=>!q.seen)){
      face.texture=texture;
      face.textureUV=face.corners.map(([x,,z])=>{
        const along=((x-start[0])*dx+(z-start[2])*dz)/lengthSquared;
        return [(Math.min(1,Math.max(0,along))*23+.5)/24,.5];
      });
    }
  }
}

function frame([left,right,lean,pedestal,section],i){
  const profile=i%6===0;
  const [thickness,railDepth,outerDepth,endWidth,endDepth,pitch]=section;
  const [greyX,greyY,darkX,darkY]=shaftPixels[i];
  const pixels=Array.from({length:16},(_,i)=>i%4===0||i%4===3?[darkX,darkY]:[greyX,greyY]);
  return {
    sprite:2680+i,anchor:[7,7],uvDensity:9,samplePixelCells:true,
    refineSurfaceTextures:alignHiddenRadarPaint,
    surfaceSwatches:Object.fromEntries([0,1,2,3].map(side=>[`radar-pedestal-band-0-${side}`,{pixels,replace:()=>true}])),
    read(offset,{height}){
      return {offset,height};
    },
    parts({offset,height}){
      const rise=(right[1]-left[1])/(right[0]-left[0]);
      const depthCentre=offset[1]+height;
      // RemapCoords: sx=2(x-z), sy=x+z-y. Raise the rail from the
      // ground, then get depth from the slope traced through its centres.
      const point=(u,v)=>{
        const x=u+offset[0],y=v+offset[1],sum=depthCentre+rise*(u-pedestal);
        return [(sum+x/2)/2,sum-y,(sum-x/2)/2];
      };
      const a=point(...left),b=point(...right);
      const dx=b[0]-a[0],dz=b[2]-a[2],length=Math.hypot(dx,dz);
      const along=[dx/length,dz/length],normal=[-along[1],along[0]];
      const shift=(p,u,v)=>[p[0]+u*along[0]+v*normal[0],p[1],p[2]+u*along[1]+v*normal[1]];
      const cross=(p,q,d)=>[shift(p,0,-d),shift(q,0,-d),shift(q,0,d),shift(p,0,d)];
      const railEnd=(n,end)=>{
        const [x,y]=end?right:left;
        const travel=lean[end]*n/5;
        return point(x+travel,y+pitch*n+rise*travel);
      };
      const rails=Array.from({length:6},(_,n)=>{
        const l=railEnd(n,0),r=railEnd(n,1);
        const rim=n===0||n===5;
        return {kind:'loft',name:`radar-rail-${n+1}`,rings:[-thickness/2,thickness/2].map(h=>
          cross(shift(l,-.05,0),shift(r,.05,0),rim?outerDepth:railDepth)
            .map(([x,y,z])=>[x,y+h,z]))};
      });
      const ends=[0,1].map(end=>{
        const low=railEnd(5,end),high=railEnd(0,end);
        return {kind:'loft',name:`radar-rim-${end+1}`,rings:[0,.16,.84,1].map((t,j)=>{
          const centre=low.map((v,k)=>mix(v,high[k],t));
          const round=j===0||j===3;
          const p=shift(centre,round?(end?-.12:.12):0,0);
          p[1]+=t===0?-.26:t===1?.26:0;
          const half=round?endWidth/2:endWidth;
          return cross(shift(p,-half,0),shift(p,half,0),endDepth);
        })};
      });
      const screenX=pedestal+offset[0];
      const [l,r]=[railEnd(5,0),railEnd(5,1)];
      const leftX=2*(l[0]-l[2]),rightX=2*(r[0]-r[2]);
      const t=(screenX-leftX)/(rightX-leftX);
      const mount=l.map((v,k)=>mix(v,r[k],Math.max(0,Math.min(1,t))));
      const [,mountY]=mount;
      // The broad reference poses agree on the foundation; the edge poses
      // expose the offset bearing but should never shift the shaft on the tile.
      const mastX=1.75,mastZ=1.25,mastWidth=.255;
      const post={kind:'loft',name:'radar-pedestal',rings:[0,profile?mountY-.35:mountY].map(y=>
        [[mastX-mastWidth,y,mastZ-mastWidth],[mastX+mastWidth,y,mastZ-mastWidth],
          [mastX+mastWidth,y,mastZ+mastWidth],[mastX-mastWidth,y,mastZ+mastWidth]])};
      if(profile){
        // The narrow end drawings expose the offset bearing over the pedestal.
        // It joins the fixed shaft to the lowest rail inside the end casting.
        const pole=[mastX,mountY,mastZ];
        const [p,q]=t>1?[mount,pole]:[pole,mount];
        post.rings.push(...[0,.34].map(h=>cross(p,q,mastWidth).map(([x,y,z])=>[x,y+h,z])));
      }
      return [...rails,...ends,post];
    },
  };
}

export const RADAR_FRAMES=drawings.map(frame);
