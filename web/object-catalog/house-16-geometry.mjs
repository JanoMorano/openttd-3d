// GPL-2.0-only. Authored cream mansard block from OpenGFX 1467–1469.
import {authoredMesh} from './authored-mesh.mjs';

export const HOUSE16_PHASES=[
  {reference:1467,name:'Základy domu s mansardou',description:'Základ vysokého domu a nižšího bočního křídla s patkami nosné konstrukce.',referenceNote:'Nativní základ 1467; prostorový půdorys je autorovaný.'},
  {reference:1468,name:'Spodní podlaží',description:'Tři otevřená podlaží vysokého bloku a dvě podlaží bočního křídla.',referenceNote:'Navržený mezikrok podle konstrukční předlohy 1468, nikoli další nativní stav.'},
  {reference:1468,name:'Plná výška skeletu',description:'Otevřená šestipodlažní konstrukce se stropy a nižším čtyřpodlažním křídlem.',referenceNote:'Konstrukční předloha 1468; zakryté strany jsou prostorová adaptace.'},
  {reference:1469,name:'Dokončování omítek a střech',description:'Spodní okna jsou osazená, nejvyšší patro zůstává otevřené; boční sedlová střecha je hotová a mansarda rozestavěná.',referenceNote:'Autorovaný mezikrok odvozený z hotového spritu 1469.'},
  {reference:1469,name:'Hotový krémový dům s mansardou',description:'Šestipodlažní krémový blok se zapuštěnými okny, červenou mansardou, šedou plochou korunou a nižším sedlovým bočním křídlem.',referenceNote:'Viditelné hmoty podle 1469; zadní fasády a rozměry střech jsou autorovaná adaptace.'},
];

export function buildHouse16Stages(materials){
  return HOUSE16_PHASES.map((phase,stage)=>{
    const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.9,1]]),base=.025,pitch=.24;
    const top=block({x0:.32,z0:.10,x1:.90,z1:.90,floors:6,pitch,base,bays:[4,5,4,5],paint:'cream',stage,kind:'main'});
    const wingTop=block({x0:.08,z0:.20,x1:.32,z1:.80,floors:4,pitch,base,bays:[2,4,2,4],paint:'cream',stage,kind:'wing'});
    if(stage===0){
      for(const x of [.32,.61,.875])for(const z of [.10,.875])box(x,base,z,x+.025,.13,z+.025,'foundation','foundation-footing');
    }else{
      // Brick plinths and narrow cream ledges keep the masonry distinct from a glass office facade.
      box(.315,base,.875,.905,base+.025,.91,'brick','main-plinth');
      box(.075,base,.775,.325,base+.025,.81,'brick','wing-plinth');
      const floors=stage===1?3:6;
      for(let level=1;level<=floors;level++){
        const y=base+level*pitch;
        box(.31,y-.027,.895,.91,y-.012,.914,'trim','main-floor-ledge');
        box(.895,y-.027,.09,.914,y-.012,.895,'trim','main-floor-ledge');
      }
    }
    if(stage>=3){
      box(.065,wingTop-.015,.185,.335,wingTop+.025,.815,'trim','wing-cornice');
      for(let step=0;step<5;step++)box(.06+step*.026,wingTop+.025+step*.03,.18,.34-step*.026,wingTop+.055+step*.03,.82,'redroof','wing-gable-roof');
      box(.305,top-.015,.085,.915,top+.025,.915,'trim','main-cornice');
      const steps=stage===4?5:2;
      for(let step=0;step<steps;step++)box(.305+step*.025,top+.025+step*.03,.085+step*.018,.915-step*.025,top+.055+step*.03,.915-step*.018,'redroof','main-mansard');
      if(stage===4){
        box(.425,top+.175,.17,.795,top+.195,.83,'roof','main-flat-crown');
        box(.43,top+.195,.64,.49,top+.255,.70,'cream','main-chimney');
        box(.422,top+.255,.632,.498,top+.27,.708,'dark','main-chimney-cap');
        // Recessed entry with its own small threshold and projecting lintel.
        box(.445,base,.857,.545,base+.11,.866,'dark','main-entry');
        box(.435,base,.88,.555,base+.012,.935,'slab','main-entry-step');
        box(.435,base+.12,.875,.555,base+.138,.925,'trim','main-entry-lintel');
      }
    }
    return finish(stage,phase.name);
  });
}
