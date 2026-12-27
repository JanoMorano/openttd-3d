// Catalog-only proposal, GPL-2.0. No simulation or production asset recipe changes.
// Every facade voxel records its actual source pixel in uv0; colours are sampled,
// not an approximation of the OpenGFX palette. Hidden rear facades repeat the
// two documented visible modules and are explicitly an authoring assumption.
export const HOUSE0_SOURCE = {
  sprite:1423, width:65, height:76, version:'OpenGFX 8.0', origin:'ogfx1_base.grf',
  left:[[1.5,17.5],[32.5,33],[32.5,74.5],[1.5,59]],
  right:[[32.5,33],[62.5,18],[62.5,59.5],[32.5,74.5]],
};
export const HOUSE0_PHASES = [
  {name:'Základy',description:'Nízké obvodové zdivo, základová deska a patky budoucích sloupů.',reference:1421,referenceNote:'Doložený základový sprite.'},
  {name:'Spodní patra',description:'První tři podlaží nosného skeletu, otevřené okenní osy, bez hotové fasády.',reference:1422,referenceNote:'Nově navržená mezifáze podle rastru skeletu; nemá samostatný originální sprite.'},
  {name:'Skelet v plné výšce',description:'Sedm podlaží, pravidelné sloupy a stropy, horní pole otevřená.',reference:1422,referenceNote:'Silueta a konstrukční rastr podle původního skeletu.'},
  {name:'Dokončovaná fasáda',description:'Spodních pět podlaží už má zdivo a okna, horní dvě se dokončují.',reference:1423,referenceNote:'Hotový sprite slouží jako fasádní podklad; částečné opláštění je návrh.'},
  {name:'Hotová budova',description:'Červenohnědá fasáda s úzkými okny, šedá terasa a členěný cihlový okraj střechy.',reference:1423,referenceNote:'Hlavní předloha hotového provedení A. Sprite 1425 je jiné hotové provedení B.'},
];

