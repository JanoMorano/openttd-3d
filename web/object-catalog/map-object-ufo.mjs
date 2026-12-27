// GPL-2.0-only. The native UFO sprites use the same silhouette in every direction.
const axes=[0,Math.PI/2,Math.PI,3*Math.PI/2];
const ink=(sprite,...rect)=>({sprite,rect});

const radial=(name,bands,{n=16,x=8,z=8}={})=>({kind:'loft',name,
  rings:bands.map(([y,r])=>Array.from({length:n},(_,i)=>{
    const angle=i*2*Math.PI/n;
    return [x+r*Math.cos(angle),y,z+r*Math.sin(angle)];
  })),
});

function markers(name,angles,distance,y,r){
  return angles.map(a=>radial(name,[[y-.13,r],[y+.13,r]],{
    n:4,x:8+distance*Math.cos(a),z:8+distance*Math.sin(a),
  }));
}

const smallLights=axes.flatMap(a=>[a-Math.PI/8,a+Math.PI/8]);
function scoutParts(){
  return [
    radial('hull',[[0,2.38],[.53,2.88],[1.28,3.38],[1.87,3.38],[2.43,3.00],[2.83,2.26]]),
    radial('dome',[[2.78,1.56],[3.32,1.29],[4.29,.72],[4.41,.4]]),
    ...markers('lights',smallLights,3.09,.75,.22),
  ];
}

function scoutState(sprite,label){
  return {label,sources:[sprite],material(name,[,y]){
    if(name==='dome')return ink(sprite,7,0,6,3);
    if(name==='lights')return sprite===3908?ink(sprite,7,8,1,1):ink(sprite,10,8,1,1);
    return y>.45?ink(sprite,3,3,7,3):ink(sprite,4,8,10,2);
  }};
}

function pad(angle){
  const perimeter=[[1.95,-.56],[2.62,-1.30],[3.73,-1.38],[4.80,-.81],
    [4.80,.81],[3.73,1.38],[2.62,1.30],[1.95,.56]];
  const c=Math.cos(angle),s=Math.sin(angle);
  return {kind:'loft',name:'green-panels',rings:[0,.19].map(lift=>perimeter.map(([a,b])=>
    [8+a*c-b*s,4.79-a*.14+lift,8+a*s+b*c]))};
}

export const UFO_TRACES={
  'disaster-2':{
    name:'Malé UFO',extraSprites:[3909],nativeSprites:{3908:'rozsvícená světla',3909:'ztlumená světla'},
    description:'Kruhová kabina s nízkou kupolí a světly pod okrajem. Oba nativní snímky 3908 a 3909 používají stejný prostorový profil. Spodní plocha přebírá výřez spodního prstence.',
    parts:scoutParts,frames:[scoutState(3908,'Rozsvíceno · #3908'),scoutState(3909,'Ztlumeno · #3909')],
  },
  'disaster-9':{
    name:'Velké UFO',sources:[3920],nativeSprites:{3920:'všechny směry'},
    description:'Široký kruhový trup s odděleným obvodovým pásem, čtyřmi zelenými panely, červeným středem a obvodovými světly. Odvrácené kvadranty opakují materiály ze spritu 3920.',
    parts(){
      return [
        radial('hull',[[0,4.35],[.53,5.51],[1.22,6.12],[2.9,6.12],[3.32,5.88]]),
        radial('window-band',[[3.32,5.88],[3.88,5.55]]),
        radial('deck',[[3.89,5.55],[4.29,4.34],[4.62,1.90]]),
        radial('core',[[4.57,1.79],[4.71,1.66],[4.93,1.34]]),
        ...axes.map(pad),
        ...markers('rim-lights',axes.map(a=>a+Math.PI/8),6.08,1.54,.24),
      ];
    },
    material(name,[,y]){
      if(name==='window-band')return ink(3920,5,7,3,2);
      if(name==='green-panels')return ink(3920,7,3,5,3);
      if(name==='core')return ink(3920,13,6,8,4);
      if(name==='rim-lights')return ink(3920,31,13,1,1);
      if(name==='deck'||y>.35)return ink(3920,13,1,7,3);
      return ink(3920,4,16,8,2);
    },
  },
};
