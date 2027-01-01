// PU850 multipart wire format and single-attempt OTA, with live device events.
import {readFileSync,openSync,closeSync,readSync,fstatSync} from 'node:fs';
import {basename,resolve,dirname} from 'node:path';
import {pathToFileURL} from 'node:url';
import {lookup} from 'node:dns/promises';
import {createHash,randomBytes} from 'node:crypto';
import {gunzipSync} from 'node:zlib';
import {setTimeout as delay} from 'node:timers/promises';
import {request} from 'node:http';
import {validateFirmwareManifest} from './firmware-manifest.mjs';
import {lampConsole,flashEvent} from './lamp-console.mjs';

const host='rayanlamp.local';
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
function check(ok,message){if(!ok)throw Error(message);}
function boundedFile(path,maximum){
  const fd=openSync(path,'r');
  try{
    const stat=fstatSync(fd);
    check(stat.isFile() && stat.size<=maximum,'Invalid artifact length');
    const data=Buffer.alloc(stat.size);
    let offset=0;
    while(offset<data.length){
      const size=readSync(fd,data,offset,data.length-offset,null);
      check(size>0,'Incomplete artifact');offset+=size;
    }
    check(!readSync(fd,Buffer.alloc(1),0,1,null),'Artifact changed during read');
    return data;
  }finally{closeSync(fd)}
}
export function readPackage(file){
  const bytes=boundedFile(file,1048576);
  const meta=validateFirmwareManifest(bytes,boundedFile(file+'.md5',65535).toString('utf8'),basename(file),{maximum:1048576});
  const raw=gunzipSync(bytes,{maxOutputLength:1048576});
  check(raw[0]===0xe9 && raw[2]===0 && raw[3]===0x20 && raw.length>=4096,'Expected a 1 MiB QIO ESP8266 image');
  const mode=raw.includes('lampcontroller')?'lampcontroller':'rayanlamp';
  check(raw.includes('rayanlamp') && raw.includes('/api/lamps') && raw.includes('/upnp/'),'Unexpected product image');
  const headroom=(mode==='lampcontroller'?0xf7000:0xfb000)-Math.ceil(raw.length/4096)*4096;
  return {file,bytes,raw,mode,headroom,...meta};
}
export function multipart(image){
  const boundary='----------------ASA'+randomBytes(16).toString('hex');
  const body=Buffer.concat([
    Buffer.from('--'+boundary+'\r\nContent-Disposition: form-data; name="MD5"\r\n\r\n'+image.compressed_md5+
      '\r\n--'+boundary+'\r\nContent-Disposition: form-data; name="firmware"; filename="RayanLamp.ino.bin"\r\nContent-Type: application/octet-stream\r\n\r\n'),
    image.bytes,Buffer.from('\r\n--'+boundary+'--\r\n')
  ]);
  return {body,headers:{'Content-Type':'multipart/form-data; boundary='+boundary,'Content-Length':body.length}};
}
function call(address,path,{method='GET',key,body,headers={},timeout=8000,lowHeap=false}={}){
  return new Promise((ok,fail)=>{
    const req=request({host:address,method,path,agent:false,signal:AbortSignal.timeout(timeout),
      headers:{Host:host,...headers,...(key?{Authorization:'Bearer '+key}:{})}},response=>{
      const parts=[];let total=0;
      response.on('data',part=>{
        total+=part.length;
        if(total>1048576){response.destroy(Error('Oversized device response'));return;}
        parts.push(part);
      });
      response.on('error',fail);
      response.on('end',()=>response.statusCode===200?ok(Buffer.concat(parts)):fail(Error('HTTP '+response.statusCode)));
    });
    req.on('error',fail);
    if(!body){req.end();return;}
    // Leave room for progress events while the ESP8266 drains its receive
    // window and erases each flash sector. A failed transfer is never replayed.
    const stream=async()=>{
      const step=lowHeap?512:1024;
      for(let offset=0;offset<body.length;offset+=step){
        if(req.destroyed)return;
        const chunk=body.subarray(offset,offset+step);
        if(offset+step>=body.length){req.end(chunk);return;}
        if(!req.write(chunk))await new Promise(resolve=>{
          function resume(){
            req.off('close',resume);
            req.off('drain',resume);
            resolve();
          }
          req.once('close',resume);
          req.once('drain',resume);
        });
        // Avoid holding discovery traffic in the board's UDP queues for the
        // duration of a slow update. Use smaller writes on constrained boards.
        await delay(lowHeap?12:25);
      }
    };
    stream().catch(error=>req.destroy(error));
  });
}
function field(text,name) {
  const match=new RegExp('^'+name+': ([^\\r\\n]+)','mi').exec(text);
  check(match,'Incomplete device identity');return match[1].trim();
}
async function inspect(address,chip,key) {
  const report=(await call(address,'/info',{key})).toString();
  check(field(report,'esp chip id')===chip && !report.includes('CORRUPTED') &&
    field(report,'hostname').toLowerCase()==='rayanlamp' &&
    /^[a-f\d]{1,8}$/i.test(field(report,'settings hash')),'Device identity or integrity changed');
  const info=JSON.parse(await call(address,'/update/info',{key}));
  check(info.product==='rayanlamp' && ['rayanlamp','lampcontroller'].includes(info.mode),'Unexpected target firmware');
  const channels=JSON.parse(await call(address,'/api/lamps',{key}));
  check(channels.mode===info.mode && Array.isArray(channels.lamps) &&
    Number.isInteger(channels.slots??4) && (channels.slots??4)>=1 && (channels.slots??4)<=4 &&
    channels.lamps.length===(info.mode==='lampcontroller'?(channels.slots??4):1) &&
    channels.lamps.every((ch,i)=>ch.id===i+1 && typeof ch.enabled==='boolean' && ch.state==='OFF') &&
    channels.lamps[0].enabled,'Verify all channels and switch them off before updating');
  const heap=/^heap free: (\d+)/mi.exec(report);
  return {...info,channels,settings:field(report,'settings hash'),lowHeap:!!heap && Number(heap[1])<8192};
}
export async function upload(image,proof,view){
  check(/^[a-f\d]{1,8}$/i.test(proof.chip) && /^[a-f\d]{32}$/.test(proof.before),'Missing target chip or expected MD5');
  check(typeof WebSocket==='function','Use Node 22.4 or newer for WebSocket progress');
  const shared=image.mode==='lampcontroller' && image.raw.includes('/api/auth/info');
  const key=proof.token || undefined;
  if(shared){
    check(!key || /^[A-Za-z0-9._~+/-]{16,128}={0,2}$/.test(key),'Invalid session token');
    if(proof.migrate)check(key && !image.raw.includes(key),'Legacy credential must be absent from the replacement');
  }else{
    check(!proof.migrate && key && /^[A-Za-z0-9._~+/-]{32,128}={0,2}$/.test(key) && image.raw.includes(key),
      'The legacy candidate must preserve the maintenance key');
  }
  const access=shared && !proof.migrate ? key:undefined;
  check(Number.isSafeInteger(proof.rollback) && proof.rollback>0 &&
    image.headroom>=proof.rollback+8192,'Insufficient rollback space');
  if(image.headroom<image.compressed_size+8192){
    const bridge=readPackage(resolve(dirname(image.file),'../lampcontroller-lan/lampcontroller.ino.bin.gz'));
    check(bridge.mode==='lampcontroller'&&(shared?bridge.raw.includes('/api/auth/info'):bridge.raw.includes(key))&&
      bridge.compressed_size+8192<=image.headroom&&image.compressed_size+8192<=bridge.headroom,
      'Prepare a matching LAN-only image before a two-step update');
    view.step('Return via','Retained LAN-only image required for the next update','93');
  }
  let address;
  for(let n=0;n<3 && !address;n++){
    try {({address}=await lookup(host,{family:4}));}
    catch(e){if(n===2 || !['EAI_AGAIN','ENOTFOUND'].includes(e.code))throw e;await delay(400);}
  }
  check(/^(?:10\.|192\.168\.|172\.(?:1[6-9]|2\d|3[01])\.)/.test(address),'Expected a private LAN address');
  const before=await inspect(address,proof.chip,access);
  check(before.hash===proof.before,'Running hash changed. Recheck the device');
  if(before.hash===image.raw_md5){view.step('Current','Already running the requested image','92');return;}
  if(before.mode==='lampcontroller'&&image.mode!=='lampcontroller')
    check(!before.channels.lamps.slice(1).some(l=>l.enabled),'Disable expansion lamps before downgrading');
  check(before.free>=image.bytes.length+8192,'Insufficient current OTA space');
  await call(address,'/firmware/download',{key,method:'HEAD'});
  view.step('Preflight','Identity, backup, free space and access confirmed','92');
  // The first one-slot build can have less than two flash sectors of heap
  // free. Leave the second socket closed and recheck relay state over HTTP.
  const ws=before.lowHeap?null:new WebSocket('ws://'+address+'/ws',access?{headers:{Authorization:'Bearer '+access}}:[]);
  let submitted=false;
  try {
    if(!ws){
      view.step('Low heap','Single connection   ·   checking relay state again');
      const now=JSON.parse(await call(address,'/api/lamps',{key:access}));
      check(now.lamps?.length===before.channels.lamps.length &&
        now.lamps.every((ch,i)=>ch.id===i+1 && ch.state==='OFF'),'Lamp in use');
      await delay(500);
    }else await new Promise((ok,fail)=>{
      const timer=setTimeout(()=>fail(Error('No device event channel')),6000);
      ws.onerror=()=>{clearTimeout(timer);fail(Error('WebSocket unavailable'));};
      ws.onmessage=e=>{
        if(e.data==='OFF'){clearTimeout(timer);ok();}
        else if(e.data==='ON'){clearTimeout(timer);fail(Error('Lamp in use'));}
        else if(typeof e.data==='string')flashEvent(view,e.data);
      };
    });
    view.step('Transfer',image.compressed_size+' bytes   ·   single attempt');
    submitted=true;
    const ack=await call(address,'/update',{...multipart(image),key,method:'POST',timeout:90000,lowHeap:before.lowHeap});
    check(ack.toString()==='ok!','No exact upload acknowledgement');
    view.step('Accepted','Waiting for reboot and full sketch readback','93');
  }catch(e){
    if(submitted)throw Error('Transfer outcome requires inspection. No retry. '+e.message);
    throw e;
  }finally{ws?.close();view.clear();}
  const deadline=Date.now()+90000;
  while(Date.now()<deadline){
    await delay(2000);
    let after;
    try{after=await inspect(address,proof.chip,access);}catch{continue;}
    if(after.hash!==image.raw_md5)continue;
    check(after.mode===image.mode && after.settings===before.settings,'Check firmware mode or settings');
    if(image.mode==='lampcontroller')check(after.channels.storage_ready===true,'Catalog storage unavailable');
    const readback=await call(address,'/firmware/download',{key:proof.migrate?undefined:key,timeout:30000});
    check(sha(readback)===sha(image.raw),'Post-reboot SHA-256 mismatch');
    view.step('Verified',image.mode+'   ·   '+image.raw_md5,'92');
    view.step('Readback','SHA-256 matches   ·   settings unchanged   ·   OFF','92');
    return;
  }
  throw Error('Reboot unverified. Inspect the running hash before any retry.');
}
if(process.argv[1] && import.meta.url===pathToFileURL(resolve(process.argv[1])).href){
  const view=lampConsole();
  try{
    view.begin();
    const [file,run,...rest]=process.argv.slice(2);
    check(file && (!run || run==='--run') && !rest.length,'Use board lamp-upload --help');
    const image=readPackage(file);
    view.step('Package',image.mode+'   ·   '+image.raw_size+' raw   ·   '+image.compressed_size+' gzip');
    view.step('Sketch MD5',image.raw_md5);
    if(run)await upload(image,JSON.parse(readFileSync(0,'utf8').replace(/^\uFEFF/,'')),view);
    else view.step('Offline','Both hashes match. No connection or flash requested.','92');
  }catch(e){
    view.step('Stopped',e instanceof SyntaxError?'Malformed metadata':e.message,'91');
    process.exitCode=1;
  }
}
