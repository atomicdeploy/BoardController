// Track real compiler outputs. Cached objects are never counted as rebuilt.
import {spawn} from 'node:child_process';
import {watch,mkdirSync,statSync} from 'node:fs';
import {join} from 'node:path';
import {once} from 'node:events';
import {lampConsole} from './lamp-console.mjs';

const [policy,cache,cli,...args]=process.argv.slice(2);
if(!['LAN ONLY','INSECURE MQTT TEST','VERIFIED TLS POLICY'].includes(policy) || args[0]!=='compile')
  throw Error('Use board firmware --target esp8266 --game-mode lampcontroller');
const view=lampConsole();
view.step('RAYAN LAMP','BoardController   /   ESP8266   /   BUILD','95');
view.step('Network',policy,policy.startsWith('INSECURE')?'93':'96');
view.step('Compile','Arduino CLI   ·   '+args[args.indexOf('--jobs')+1]+' workers   ·   '+(args.includes('--clean')?'fresh':'cached'));
const started=performance.now(),since=Date.now();
let watcher,linked=false;
const objects=new Set();
try {
  mkdirSync(cache,{recursive:true});
  watcher=watch(cache,{recursive:true},(_,path)=>{
    if(!path||!(/\.(?:o|elf)$/.test(path)))return;
    const artifact=statSync(join(cache,path),{throwIfNoEntry:false});
    if(!artifact||artifact.mtimeMs<since||artifact.size===0)return;
    if(path.endsWith('.o')&&!objects.has(path)){
      objects.add(path);
      if(objects.size===1||objects.size%30===0)view.step('Objects',objects.size===1?'1 compiler output observed':objects.size+' compiler outputs observed');
    }else if(!linked&&path.endsWith('.elf')){
      linked=true;view.step('Link','Resolving symbols and flash layout');
    }
  });
  watcher.on('error',()=>watcher.close());
} catch {view.step('Monitor','Object events unavailable. Following compiler output.','93');}
try {
  const child=spawn(cli,args,{shell:false,stdio:'inherit',windowsHide:true});
  const stop=()=>child.kill('SIGINT');
  process.once('SIGINT',stop);
  const [code]=await once(child,'close');
  process.removeListener('SIGINT',stop);
  process.exitCode=code??1;
  view.step(code===0?'Compiled':'Failed',((performance.now()-started)/1000).toFixed(2)+' s'+
    (code===0?'   ·   checking OTA space and EEPROM boundary':''),code===0?'92':'91');
} finally {watcher?.close();}
