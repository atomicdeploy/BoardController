// Standalone offline tests. All transport exports are replaced before importing
// the uploader and checked before any simulation may enter its upload path.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { EventEmitter } from 'node:events';
import { mkdirSync, mkdtempSync, rmdirSync, unlinkSync, writeFileSync } from 'node:fs';
import { syncBuiltinESMExports } from 'node:module';
import { basename, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { gzipSync } from 'node:zlib';
import dns from 'node:dns/promises';
import http from 'node:http';
import timers from 'node:timers/promises';
import { lampConsole, flashEvent } from '../tools/lamp-console.mjs';

const key='synthetic-test-value-only-'.repeat(2);
const proof={chip:'abc123',token:key,rollback:16384,before:'a'.repeat(32)};
const md5=bytes=>createHash('md5').update(bytes).digest('hex');
const build=fileURLToPath(new URL('../build/native/',import.meta.url));
mkdirSync(build,{recursive:true});
const root=mkdtempSync(join(build,'mock-lamp-'));
const paths=new Set(), folders=new Set();
function write(path,content) {
  paths.add(path);
  writeFileSync(path,content);
}

// The same two-record manifest and binary multipart extraction exercised by
// PU850's uploader tests. This generator never opens a real firmware image.
function fixture(name,mode='lampcontroller',{length=8192,entropy=0,token=key,patch=()=>{}}={}){
  const dir=join(root,name);
  mkdirSync(dir,{recursive:true});
  folders.add(dir);
  const file=join(dir,'lampcontroller.ino.bin.gz');
  const raw=Buffer.alloc(length);
  let seed=123;
  for(let i=0;i<entropy;i++){
    seed=(Math.imul(seed,1664525)+1013904223)>>>0;
    raw[i]=seed>>>24;
  }
  raw.set([0xe9,3,0,0x20]);
  raw.write('rayanlamp\0/api/lamps\0/upnp/\0'+mode+'\0'+token,64);
  patch(raw);
  const bytes=gzipSync(raw);
  const manifest=md5(raw)+' *'+basename(file)+'\r\n'+md5(bytes)+' *'+basename(file)+' (compressed)\r\n';
  write(file,bytes);
  write(file+'.md5',manifest);
  return {file,raw,bytes,manifest};
}
function verifyBody(image,{headers,body}){
  const boundary=headers['Content-Type'].match(/^multipart\/form-data; boundary=([-a-zA-Z0-9]+)$/)?.[1];
  assert(boundary);
  assert.equal(Number(headers['Content-Length']),body.length);
  const parts=body.toString('latin1').split('--'+boundary);
  assert.equal(parts.length,4);
  assert.equal(parts[0],'');
  assert.equal(parts[1],'\r\nContent-Disposition: form-data; name="MD5"\r\n\r\n'+md5(image.bytes)+'\r\n');
  assert.match(parts[2],/^(\r\n)Content-Disposition: form-data; name="firmware"; filename="RayanLamp.ino.bin"\r\nContent-Type: application\/octet-stream\r\n\r\n/);
  const binary=parts[2].slice(parts[2].indexOf('\r\n\r\n')+4,-2);
  assert(Buffer.from(binary,'latin1').equals(image.bytes));
  assert.equal(parts[3],'--\r\n');
  return boundary;
}
function sink(tty=false,env={},columns=46){
  const out={isTTY:tty,columns,text:'',write(s){this.text+=s}};
  const view=lampConsole(out,env);
  return {view,out};
}
function consoleChecks(){
  for(const [tty,env] of [[false,{}],[true,{NO_COLOR:'1'}],[true,{NO_COLOR:''}],[true,{TERM:'dumb'}]]){
    const {view,out}=sink(tty,env);
    view.begin();
    view.step('Notice','\x1b]0;title\x07OK\r\n\x1b[31mred\tend');
    for(const event of ['server:hello','update:start','update:0%','update:1%','update:11%','update:11%',
      'update:9%','update:19%','update:20%','update:999%','update:100%','update:end','rebooting',
      'update:error,4','update:error,999999','update:3% extra','message:secret']) flashEvent(view,event);
    assert.doesNotMatch(out.text,/\x1b|\x07|\r|\t|title|secret|999999/);
    assert.match(out.text,/RAYAN LAMP/);
    assert.deepEqual([...out.text.matchAll(/^Flash +(\d+)%/gm)].map(m=>Number(m[1])),[0,11,20,100]);
    for(const label of ['Writing','Finalized','Restart','Device'])assert(out.text.includes(label));
  }
  for(const width of [28,44,80,150]){
    const {view,out}=sink(true,{},width);
    view.progress(25);
    const single=out.text;
    assert.match(single,/^\r\x1b\[2K\x1b\[1;96m/);
    const plain=single.replace(/\x1b\[[\d;]*[mK]|\r/g,'');
    assert(plain.length<width && plain.length<=96);
    for(const n of [25,20,0,-1,5.5,101,NaN])view.progress(n);
    assert.equal(out.text,single);
    view.clear();
    assert.equal(out.text,single+'\r\x1b[2K');
    view.clear();
    assert.equal(out.text,single+'\r\x1b[2K');
    view.progress(100);
    view.step('Done','ok');
    assert.match(out.text,/100%.*\r\x1b\[2K.*Done/);
  }
}
consoleChecks();

const originals={lookup:dns.lookup,request:http.request,delay:timers.setTimeout,
  ws:Object.getOwnPropertyDescriptor(globalThis,'WebSocket'),now:Date.now};
let device;
const address='192.168.11.44';
class Socket {
  constructor(url){
    assert.equal(url,'ws://'+address+'/ws');
    device.socket=this;
    queueMicrotask(()=>{
      if(device.wsError)return this.onerror();
      this.fire('server:ESP8266_OK');
      this.fire(device.inUse?'ON':'OFF');
    });
  }
  fire(data){this.onmessage({data})}
  close(){this.closed=true}
}
function fakeRequest(options,callback){
  const req=new EventEmitter();
  const chunks=[];
  req.write=chunk=>{
    assert(chunk.length<=1024);
    chunks.push(chunk);
    queueMicrotask(()=>req.emit('drain'));
    return false;
  };
  req.destroy=error=>req.emit('error',error);
  req.end=body=>queueMicrotask(()=>{
    try {
      if(body)body=Buffer.concat([...chunks,body]);
      const {path,headers,method}=options;
      const d=device;
      d.calls.push(method+' '+path);
      assert.equal(options.host,address);
      assert.equal(options.agent,false);
      assert.equal(headers.Host,'rayanlamp.local');
      const protectedPath=path==='/update'||path==='/firmware/download';
      const present=protectedPath && !d.keyless && !(d.migrate && d.uploads);
      assert.equal(headers.Authorization,present?'Bearer '+key:undefined);
      let value,status=200;
      const after=d.uploads>0;
      const mode=after?d.image.mode:(d.beforeMode||'lampcontroller');
      const hash=after&&!d.stale?d.image.raw_md5:d.before;
      if(path==='/info'){
        value='esp chip id: '+d.chip+'\nhostname: '+d.hostname+'\nfirmware hash: '+hash+
          (d.corrupted?' (CORRUPTED!)':'')+'\nsettings hash: '+(after&&d.changed?'42':d.settings)+'\n'+
          (d.lowHeap?'heap free: 6944\n':'');
      }else if(path==='/update/info'){
        value=JSON.stringify({mode,product:d.product,hash,free:d.free,size:8192});
      }else if(path==='/api/lamps'){
        const lamps=Array.from({length:mode==='lampcontroller'?(d.one?1:4):1},(_,i)=>({
          id:i+1,name:'Test '+i,pin:[5,12,13,14][i],active_low:false,
          enabled:i===0||!!d.expanded,state:'OFF'
        }));
        d.alter?.(lamps);
        value=JSON.stringify({mode,slots:d.one?1:undefined,lamps,storage_ready:!d.noStorage});
      }else if(method==='HEAD'&&path==='/firmware/download'){
        status=d.headStatus||200;value='';
      }else if(method==='GET'&&path==='/firmware/download'){
        assert(after);
        value=d.badReadback?Buffer.alloc(64):d.image.raw;
      }else if(method==='POST'&&path==='/update'){
        assert.equal(++d.uploads,1);
        verifyBody(d.image,{headers,body});
        for(const item of ['update:start','update:1%','update:21%','update:100%','update:end','rebooting'])
          d.socket?.fire(item);
        if(d.disconnected)throw Error('Simulated transport interruption');
        value=d.ack??'ok!';
      }else assert.fail('Unexpected offline request');
      const res=new EventEmitter();
      res.statusCode=status;
      res.destroy=e=>res.emit('error',e);
      callback(res);
      if(value.length)res.emit('data',Buffer.from(value));
      res.emit('end');
    }catch(error){req.emit('error',error)}
  });
  return req;
}

try{
  dns.lookup=async(name,{family})=>{
    assert.equal(name,'rayanlamp.local');
    assert.equal(family,4);
    ++device.lookups;
    return {address:device.external?'203.0.113.17':address};
  };
  http.request=fakeRequest;
  timers.setTimeout=async ms=>{device.time+=ms};
  Date.now=()=>device.time;
  Object.defineProperty(globalThis,'WebSocket',{value:Socket,configurable:true});
  syncBuiltinESMExports();
  assert.equal((await import('node:dns/promises')).lookup,dns.lookup);
  assert.equal((await import('node:http')).request,fakeRequest);
  assert.equal((await import('node:timers/promises')).setTimeout,timers.setTimeout);
  const {readPackage,multipart,upload}=await import('../tools/lamp-upload.mjs');
  const normal=fixture('normal');
  const image=readPackage(normal.file);
  const legacy=readPackage(fixture('legacy','rayanlamp').file);
  assert.equal(image.mode,'lampcontroller');
  assert.equal(legacy.mode,'rayanlamp');
  assert.equal(image.headroom,0xf7000-8192);
  assert.equal(legacy.headroom,0xfb000-8192);
  assert(image.bytes.equals(normal.bytes)&&image.raw.equals(normal.raw));
  assert.equal(image.raw_md5,md5(normal.raw));
  assert.equal(image.compressed_md5,md5(normal.bytes));
  assert.notEqual(verifyBody(image,multipart(image)),verifyBody(image,multipart(image)));

  function cli(path,...args){
    const src=fileURLToPath(new URL('../tools/lamp-upload.mjs',import.meta.url));
    // Child CLI cases only exercise package inspection or argument rejection.
    return spawnSync(process.execPath,[src,path,...args],{encoding:'utf8',timeout:8000,
      env:{NO_COLOR:'1',SystemRoot:process.env.SystemRoot||''}});
  }
  const offline=cli(normal.file);
  assert.equal(offline.status,0);
  assert.match(offline.stdout,/Offline.*No connection or flash/);
  assert(!offline.stdout.includes(key));
  assert.equal(cli(normal.file,'--invalid').status,1);

  for(const [text,reason] of [
    [normal.manifest.split('\n')[0],/two non-empty/],
    [normal.manifest.replace(image.compressed_md5,'0'.repeat(32)),/Compressed firmware MD5/],
    [normal.manifest.replace(image.raw_md5,'0'.repeat(32)),/Raw firmware MD5/],
    [normal.manifest.replace(basename(normal.file),'other.gz'),/different firmware/],
    ['x'.repeat(65536),/Invalid artifact length/]
  ]){
    write(normal.file+'.md5',text);
    assert.throws(()=>readPackage(normal.file),reason);
  }
  write(normal.file+'.md5',normal.manifest);
  for(const [name,opts,reason] of [
    ['too-short',{length:2048},/ESP8266/],['too-long',{length:1048577},/oversized/],
    ['wrong-mode',{patch:b=>{b[2]=1}},/ESP8266/],['wrong-size',{patch:b=>{b[3]=0x40}},/ESP8266/],
    ['wrong-product',{patch:b=>b.fill(0,64,100)},/product image/]
  ])assert.throws(()=>readPackage(fixture(name,'lampcontroller',opts).file),reason);

  async function simulate(overrides={},error=null,expected=0,candidate=image,receipt=proof){
    const {view,out}=sink();
    device={time:0,calls:[],uploads:0,lookups:0,chip:proof.chip,settings:'1234ef00',hostname:'rayanlamp',
      product:'rayanlamp',before:proof.before,free:600000,image:candidate,...overrides};
    if(error)await assert.rejects(upload(candidate,receipt,view),error);
    else await upload(candidate,receipt,view);
    assert.equal(device.uploads,expected);
    if(device.socket)assert.equal(device.socket.closed,true);
    assert(!out.text.includes(key));
    assert(!out.text.includes('\x1b'));
    return out.text;
  }
  for(const [change,reason] of [
    [{before:undefined},/expected MD5/],[{chip:''},/target chip/],[{token:'invalid'},/maintenance key/],
    [{token:'c'.repeat(48)},/maintenance key/],[{rollback:0},/rollback space/],
    [{rollback:image.headroom},/rollback space/]
  ]){
    await simulate({},reason,0,image,{...proof,...change});
    assert.equal(device.lookups,0);
  }
  for(const [change,reason] of [
    [{external:true},/private LAN/],[{chip:'aabbcc'},/identity/],
    [{hostname:'another'},/identity/],[{settings:'abcd, status: 1'},/integrity/],
    [{corrupted:true},/integrity/],[{product:'unknown'},/target firmware/],
    [{before:undefined},/hash/],[{before:'b'.repeat(32)},/hash/],
    [{alter:a=>a.splice(1)},/channels/],[{alter:a=>{a[2].id=2}},/channels/],
    [{alter:a=>{a[3].state='ON'}},/channels/],[{alter:a=>{a[0].enabled=false}},/channels/],
    [{alter:a=>{a[1].enabled=1}},/channels/],[{free:image.bytes.length+8191},/current OTA/],
    [{headStatus:401},/HTTP 401/],[{inUse:true},/Lamp in use/],[{wsError:true},/WebSocket unavailable/]
  ])await simulate(change,reason);
  await simulate({expanded:true},/Disable expansion/,0,legacy);
  const already=await simulate({before:image.raw_md5},null,0,image,{...proof,before:image.raw_md5});
  assert.match(already,/Already running/);
  assert(!device.socket);
  for(const [change,reason] of [
    [{ack:'ok!\n'},/No retry/],[{ack:'\x1b[31mok!\x1b[0m'},/No retry/],
    [{disconnected:true},/No retry/],[{changed:true},/mode or settings/],
    [{noStorage:true},/Catalog storage/],[{stale:true},/Reboot unverified/],
    [{badReadback:true},/SHA-256 mismatch/]
  ])await simulate(change,reason,1);
  const text=await simulate({beforeMode:'rayanlamp'},null,1);
  for(const label of ['Preflight','Writing','21%','Finalized','Restart','Verified','Readback'])assert(text.includes(label));
  assert.deepEqual(device.calls,['GET /info','GET /update/info','GET /api/lamps','HEAD /firmware/download',
    'POST /update','GET /info','GET /update/info','GET /api/lamps','GET /firmware/download']);

  const guest=readPackage(fixture('guest','lampcontroller',{token:'/api/auth/info'}).file);
  await simulate({keyless:true,one:true},null,1,guest,{...proof,token:null});
  await simulate({keyless:true,one:true,lowHeap:true},null,1,guest,{...proof,token:null});
  assert(!device.socket);
  assert.equal(device.calls.filter(p=>p==='GET /api/lamps').length,3);
  await simulate({migrate:true},null,1,guest,{...proof,migrate:true});
  await simulate({},/Legacy credential/,0,guest,{...proof,token:null,migrate:true});
  const large=readPackage(fixture('full','lampcontroller',{length:720896,entropy:350000}).file);
  assert(large.compressed_size+8192>large.headroom);
  await simulate({},/ENOENT/,0,large);
  for(const [mode,opts] of [
    ['rayanlamp',{}],['lampcontroller',{token:'z'.repeat(48)}],
    ['lampcontroller',{length:720896}],['lampcontroller',{length:401408,entropy:350000}]
  ]){
    fixture('lampcontroller-lan',mode,opts);
    await simulate({},/matching LAN-only/,0,large);
    assert.equal(device.lookups,0);
  }
  const bridge=fixture('lampcontroller-lan');
  const via=await simulate({},null,1,large);
  assert.match(via,/Return via/);
  const tool=fileURLToPath(new URL('../tools/lamp-bridge.mjs',import.meta.url));
  for(const [space,compressed,ok] of [
    [large.headroom,large.compressed_size,true],
    [bridge.bytes.length+8191,large.compressed_size,false],
    [large.headroom,readPackage(bridge.file).headroom-8191,false]
  ]){
    const result=spawnSync(process.execPath,[tool,bridge.file,String(space),String(compressed)],{timeout:8000,encoding:'utf8'});
    assert.equal(result.status===0,ok);
  }
  console.log('PASS offline lamp upload, VT/plain progress, multipart, refusal paths, recovery bridge and simulated readback');
}finally{
  dns.lookup=originals.lookup;
  http.request=originals.request;
  timers.setTimeout=originals.delay;
  Date.now=originals.now;
  if(originals.ws)Object.defineProperty(globalThis,'WebSocket',originals.ws);
  else delete globalThis.WebSocket;
  syncBuiltinESMExports();
  for(const path of paths)unlinkSync(path);
  for(const dir of folders)rmdirSync(dir);
  rmdirSync(root);
}
