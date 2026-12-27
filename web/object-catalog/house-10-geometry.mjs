// GPL-2.0-only. Volumetric fountain interpretation of OpenGFX1455.
import {authoredMesh} from './authored-mesh.mjs';
import {resizeAuthored} from './authored-proportions.mjs';
export const HOUSE10_NATIVE_STAGES=[0,1,4,4];
export const HOUSE10_PHASES=[
  {name:'Holý pozemek',reference:1455,description:'Nativní stav0 nemá nadzemní objekt.'},
  {name:'Připravená dlažba',reference:1455,description:'Nativní stav1 má jen dokončenou plochu.'},
  {name:'Osazení nádrže',reference:1455,description:'Osmiboká kamenná nádrž.',referenceNote:'Autorský mezikrok, bez samostatného nativního spritu.'},
  {name:'Napouštění',reference:1455,description:'Vodní plocha a centrální tryska.',referenceNote:'Autorský mezikrok, bez samostatného nativního spritu.'},
  {name:'Hotová fontána',reference:1455,description:'Kamenný osmiboký okraj, zapuštěná modrá voda a členitý proud vody.'},
];
export function buildHouse10Stages(materials){return HOUSE10_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,.95,1]]);
  if(stage>=2){
    // Three broad rows form an octagonal basin without a box for every source pixel.
    for(const [a,b,x0,x1] of [[.12,.27,.27,.73],[.27,.73,.12,.88],[.73,.88,.27,.73]])box(x0,0,a,x1,.035,b,'foundation','basin-foundation');
    const inside=(x,z)=>Math.abs(x)<=6&&Math.abs(z)<=6&&Math.abs(x)+Math.abs(z)<=10;
    for(let x=-6;x<=6;x++)for(let z=-6;z<=6;z++)if(inside(x,z)&&[-1,0,1].some(dx=>[-1,0,1].some(dz=>!inside(x+dx,z+dz))))
      box(.5+(x-.5)*.055,.035,.5+(z-.5)*.055,.5+(x+.5)*.055,.095,.5+(z+.5)*.055,'trim','octagonal-rim');
    if(stage>=3){
      box(.27,.038,.17,.73,.047,.83,'water','basin-water');box(.17,.038,.27,.83,.047,.73,'water','basin-water');
      box(.46,.047,.46,.54,.11,.54,'trim','jet-base');box(.485,.11,.485,.515,stage===4?.73:.34,.515,'water','central-jet');
      if(stage===4){for(let i=0;i<6;i++){const y=.23+i*.075,size=.055-i*.004;box(.5-size,y,.5-size,.5+size,y+.023,.5+size,'water','jet-droplet');}for(const [x,z] of [[.34,.48],[.63,.48],[.48,.34],[.48,.63]])box(x,.095,z,x+.035,.17,z+.035,'water','splash');}
    }
  }
  return resizeAuthored(finish(stage,phase.name),[.78,1.28,.78]);
});}
