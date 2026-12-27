import http from 'node:http';
import { readFile, realpath } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { existsSync } from 'node:fs';
import {readReviewFile,saveReviewFile} from './assembly-review.mjs';
import {isApproved,listApprovals,saveApproval} from './catalog-approvals.mjs';
import {listChoices,parseChoice,saveChoice} from './model-choices.mjs';
import {approvalHistory,catalogEvidence,recordCatalogEvidence} from './catalog-history.mjs';

const ui = path.dirname(fileURLToPath(import.meta.url));
const data = await realpath(process.argv[2]);
const parent=path.dirname(data),writes=new Map();
let catalogIDs;
const knownObjects=()=>catalogIDs??=readFile(path.join(data,'catalog.json'),'utf8').then(bytes=>new Set(JSON.parse(bytes).rows.map(row=>row.id)));
function sendJSON(res,status,body){
  res.writeHead(status,{'Content-Type':'application/json; charset=utf-8','Cache-Control':'no-store'});
  res.end(JSON.stringify(body));
}
async function readJSON(req,limit){
  const {port}=server.address();
  if(req.headers.origin&&![`http://127.0.0.1:${port}`,`http://localhost:${port}`].includes(req.headers.origin))throw Error('Neplatný původ požadavku.');
  const chunks=[];let length=0;
  for await(const chunk of req){
    length+=chunk.length;
    if(length>limit)throw Error('Požadavek je příliš velký.');
    chunks.push(chunk);
  }
  return JSON.parse(Buffer.concat(chunks).toString());
}
function writeObject(id,operation){
  const current=(writes.get(id)??Promise.resolve()).catch(()=>{}).then(operation);
  writes.set(id,current);
  return current.finally(()=>{if(writes.get(id)===current)writes.delete(id);});
}
async function proposalRoot(){
  if(process.argv[4])return path.resolve(process.argv[4]);
  try{const active=JSON.parse(await readFile(path.join(data,'../active-proposals.json'),'utf8'));const dir=await realpath(active.directory);if(active.input!==data||!['build','models'].some(d=>dir.startsWith(path.resolve(ui,'../..',d)+path.sep)))throw new Error('Invalid active proposal root');return dir;}
  catch(e){if(e.code==='ENOENT')return path.join(data,'../all-proposals-1');throw e;}
}
const types = { '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.png': 'image/png' };
const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://localhost');
    if(url.pathname==='/catalog-approvals.json'&&req.method==='GET'){
      sendJSON(res,200,{approved:await listApprovals(parent)});return;
    }
    const history=url.pathname.match(/^\/catalog-history\/([a-zA-Z0-9_-]+)\.json$/);
    if(history&&req.method==='GET'){
      const id=history[1],current=await catalogEvidence(data,await proposalRoot(),id);
      if(!current){sendJSON(res,404,{error:'Objekt v katalogu chybí.'});return;}
      sendJSON(res,200,{current,history:await approvalHistory(parent,id)});return;
    }
    const approval=url.pathname.match(/^\/catalog-approvals\/([a-zA-Z0-9_-]+)\.json$/);
    if(approval&&req.method==='POST'){
      const id=approval[1];
      if(!(await knownObjects()).has(id)){sendJSON(res,404,{error:'Objekt v katalogu chybí.'});return;}
      let body;
      try{body=await readJSON(req,1024);}
      catch{sendJSON(res,400,{error:'Neplatný požadavek na schválení.'});return;}
      if(typeof body?.approved!=='boolean'){sendJSON(res,400,{error:'Neplatná hodnota schválení.'});return;}
      const {selection}=body;
      if(selection!==undefined&&(!selection||![selection.appearance,selection.variant].every(n=>Number.isSafeInteger(n)&&n>=0))){
        sendJSON(res,400,{error:'Neplatná varianta schválení.'});return;
      }
      await writeObject(id,async()=>{
        if(body.approved&&!(await isApproved(parent,id)))await recordCatalogEvidence(data,await proposalRoot(),id,'approval',selection);
        await saveApproval(parent,id,body.approved);
      });
      sendJSON(res,200,{id,approved:body.approved});return;
    }
    if(url.pathname==='/model-choices.json'&&req.method==='GET'){
      sendJSON(res,200,{objects:await listChoices(parent)});return;
    }
    const choice=url.pathname.match(/^\/model-choices\/([a-zA-Z0-9_-]+)\.json$/);
    if(choice&&req.method==='POST'){
      const id=choice[1];
      if(!(await knownObjects()).has(id)){sendJSON(res,404,{error:'Objekt v katalogu chybí.'});return;}
      let change;
      try{change=parseChoice(await readJSON(req,32768));}
      catch(error){sendJSON(res,400,{error:error.message});return;}
      sendJSON(res,200,await writeObject(id,()=>saveChoice(parent,id,change)));return;
    }
    const review=url.pathname.match(/^\/assembly-reviews\/([a-zA-Z0-9_-]+)\/(\d+)\.json$/);
    if(review){
      const object=review[1],variant=Number(review[2]),root=path.join(data,'../assembly-reviews');let record;
      if(req.method==='POST'){
        const body=await readJSON(req,1024*1024);
        record=await writeObject(object,async()=>{
          if(await isApproved(parent,object))return null;
          return saveReviewFile(root,object,variant,body);
        });
        if(!record){sendJSON(res,409,{error:'Objekt je schválený. Pro úpravu ho odemkni v katalogu.'});return;}
      }else if(req.method==='GET')record=await readReviewFile(root,object,variant);else throw Error('Unsupported method');
      res.writeHead(200,{'Content-Type':'application/json','Cache-Control':'no-store'});res.end(JSON.stringify(record));return;
    }
    const isData = url.pathname.startsWith('/data/');
    const isStudy = url.pathname.startsWith('/study-data/');
    const isProposal = url.pathname.startsWith('/proposal-data/');
    // Authored recipe bundle: meshes, atlas, reprojection and orbit evidence.
    const isRecipe = url.pathname.startsWith('/recipe-data/');
    // Evidence dump of the real in-game town geometry, written by the hidden Catch preview test.
    const isPreview = url.pathname.startsWith('/preview-data/');
    // Space-carved house studies and their measured contact sheets, for visual review.
    const isCarved = url.pathname.startsWith('/carved-data/');
    // Blender rebuilds of approved objects, shown next to them for comparison only.
    const isBlender = url.pathname.startsWith('/blender-data/');
    const recipe = isRecipe ? path.resolve(process.argv[5] || path.join(data, '../recipe-web-1')) : null;
    const proposals=isProposal||isStudy?await proposalRoot():null;
    const study=isStudy?path.resolve(process.argv[3]||(existsSync(path.join(proposals,'house-0/manifest.json'))?path.join(proposals,'house-0'):path.join(data,'../house-0-uv-3'))):null;
    const preview = isPreview ? path.resolve(ui, '../../build/v2/LOWPOLY-PROTOTYPE-20261107') : null;
    const carved = isCarved ? path.resolve(ui, '../../build/v2/HOUSE01-FIT-20261107') : null;
    const blender = isBlender ? path.resolve(ui, '../../models/v2/BLENDER-HOUSES-20261224/web') : null;
    const root = await realpath(isBlender ? blender : isCarved ? carved : isPreview ? preview : isRecipe ? recipe : isProposal ? proposals : isStudy ? study : isData ? data : ui);
    const name = decodeURIComponent(isBlender ? url.pathname.slice(14) : isCarved ? url.pathname.slice(13) : isPreview ? url.pathname.slice(14) : isRecipe ? url.pathname.slice(13) : isProposal ? url.pathname.slice(15) : isStudy ? url.pathname.slice(12) : isData ? url.pathname.slice(6) : url.pathname === '/' ? 'models.html' : url.pathname.slice(1));
    const file = await realpath(path.resolve(root, name));
    if (!file.startsWith(root + path.sep)) throw new Error('Outside catalog');
    const bytes = await readFile(file);
    res.writeHead(200, { 'Content-Type': types[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(bytes);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Soubor katalogu není dostupný.');
  }
});
server.listen(Number(process.env.OPENTTD_CATALOG_PORT??4173), '127.0.0.1',
  () => console.log(`Katalog: http://127.0.0.1:${server.address().port}`));
