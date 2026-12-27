// GPL-2.0-only. Industry layouts read from the game (src/table/build_industry.h).
import {readFileSync} from 'node:fs';

const WATER=0xFF;
let native;
/** Layouts of industry N as [x,y,tile] in tile units, in the order of the game. */
export function nativeLayouts(industry){
  if(!native){
    const text=readFileSync(new URL('../../src/table/build_industry.h',import.meta.url),'utf8');
    const block=name=>{const at=text.search(new RegExp(`\\b${name} \\{`));if(at<0)throw Error('No table '+name);return text.slice(at,text.indexOf('};',at));};
    native=[...text.matchAll(/^\tMI\((_tile_table_\w+),/gm)].map(([,table])=>
      [...block(table).matchAll(/^\t(_tile_table_\w+),/gm)].map(([,name])=>
        [...block(name).matchAll(/\{\{\s*(\d+),\s*(\d+)\},\s*(\w+)\}/g)].map(m=>[+m[1],+m[2],Number(m[3])])));
  }
  return native[industry].map(layout=>layout.filter(([,,tile])=>Number.isFinite(tile)&&tile!==WATER));
}
