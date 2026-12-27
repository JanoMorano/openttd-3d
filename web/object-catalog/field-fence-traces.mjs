// GPL-2.0-only. Field boundary sprites from the native tables in clear_land.h.
const styles=[
  ['živý plot','Souvislý živý plot má členitou korunu a zúženou spodní část.'],
  ['živý plot s bránou','Dva objemy zeleně lemují dřevěnou bránu se dvěma příčkami a průhledem.'],
  ['dřevěný plot','Dvě prostorové příčky spojují jednotlivé sloupky. Mezera mezi příčkami zůstává otevřená.'],
  ['žlutě kvetoucí živý plot','Členitá zelená koruna používá původní žluté květy v jejich zobrazených místech.'],
  ['červeně kvetoucí živý plot','Členitá zelená koruna používá původní červené květy v jejich zobrazených místech.'],
  ['kamenná zídka','Nízká souvislá zídka má svislé boky a užší nepravidelnou korunu z kamenných texelů.'],
];
const poses=['Rovina · hrana A','Rovina · hrana B','Svah · hrana A, strmější v projekci',
  'Svah · hrana B, strmější v projekci','Svah · hrana A, plošší v projekci','Svah · hrana B, plošší v projekci'];

// Rail bands read in columns from the high-screen end of each original sprite:
// projected slope, upper offset and thickness, lower offset and thickness.
const gateBands=[[.5,-.4,1.8,2.4,2.1],[.5,-1.2,2.2,1.9,2.1],
  [.73,-.65,1.8,2.05,2.1],[.7368,-.95,1.8,1.825,2.1],
  [.25,-.4,1.3,1.9,1.7],[.25,-.4,1.3,1.9,1.7]];
const flatRails=[[.5,-.4,1.4],[.5,2.4,4.5]];
const fenceBands=[flatRails,flatRails,
  [[.7507,-1.1449,.85],[.7519,1.7467,3.8115]],
  [[.7495,-1.1621,.7275],[.75,1.8444,3.6625]],
  [[.2336,-.9742,.25],[.2335,1.2469,2.7437]],
  [[.2357,-.9853,.25],[.2323,1.2827,2.7564]]];
const gateHedges=[[8,26],[8,25],[9,21],[10,22],[10,23],[10,23]];
// Individual post bounds in the same frame, not repeated rail pixels.
const flatPosts=[[0,2,0,5],[8,10,4,9],[22,24,11,16],[30,32,15,20]];
const shallowPosts=[[0,2,0,4],[7,9,1,6],[15,17,3,7],[23,25,5,9],[31,33,7,10]];
const fencePosts=[flatPosts,flatPosts,
  [[0,2,0,5],[8,11,6,11],[16,18,12,17],[24,26,18,23],[31,33,23,28]],
  [[0,2,0,5],[7,9,5,10],[15,17,11,16],[23,25,17,22],[31,33,22,28]],
  shallowPosts,shallowPosts];

// Keep the fence along a native tile edge. Moving both horizontal coordinates
// by the same amount adds real depth without changing the source screen column.
function registration(offset,width,reverse){
  return (u,v,depth)=>{
    const sx=(reverse?width-u:u)+offset[0];
    const x=15.5+(reverse?0:sx/2)+depth;
    const z=15.5-(reverse?sx/2:0)+depth;
    return [x,x+z-offset[1]-v,z];
  };
}

function readColumns({width,height,rgba},reverse){
  return Array.from({length:width},(_,u)=>{
    const x=reverse?width-1-u:u;
    const rows=Array.from({length:height},(_,v)=>v).filter(v=>rgba[(v*width+x)*4+3]>0);
    return [rows[0],rows.at(-1)+1];
  });
}

function simplify(points){
  const first=points[0],last=points.at(-1);
  let split=0,biggest=.65;
  for(let i=1;i<points.length-1;i++){
    const [u,top,bottom]=points[i],w=(u-first[0])/(last[0]-first[0]);
    const error=Math.max(Math.abs(top-first[1]*(1-w)-last[1]*w),Math.abs(bottom-first[2]*(1-w)-last[2]*w));
    if(error>biggest){biggest=error;split=i;}
  }
  return split?[...simplify(points.slice(0,split+1)).slice(0,-1),...simplify(points.slice(split))]:[first,last];
}

function body(name,columns,point,from,to,stone){
  const profile=columns.slice(from,to).map(([top,bottom],i)=>[from+i+.5,top,bottom]);
  profile[0][0]=from;
  profile.at(-1)[0]=to;
  return {kind:'loft',name,rings:simplify(profile).map(([u,top,bottom])=>{
    const height=bottom-top,depth=Math.min(stone?.58:.76,height*.15),foot=.65*depth;
    const shoulder=top+Math.min(stone?1.20:1.55,height*.4);
    return [[top,0],[shoulder+2*depth,depth],[bottom,foot],[bottom-4*foot,-foot],[shoulder-2*depth,-depth]]
      .map(([v,d])=>point(u,v,d));
  })};
}

function plank(name,point,from,to,top,bottom,depth){
  // Both sides of the plank have the same world heights. This preserves the
  // open gap when looking at the fence from the back as well as the front.
  return {kind:'loft',name,rings:[from,to].map(u=>[
    point(u,top(u),-depth),point(u,top(u)+4*depth,depth),
    point(u,bottom(u),depth),point(u,bottom(u)-4*depth,-depth),
  ])};
}

function parts(style,pose,{offset,sprite}){
  const {width}=sprite,reverse=pose%2===1,point=registration(offset,width,reverse);
  const columns=readColumns(sprite,reverse);
  const orient=parts=>{
    if(!reverse)for(const part of parts)for(const ring of part.rings)ring.reverse();
    return parts;
  };
  if(style!==1&&style!==2)return orient([body(style===5?'stone-wall':'hedge',columns,point,0,width,style===5)]);

  const gate=style===1,[s,upper,upperSize,lower,lowerSize]=gateBands[pose];
  const bands=gate?[[s,upper,upper+upperSize],[s,lower,lower+lowerSize]]:fenceBands[pose];
  const [from,to]=gate?[gateHedges[pose][0]-1,gateHedges[pose][1]+1]:[0,width];
  const rails=bands.map(([slope,top,bottom],i)=>
    plank(`rail-${i+1}`,point,from,to,u=>slope*u+top,u=>slope*u+bottom,.17));
  if(gate){
    const [end,start]=gateHedges[pose];
    return orient([body('hedge-left',columns,point,0,end,false),...rails,body('hedge-right',columns,point,start,width,false)]);
  }
  const posts=fencePosts[pose].map(([from,to,top,bottom],i)=>
    plank(`post-${i+1}`,point,from,to,()=>top-.04,()=>bottom+.04,.29));
  return orient([...rails,...posts]);
}

export const FIELD_FENCE_TRACES=Object.fromEntries(styles.map(([name,description],style)=>[
  `scenery-fence_sprites-${style}`,{
    name:`Polní hranice · ${name}`,
    description:`${description} Směr a sklon vycházejí ze šesti nativních kreseb. Rub a hloubka jsou odvozené z viditelných materiálů. Náhled ukazuje samostatný plot pro zasazení na hranu terénu.`,
    frames:poses.map((label,pose)=>{
      const sprite=4090+style*6+pose;
      return {sprite,label:`${label} · #${sprite}`,anchor:[0,0],samplePixelCells:true,uvDensity:8,
        read:(offset,sprite)=>({offset,sprite}),parts:g=>parts(style,pose,g)};
    }),
  },
]));
