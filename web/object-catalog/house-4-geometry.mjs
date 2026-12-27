// GPL-2.0-only. Authored interpretation of OpenGFX 1440–1442; hidden sides are adapted.
import {authoredMesh} from './authored-mesh.mjs';

export const HOUSE4_PHASES=[
  {reference:1440,name:'Základy kancelářské věže',description:'Obvodový základ a patky vysunutých betonových pilířů.',referenceNote:'Nativní základ 1440; půdorys je prostorově autorovaný.'},
  {reference:1441,name:'Spodní polovina skeletu',description:'Čtyři otevřená podlaží s nosnými pilíři a stropy.',referenceNote:'Navržený mezikrok podle konstrukčního spritu 1441.'},
  {reference:1441,name:'Plná výška skeletu',description:'Osm otevřených podlaží, hluboké svislé pilastry a podlahové desky.',referenceNote:'Nativní konstrukční předloha 1441; zadní strany jsou adaptace.'},
  {reference:1442,name:'Dokončování kanceláří',description:'Zasklená spodní podlaží, otevřené nejvyšší patro a položená střešní deska.',referenceNote:'Navržený mezikrok; nemá vlastní nativní sprite.'},
  {reference:1442,name:'Hotová betonová věž',description:'Osmipodlažní šedá věž s modrými zapuštěnými okny, výraznými pilastry, atikou a střešními nástavbami.',referenceNote:'Viditelná silueta podle 1442; zakryté fasády a střešní detaily jsou autorovaná adaptace.'},
];

export function buildHouse4Stages(materials){
  const lo=.14,hi=.86,base=.025,pitch=.15;
  return HOUSE4_PHASES.map((phase,stage)=>{
    const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.5,1]]);
    const top=block({x0:lo,z0:lo,x1:hi,z1:hi,floors:8,pitch,base,bays:[5,5,5,5],stage,kind:'tower'});
    const floors=stage===0?0:stage===1?4:8;
    // The projecting ribs form real notches between window bays, all the way down to the ground.
    for(let bay=0;bay<=5;bay++){
      const at=lo+(hi-lo)*bay/5,a=Math.max(lo-.02,at-.023),b=Math.min(hi+.02,at+.023);
      const y=stage===0?base+.08:top;
      for(const z of [[lo-.06,lo+.012],[hi-.012,hi+.06]])box(a,0,z[0],b,y,z[1],stage===0?'foundation':'wall','tower-pilaster');
      for(const x of [[lo-.06,lo+.012],[hi-.012,hi+.06]])box(x[0],0,a,x[1],y,b,stage===0?'foundation':'wall','tower-pilaster');
      if(stage>0&&bay%2===0){
        const footTop=base+Math.min(floors,2)*pitch;
        for(const z of [[lo-.075,lo-.015],[hi+.015,hi+.075]])box(a-.01,base,z[0],b+.01,footTop,z[1],'wall','tower-side-pier');
        for(const x of [[lo-.075,lo-.015],[hi+.015,hi+.075]])box(x[0],base,a-.01,x[1],footTop,b+.01,'wall','tower-side-pier');
      }
    }
    // Narrow projecting ledges articulate each floor without filling the window openings.
    for(let level=1;level<=floors;level++){
      const y=base+level*pitch;
      box(lo-.016,y-.018,hi-.01,hi+.016,y-.006,hi+.025,'trim','tower-floor-ledge');
      box(lo-.016,y-.018,lo-.025,hi+.016,y-.006,lo+.01,'trim','tower-floor-ledge');
      box(lo-.025,y-.018,lo+.01,lo+.01,y-.006,hi-.01,'trim','tower-floor-ledge');
      box(hi-.01,y-.018,lo+.01,hi+.025,y-.006,hi-.01,'trim','tower-floor-ledge');
    }
    if(stage>=3){
      box(lo-.035,top,lo-.035,hi+.035,top+.025,hi+.035,'roof','tower-roof');
      if(stage===4){
        for(const z of [[lo-.035,lo-.005],[hi+.005,hi+.035]])box(lo-.035,top+.025,z[0],hi+.035,top+.085,z[1],'trim','tower-parapet');
        for(const x of [[lo-.035,lo-.005],[hi+.005,hi+.035]])box(x[0],top+.025,lo-.005,x[1],top+.085,hi+.005,'trim','tower-parapet');
        box(.36,top+.025,.35,.56,top+.16,.55,'wall','tower-roof-housing');
        box(.345,top+.16,.335,.575,top+.18,.565,'roof','tower-roof-housing-cap');
        box(.36,top+.06,.548,.43,top+.125,.557,'dark','tower-roof-vent');
        box(.65,top+.025,.62,.73,top+.12,.70,'wall','tower-roof-flue');
        box(.643,top+.12,.613,.737,top+.135,.707,'dark','tower-roof-flue-cap');
        // A framed, recessed entrance occupies one ground-floor bay rather than a surface decal.
        box(.43,base,.816,.57,base+.115,.827,'dark','tower-entry-recess');
        for(const x of [[.418,.435],[.565,.582]])box(x[0],base,.833,x[1],base+.14,.88,'trim','tower-entry-frame');
        box(.418,base+.125,.833,.582,base+.145,.88,'trim','tower-entry-lintel');
      }
    }
    return finish(stage,phase.name);
  });
}