const linear=v=>v<=.04045?v/12.92:Math.pow((v+.055)/1.055,2.4);
export function buildHouse0Stages(sample) {
  const lo=.0625,hi=.9375,width=hi-lo,height=.95,storey=height/7;
  const columns=[0,1/6,2/6,3/6,4/6,5/6,1];
  const dimensions=id=>id===1421?[64,37]:id===1422?[65,69]:[65,76];
  function pixel(id,x,y){
    const [w,h]=dimensions(id);x=Math.max(0,Math.min(w-1,Math.floor(x)));y=Math.max(0,Math.min(h-1,Math.floor(y)));
    // Snap only silhouette-edge UV vertices to neighbouring opaque source pixels.
    for(let r=0;r<=3;r++)for(let dy=-r;dy<=r;dy++)for(let dx=-r;dx<=r;dx++){
      const a=x+dx,b=y+dy;if(a>=0&&a<w&&b>=0&&b<h&&sample(id,a,b)?.[3]===255)return [id,a,b];
    }
    throw new Error('Neplatný source povrch '+id+':'+x+','+y);
  }
  const blue=[];
  for(let y=18;y<75;y++)for(let x=2;x<63;x++){const c=sample(1423,x,y);if(c?.[3]===255&&c[2]>c[0]*1.05&&c[2]>c[1]*.98)blue.push([1423,x,y]);}
  const materials=new Map();
  function material(id,grey){
    const key=id+':'+grey;
    if(!materials.has(key)){
      let rect;const fits=c=>c?.[3]===255&&(grey?Math.max(...c.slice(0,3))-Math.min(...c.slice(0,3))<10:c[0]>c[1]*1.2&&c[0]>c[2]*1.2);
      for(let y=26;y<56&&!rect;y++)for(let x=grey?50:3;x<(grey?61:30)&&!rect;x++){
        if([0,1,2,3].every(dy=>[0,1].every(dx=>fits(sample(id,x+dx,y+dy)))))rect=[x,y,2,4];
      }
      materials.set(key,rect||[grey?59:5,grey?42:30,1,1]);
    }
    const [x,y,w,h]=materials.get(key);
    const paint=(p,f,corner)=>[id,x+([1,2].includes(corner)?w-1:0),y+([0,1].includes(corner)?h-1:0)];paint.materialKey=key;return paint;
  }
  function facade(id,side){
    const q=side%2===0?HOUSE0_SOURCE.left:HOUSE0_SOURCE.right;
    return p=>{
      const u=Math.max(.015,Math.min(.985,side===0?(p[0]-lo)/width:side===1?(hi-p[2])/width:side===2?(hi-p[0])/width:(p[2]-lo)/width));
      const v=Math.max(.015,Math.min(.985,1-(p[1]-.024)/height));
      return pixel(id,q[0][0]+u*(q[1][0]-q[0][0]),q[0][1]+u*(q[1][1]-q[0][1])+v*(q[3][1]-q[0][1])-(id===1422?7:0));
    };
  }
  const roof=p=>pixel(1423,33+30*(p[0]-lo)/width-31*(p[2]-lo)/width,1+16*(p[0]-lo)/width+16*(p[2]-lo)/width);
  return HOUSE0_PHASES.map((phase,stage)=>{
    const mesh={positions:[],normals:[],uv0:[],colours:[],indices:[],source_pixels:[]},facades=[],frame_materials=[];let modules=0;
    function box(x0,y0,z0,x1,y1,z1,paint){
      if(paint.materialKey)frame_materials.push({box:modules,material:paint.materialKey});
      const p=[[x0,y0,z0],[x1,y0,z0],[x1,y1,z0],[x0,y1,z0],[x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]];
      const faces=[[1,2,6,5],[4,7,3,0],[7,6,2,3],[0,1,5,4],[5,6,7,4],[0,3,2,1]],normals=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
      for(let f=0;f<6;f++){const base=mesh.positions.length;for(const [corner,v] of faces[f].entries()){
        const s=paint(p[v],f,corner),c=sample(...s),[w,h]=dimensions(s[0]);mesh.positions.push(p[v]);mesh.normals.push(normals[f]);mesh.source_pixels.push(s);mesh.uv0.push([(s[1]+.5)/w,(s[2]+.5)/h]);mesh.colours.push(c.slice(0,3).map(v=>linear(v/255)).concat(1));
      }for(const i of [0,1,2,0,2,3])mesh.indices.push(base+i);}modules++;
    }
    function wall(side,a,b,y0,y1,inset,depth,paint){
      if(side===0)box(lo+a*width,y0,hi-inset-depth,lo+b*width,y1,hi-inset,paint);
      if(side===1)box(hi-inset-depth,y0,hi-b*width,hi-inset,y1,hi-a*width,paint);
      if(side===2)box(hi-b*width,y0,lo+inset,hi-a*width,y1,lo+inset+depth,paint);
      if(side===3)box(lo+inset,y0,lo+a*width,lo+inset+depth,y1,lo+b*width,paint);
      facades.push({box:modules-1,side:side+1,group:'block'});
    }
    const baseId=stage===0?1421:stage<=2?1422:1423,concrete=()=>pixel(baseId,stage===0?32:59,stage===0?24:42);
    box(lo,0,lo,hi,.024,hi,concrete);
    if(stage===0){
      const red=()=>pixel(1421,12,25),grey=()=>pixel(1421,32,24);
      for(let side=0;side<4;side++)wall(side,0,1,.024,.095,0,.04,side<2?red:grey);
      for(const u of columns){const a=lo+u*width;box(a-.016,.024,lo,a+.016,.17,lo+.032,grey);box(lo,.024,a-.016,lo+.032,.17,a+.016,grey);}
    }else{
      const floors=stage===1?3:7,top=.024+floors*storey;
      for(let side=0;side<4;side++){
        const frame=material(stage<4?1422:1423,side%2===1);
        for(const u of columns)wall(side,Math.max(0,u-.04),Math.min(1,u+.04),.024,top,0,.037,frame);
        for(let floor=0;floor<=floors;floor++){const y=.024+floor*storey;wall(side,0,1,Math.max(.024,y-.055),Math.max(.025,y),0,.037,frame);}
        for(let floor=0;floor<floors;floor++)for(let bay=0;bay<columns.length-1;bay++){
          if(stage<3||(stage===3&&floor>=5))continue;
          const a=columns[bay]+.04,b=columns[bay+1]-.04,y0=.024+floor*storey+.001,y1=.024+(floor+1)*storey-.055;
          const centre=facade(1423,side)(side===0?[lo+(a+b)/2*width,(y0+y1)/2,hi]:side===1?[hi,(y0+y1)/2,hi-(a+b)/2*width]:side===2?[hi-(a+b)/2*width,(y0+y1)/2,lo]:[lo,(y0+y1)/2,lo+(a+b)/2*width]);
          const candidates=blue.filter(p=>side%2===0?p[1]<=32:p[1]>=32);
          const glass=candidates.reduce((best,p)=>Math.hypot(p[1]-centre[1],p[2]-centre[2])<Math.hypot(best[1]-centre[1],best[2]-centre[2])?p:best,candidates[0]||centre);
          wall(side,a,b,y0,y1,.036,.014,()=>glass);
        }
      }
      // Interior slabs remain behind the open wall bays; the upper floor is open.
      for(let floor=1;floor<floors;floor++){const y=.024+floor*storey;box(lo+.04,y-.014,lo+.04,hi-.04,y,hi-.04,concrete);}
      if(stage===4){
        box(lo,top-.015,lo,hi,top,hi,roof);
        // Three broad steps replace hundreds of tiny roof-pixel protrusions.
        for(let step=0;step<3;step++)box(lo,top+step*.027,lo,hi,top+(step+1)*.027,lo+width*(.34-step*.085),roof);
        for(let side=0;side<4;side++)wall(side,0,1,top,top+.035,0,.025,facade(1423,side));
      }
    }
    return {parts:[mesh],preview_bounds:[[0,0,0],[1,1.15,1]],stage,name:phase.name,voxel_modules:modules,facades,frame_materials,source_materials:[...materials].map(([key,rect])=>({key,source_rect:rect})),proposal:true,style:'structural-modules'};
  });
}
