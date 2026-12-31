import assert from 'node:assert/strict';
import { closeSync, fstatSync, openSync, readFileSync, statSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { runInNewContext } from 'node:vm';
import { portableGzip } from '../tools/portable-gzip.mjs';
import { generate, page, unpack, policy, art, limit } from '../tools/lamp-web/generate.mjs';

const file = new URL('../firmware/lampcontroller/LampWeb.h',import.meta.url);
const fd = openSync(file, 'r');
let before, header;
try {
  before = fstatSync(fd);
  header = readFileSync(fd,'utf8');
} finally {
  closeSync(fd);
}
const bytes=unpack();
assert.equal(generate(true),bytes.length);
const after = statSync(file);
assert.equal(after.ino,before.ino,'Verification must not replace flash assets');
assert.equal(after.mtimeMs,before.mtimeMs,'Verification must not rewrite flash assets');
const source = page();
assert.deepEqual(gunzipSync(bytes),Buffer.from(source));
assert.deepEqual(bytes,portableGzip(Buffer.from(source)));
assert(bytes.length<=limit);
assert(header.includes(policy(source)));
assert(!policy(source).includes('unsafe-inline'));
assert(!/BOARD_ICON|STUDIO_(LIGHT|DARK)|LAMP_(ON|OFF)|\.innerHTML/.test(source));
for(const state of ['on','off'])assert(source.includes(JSON.stringify(art(state).trim())));
assert(!/<(?:img|link|script)[^>]+(?:src|href)="(?!data:|\/(?!\/))/i.test(source));

const functions=source.slice(source.indexOf('const fence='),source.indexOf('function setOnline('));
const {valid,validName,same}=runInNewContext(functions+'\n({valid,validName,same})',{TextEncoder});
const status={
  mode:'lampcontroller',product:'rayanlamp',board_id:'lamp-1234abcd',boot_id:'a'.repeat(32),
  revision:0,buzzer:false,storage_ready:true,
  lamps:[5,12,13,14].map((pin,i)=>({name:'Lamp '+(i+1),pin,id:i+1,state:'OFF',enabled:i===0,active_low:false}))
};
assert(valid(status));
assert(valid({...status,slots:1,lamps:status.lamps.slice(0,1)}));
assert(!valid({...status,slots:1}));
assert(!/Unlock|Diagnostics|Keep in memory|>Public<|>Protected</i.test(source));
assert(source.includes('BroadcastChannel') && source.includes('navigator.serviceWorker.register'));
assert(same(status,{...status,revision:0,optional:'future'}));
for(const field of [{board_id:'lamp-12345678'},{boot_id:'b'.repeat(32)},{revision:1}])
  assert(!same(status,{...status,...field}));
for(const field of [{mode:'unknown'},{product:'other'},{board_id:''},{boot_id:''},
                    {revision:-1},{revision:2**32},{lamps:status.lamps.slice(1)},{buzzer:'false'}])
  assert(!valid({...status,...field}));
for(const field of [{pin:12},{enabled:false},{active_low:true},{state:1},{id:2}]){
  const lamps=structuredClone(status.lamps);
  Object.assign(lamps[0],field);
  assert(!valid({...status,lamps}));
}
assert(validName('س'.repeat(16)));
for(const name of ['',' Desk','Lamp ','a\nb','x'.repeat(33),'س'.repeat(17)])assert(!validName(name));
console.log('PASS lampcontroller flash asset, identity, primary relay and UTF-8 limits');

const routes=readFileSync(new URL('../firmware/lampcontroller/LampPreferences.h',import.meta.url),'utf8');
for(const path of ['/api/network','/api/network/scan','/api/network/discover'])
  assert(routes.includes('{"'+path+'", '),path+' must not absorb child routes');
const router=readFileSync(new URL('../firmware/lampcontroller/LampRoutes.h',import.meta.url),'utf8');
assert(router.includes('r->url() == route.path') && router.includes('route.methods.matches(r->method())'));
