// GPL-2.0-only. A further native quadrant of the same complete 2×2 shopping mall.
import {HOUSE40_PHASES} from './house-40-geometry.mjs';
export {buildHouse40Stages as buildHouse43Stages} from './house-40-geometry.mjs';
export const HOUSE43_NATIVE_STAGES=[0,0,0,0];
export const HOUSE43_PHASE_SOURCES=[4417,4417,4417,4417,4417];
export const HOUSE43_PHASES=HOUSE40_PHASES.map((phase,index)=>({...phase,reference:4417,...(index===0?{name:'Pouze podklad jižního dílu',description:'Žádný nativní stav jižního dílu nemá nadzemní sprite; staveniště 4410 i hotovou prosklenou střechu 4417 nese pouze podklad.'}:{}),referenceNote:phase.referenceNote.replace('4412 je reference hotové prosklené haly','4417 je hotový podklad jižního dílu, který nemá vlastní nadzemní sprite')}));
