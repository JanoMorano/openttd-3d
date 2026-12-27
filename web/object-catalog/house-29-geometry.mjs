// GPL-2.0-only. Authored brick office with raised rear roof from OpenGFX 1537.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE29_NATIVE_STAGES=[0,4,4,4];
export const HOUSE29_PHASES=[
  {reference:0,name:'Prázdný pozemek kanceláří',description:'Počáteční nativní stav nemá nadzemní geometrii.',referenceNote:'Zachována nativní absence objektu; podklad řeší společný compiler.'},
  {reference:1537,name:'Spodní cihelná konstrukce',description:'Spodní tři otevřená podlaží širokého cihelného bloku.',referenceNote:'Autorovaný mezikrok; 1537 je dokončený model a nemá vlastní konstrukční sprite.'},
  {reference:1537,name:'Plná výška konstrukce',description:'Pět otevřených podlaží se stropy a širokými okenními otvory.',referenceNote:'Autorovaný mezikrok, nikoli další nativní herní stav.'},
  {reference:1537,name:'Dokončování střešní terasy',description:'Spodní okna, přední plochá terasa a rozestavěná zvýšená zadní střecha.',referenceNote:'Autorovaný mezikrok; všechny tři nativní dokončené stavy používají stejnou geometrii.'},
  {reference:1537,name:'Hotové kanceláře s terasou',description:'Široký cihelný blok se zapuštěnými okny, vysokou šedou zadní sedlovou střechou a nižší přední plochou terasou.',referenceNote:'Viditelné hmoty podle 1537; zakryté strany a střešní profil jsou prostorová adaptace.'},
];
export function buildHouse29Stages(materials){return HOUSE29_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.7,1]]);
  if(stage===0)return finish(stage,phase.name);
  const top=block({x0:.10,z0:.10,x1:.90,z1:.90,floors:5,pitch:.24,paint:'brick',bays:[5,5,5,5],stage,kind:'office'});
  if(stage>=3){
    box(.085,top-.012,.085,.915,top+.025,.915,'brick','office-cornice');
    box(.105,top+.025,.58,.895,top+.04,.895,'roof','front-roof-terrace');
    box(.085,top+.025,.885,.915,top+.075,.915,'brick','terrace-parapet');
    for(const x of [.085,.89])box(x,top+.025,.56,x+.025,top+.075,.885,'brick','terrace-parapet');
    const steps=stage===4?5:3;
    for(let step=0;step<steps;step++){
      const lo=.075+step*.035,hi=.565-step*.035,y=top+.025+step*.033;
      for(const x of [.10,.865])box(x,top+.025,lo,x+.035,y+.026,hi,'brick','rear-gable-brick');
      box(.08,y,lo,.92,y+.033,hi,'roof','rear-gabled-roof');
    }
    if(stage===4){
      box(.65,top+.19,.28,.71,top+.27,.34,'brick','rear-chimney');
      box(.642,top+.27,.272,.718,top+.285,.348,'dark','rear-chimney-cap');
      box(.42,.025,.86,.53,.145,.872,'dark','office-entry');
      box(.405,.145,.87,.545,.165,.92,'trim','office-entry-lintel');
    }
  }
  return finish(stage,phase.name);
});}
