// GPL-2.0-only. OpenGFX 4569 snow finish on the same 1440/1441 concrete tower family.
import {authoredMesh} from './authored-mesh.mjs';
import {buildHouse4Stages} from './house-4-geometry.mjs';

export const HOUSE5_PHASES=[
  {reference:1440,name:'Základy zimní kancelářské věže',description:'Obvodový základ a patky betonových pilířů.',referenceNote:'Sdílený nativní konstrukční základ 1440, bez vymyšleného sněhového stavu.'},
  {reference:1441,name:'Spodní polovina skeletu',description:'Čtyři otevřená podlaží nosné konstrukce.',referenceNote:'Navržený mezikrok podle sdílené konstrukční předlohy 1441.'},
  {reference:1441,name:'Plná výška skeletu',description:'Osm otevřených podlaží s podlahovými deskami a hlubokými pilastry.',referenceNote:'Nativní sdílená konstrukce 1441; zadní strany jsou adaptace.'},
  {reference:4569,name:'Dokončování zimních kanceláří',description:'Spodní okna jsou osazená, nejvyšší patro čeká na dokončení, střecha zatím bez sněhu.',referenceNote:'Navržený mezikrok, nikoli nový nativní sněhový stav.'},
  {reference:4569,name:'Hotová zasněžená betonová věž',description:'Stejná betonová věž s objemovou sněhovou pokrývkou střechy, atiky a nástaveb.',referenceNote:'Sněhová předloha 4569; zakryté fasády a rozložení sněhu jsou prostorová adaptace.'},
];

export function buildHouse5Stages(materials){
  return buildHouse4Stages(materials).map((model,stage)=>{
    const result={...model,name:HOUSE5_PHASES[stage].name};
    if(stage!==4)return result;
    const {box,finish}=authoredMesh(materials,model.preview_bounds),snow=materials.snow?'snow':'trim',top=.025+8*.15;
    box(.11,top+.025,.11,.89,top+.052,.89,snow,'tower-snow-roof');
    for(const z of [[.105,.135],[.865,.895]])box(.105,top+.085,z[0],.895,top+.102,z[1],snow,'tower-snow-parapet');
    for(const x of [[.105,.135],[.865,.895]])box(x[0],top+.085,.135,x[1],top+.102,.865,snow,'tower-snow-parapet');
    box(.34,top+.18,.33,.58,top+.20,.57,snow,'tower-snow-housing-cap');
    box(.638,top+.135,.608,.742,top+.151,.712,snow,'tower-snow-flue-cap');
    const caps=finish(stage,result.name);
    const concrete=model.parts[0],cover=caps.parts[0],offset=concrete.positions.length;
    const mesh=Object.fromEntries(Object.entries(concrete).map(([field,values])=>[field,values.concat(field==='indices'?cover.indices.map(i=>i+offset):cover[field])]));
    return {...result,parts:[mesh],modules:[...model.modules,...caps.modules]};
  });
}
