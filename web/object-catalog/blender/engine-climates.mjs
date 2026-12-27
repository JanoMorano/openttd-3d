// GPL-2.0-only. In which climates the game offers each engine (0 temperate, 1 arctic,
// 2 tropic, 3 toyland), read from src/table/engines.h. The same sprite number may show
// another vehicle in another climate. A drawing is named engine-N, or engine-N@climate
// where it is not the one of the engine's first climate.
import {readFileSync} from 'node:fs';
let table;
export const engineClimates=n=>(table??=new Map([...readFileSync(new URL('../../../src/table/engines.h',import.meta.url),'utf8')
  .matchAll(/^\s*M[A-Z]\(.*LandscapeTypes\(\{([^}]*)\}\)\), *\/\/ *(\d+) /gm)].map(m=>[+m[2],[0,1,2,3].filter(i=>m[1].includes('TASY'[i]))]))).get(n);
export const engineKey=key=>{const m=key.match(/^engine-(\d+)(?:@(\d))?$/);return m&&{engine:+m[1],row:'engine-'+m[1],climate:m[2]===undefined?engineClimates(+m[1])[0]:+m[2]};};
