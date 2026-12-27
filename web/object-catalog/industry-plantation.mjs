// GPL-2.0-only. Two tropical plantations with simple native-inspired tree forms.
const rows=Array.from({length:20},(_,i)=>[16*(i%4),16*Math.floor(i/4)]);
const trees=[[4.2,4.1,14.7],[10.9,6.15,13.3],[7.4,11.8,11.75]];
const types=[
  {id:19,tile:116,name:'Ovocná plantáž',sprite:2342,points:{trunk:[35,14],frond:[22,1]},
    description:'Ovocná plantáž podle nativní sestavy 4 × 5 dlaždic. Řádky půdy používají sprite 2341. Tři nízkopolygonální palmy na díl mají vlastní kmeny a čtyři šikmé listy se vzorky spritu 2342.'},
  {id:20,tile:117,name:'Kaučuková plantáž',sprite:2343,points:{trunk:[36,13],crown:[52,30]},
    description:'Kaučuková plantáž podle nativní sestavy 4 × 5 dlaždic. Řádky půdy používají sprite 2341. Tři stromy na díl mají jednoduché kmeny a hranaté koruny se vzorky spritu 2343.'},
];

function frame(tiles,type,finished){
  const parts=[];
  if(finished)for(const [x,z] of tiles)for(const [u,v,h] of trees){
    const cx=x+u,cz=z+v,palm=type.tile===116;
    const halfTrunk=palm?.21:.27,top=palm?h:h*.79;
    parts.push({kind:'box',name:'trunk',x0:cx-halfTrunk,y0:0,z0:cz-halfTrunk,
      x1:cx+halfTrunk,y1:top,z1:cz+halfTrunk});
    if(palm){
      for(const [a,b] of [[-2.72,-1.62],[2.65,-1.75],[-1.85,2.52],[2.32,2.2]])
        parts.push({kind:'brace',name:'frond',from:[cx,h,cz],to:[cx+a,h-2.2,cz+b],width:.51});
    }else{
      parts.push({kind:'frustum',name:'crown',x0:cx-2.46,y0:top-2.15,z0:cz-2.51,
        x1:cx+2.46,z1:cz+2.51,X0:cx-1.6,X1:cx+1.6,Z0:cz-1.62,Z1:cz+1.62,y1:h+1.6,bottom:true});
    }
  }
  return {label:finished?'Hotovo · osázené řádky':'Stavba · připravená půda',
    sources:finished?[2341,type.sprite]:[2341],materialGround:tiles.map(([x,z])=>[x,z,2341]),
    parts:()=>parts,material:name=>({sprite:type.sprite,rect:[...type.points[name],2,2]})};
}

export const PLANTATION_TRACES={};
for(const type of types){
  PLANTATION_TRACES[`industry-${type.id}`]={category:1,name:type.name,description:type.description,fixedPreview:true,
    frames:[true,false].map(done=>frame(rows,type,done))};
  PLANTATION_TRACES[`industry-tile-${type.tile}`]={category:1,name:`${type.name} · díl ${type.tile}`,
    description:type.description,fixedPreview:true,frames:[true,false].map(done=>frame([[0,0]],type,done))};
}
