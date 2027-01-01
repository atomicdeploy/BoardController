// Real browser, loopback-only synthetic controller. No device requests.
import { createRequire } from 'node:module';
import { strict as assert } from 'node:assert';
import { mkdirSync,readFileSync,writeFileSync } from 'node:fs';
import { resolve,join } from 'node:path';
import { createServer } from 'node:http';
import { page,policy,generate } from './generate.mjs';

generate(true);
const require=createRequire(import.meta.url);
const { chromium }=require('playwright');
const html=page(process.env.LAMP_ARTWORK||'generic_lamp'), output=process.argv[2] && resolve(process.argv[2]);
if(output)mkdirSync(output,{recursive:true});
const before=process.argv[3] && readFileSync(process.argv[3],'utf8');
const read=f=>readFileSync(new URL(f,import.meta.url));
const fixture=()=>({mode:'lampcontroller',product:'rayanlamp',name:'Rayan Lamp',hostname:'RayanLamp',model:'RayanLamp',firmware:'3.0.0',
  board_id:'lamp-1234abcd',boot_id:'b'.repeat(32),revision:2,slots:1,wifi_mode:1,rssi:-55,ssid:'Studio',buzzer:true,telnet:true,storage_ready:true,
  lamps:[{id:1,name:'Main',body_color:'red',pin:5,state:'OFF',enabled:true,active_low:false}]});
let old=false,auth=false,data,login=false;
const fake='x'.repeat(32);
const server=createServer(async (req,res)=>{
  const path=req.url.split('?')[0];
  const send=(type,body,code=200)=>{res.writeHead(code,{'Content-Type':type});res.end(body)};
  const json=(d,status)=>send('application/json',JSON.stringify(d),status);
  if(path==='/'){
    if(!old)res.setHeader('content-security-policy',policy(html));
    return send('text/html; charset=utf-8',old?before:html);
  }
  if(path==='/api/auth/info')return json({enabled:auth,available:true,authenticated:login,storage:'local'});
  if(path==='/api/status')return json(data);
  if(path==='/info')return json({product:'Rayan Lamp',mode:'lampcontroller',uptime:'01:45:00'});
  if(path==='/api/settings')return json({hostname:'RayanLamp',mode:1,ssid:'Studio',ap_ssid:'Desk',address:'192.0.2.10',gateway:'192.0.2.1',mask:'255.255.255.0',dns:'192.0.2.1',dhcp:true,ap_clients:0,rssi:-55,uptime:6300,heap:9900,staging:480000,hash:'0'.repeat(32),telnet:true,websockets:1,terminals:[]});
  if(path==='/api/auth')return json({enabled:false,users:[],owner:true});
  if(path==='/api/network/scan')return json({running:false,items:[{name:'Studio',channel:6,rssi:-55}]});
  if(path==='/api/network/discover')return json({running:false,items:[{name:'Test receiver',address:'192.0.2.20'}]});
  const assets={'/sw.js':['text/javascript','sw.js'],'/offline':['text/html; charset=utf-8','offline.html'],'/manifest.webmanifest':['application/manifest+json','manifest.webmanifest'],'/favicon.svg':['image/svg+xml','lamp.svg'],'/icon-192.png':['image/png','icon-192.png'],'/icon-512.png':['image/png','icon-512.png']};
  if(Object.hasOwn(assets,path))return send(assets[path][0],read(assets[path][1]));
  let text='';for await(const chunk of req)text+=chunk;
  if(path==='/login'){
    const form=new URLSearchParams(text);
    login=form.get('password')==='sample-only'||form.get('token')===fake;
    return json(login?{token:fake}:{},login?200:401);
  }
  if(path==='/logout'){login=false;return json({})}
  if(path==='/api/lamps/config'){
    const f=JSON.parse(text);
    if(f.boot_id!==data.boot_id || f.revision!==data.revision)return json({},409);
    data.lamps[f.id-1].body_color=f.body_color;++data.revision;return json(data);
  }
  if(path==='/api/lamps/control'){
    const f=JSON.parse(text);
    if(f.boot_id!==data.boot_id || f.revision!==data.revision)return json({},409);
    data.lamps[0].state=f.action.toUpperCase();return json(data);
  }
  if(path==='/api/buzzer'){data.buzzer=JSON.parse(text).enabled;return json({enabled:data.buzzer})}
  return json({},404);
});
await new Promise(r=>server.listen(0,'127.0.0.1',r));
const origin='http://127.0.0.1:'+server.address().port;
const browser=await chromium.launch({executablePath:process.env.CHROME||undefined,headless:true,args:['--disable-background-networking','--disable-sync','--no-default-browser-check']});
const errors=[];
async function run(size,width,height,theme){
  const key=size+'-'+theme;
  data=fixture();login=auth=false;
  const context=await browser.newContext({viewport:{width,height},colorScheme:theme,deviceScaleFactor:1,hasTouch:size==='phone'});
  await context.addInitScript(()=>{
    window.WebSocket=class {
      constructor(){window.currentWS=this;setTimeout(()=>this.onopen?.(),30)}
      send(m){}
      close(){}
    };
  });
  const tab=async()=>{
    const p=await context.newPage();
    p.setDefaultTimeout(4800);
    p.on('pageerror',e=>errors.push(String(e)));
    p.on('console',msg=>{if(/content security policy/i.test(msg.text()))errors.push(msg.text())});
    await p.goto(origin);return p;
  };
  const p=await (async()=>{
    old=!!before;
    if(old){
      const p=await tab();await p.waitForTimeout(500);
      if(output)await p.screenshot({path:join(output,key+'-before.png')});
      data.lamps[0].state='ON';await p.reload();await p.waitForTimeout(500);
      if(output)await p.screenshot({path:join(output,key+'-before-on.png')});
      data.lamps[0].state='OFF';
      await p.evaluate(()=>window.currentWS.onmessage({data:'OFF'}));
      for(const name of ['settings','network','appearance','info']){
        await p.evaluate(n=>openPage(n),name);await p.waitForTimeout(360);
        if(output)await p.screenshot({path:join(output,key+'-before-'+name+'.png')});
      }
      await p.close();old=false;
    }
    return tab();
  })();
  async function capture(name){
    await p.waitForTimeout(570);
    assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),'horizontal overflow '+key+' '+name);
    if(output)await p.screenshot({path:join(output,key+'-'+name+'.png')});
  }
  const visible=async()=>await p.locator('body').innerText();
  await p.waitForSelector('#link[data-status=online]');
  assert(!/Unlock|Public|Secured|Private|Protected|Diagnostics|Lamp 2|MQTT/.test(await visible()));
  await capture('off');
  if(output){
    data.slots=4;data.lamps.push(...[12,13,14].map((pin,i)=>({...data.lamps[0],id:i+2,pin,enabled:false,name:'Lamp '+(i+2)})));
    await p.evaluate(d=>snapshot(d),data);
    assert.equal(await p.locator('.tile.new').count(),3);
    await capture('grid');data.slots=1;data.lamps.splice(1);await p.evaluate(d=>snapshot(d),data);
  }
  await p.click('#art');await p.waitForSelector('[data-on=yes]');await capture('on');
  await p.click('#power');await p.waitForSelector('[data-on=no]');
  await p.evaluate(()=>window.currentWS.onmessage({data:'ON'}));await p.waitForSelector('[data-on=yes]');
  await p.evaluate(()=>window.currentWS.onmessage({data:'OFF'}));await p.waitForSelector('[data-on=no]');
  await p.click('#quick .row:first-child');await p.waitForSelector('#quick [aria-checked=false]');
  const open=name=>p.evaluate(n=>openPage(n),name);
  await p.click('header [aria-label=Settings]');await capture('settings');
  for(const name of ['info','details','network','tcp','endpoint','wifi','ap','scan','discover','accounts','connections','services','commands','sound','firmware','appearance']){
    await open(name);
    assert(!/MQTT|Unlock|Diagnostics|Public|Secured|Private|Protected/.test(await visible()));
    assert(await p.locator('#error').isHidden(),name+' error');
    if(['appearance','network','info'].includes(name))await capture(name);
  }
  await open('lamp');await capture('body');
  assert.equal(await p.locator('[data-accent=red]').getAttribute('aria-pressed'),'true');
  await p.click('[data-accent=green]');await p.getByText('Save lamp',{exact:true}).click();
  await p.waitForFunction(()=>data.lamps[0].body_color==='green');
  assert.equal(data.lamps[0].body_color,'green');
  await open('appearance');
  const peer=await tab();await peer.waitForSelector('#link[data-status=online]');
  await p.click('[data-accent=blue]');
  await peer.waitForSelector('html[data-accent=blue]',{state:'attached'});
  await peer.close();await p.keyboard.press('Escape');
  await p.evaluate(()=>navigator.serviceWorker.ready.then(()=>true));
  await context.setOffline(true);await p.reload();await p.waitForSelector('h1');
  assert.match(await visible(),/offline/i);
  await context.setOffline(false);auth=true;await p.reload();
  await p.waitForSelector('#sheet[open] [autocomplete=username]');
  await p.fill('[autocomplete=username]','owner');await p.fill('[autocomplete=current-password]','sample-only');
  await p.click('#sheet .primary');await p.waitForSelector('#link[data-status=online]');
  assert(await p.evaluate(()=>localStorage.getItem('BoardSession')?.length===32));
  await open('settings');await p.getByText('Sign out',{exact:true}).click();
  await p.waitForSelector('#sheet[open] [autocomplete=username]');
  assert.equal(await p.evaluate(()=>localStorage.getItem('BoardSession')),null);
  await context.close();console.log('PASS',key,'views, socket events, tab sync, service worker, login and logout');
}
try{
  for(const theme of ['light','dark']){
    await run('desktop',1280,840,theme);
    await run('phone',390,844,theme);
  }
  assert.deepEqual(errors,[]);
  if(before && output){
    const groups=[];
    for(const size of ['Desktop','Phone'])for(const theme of ['light','dark']){
      const key=size.toLowerCase()+'-'+theme;
      const src=name=>'data:image/png;base64,'+readFileSync(join(output,key+'-'+name+'.png')).toString('base64');
      groups.push({size,theme,old:['before','before-on','before-settings','before-network','before-appearance','before-info'].map(src),frames:
        ['off','on','settings','network','appearance','info'].map((name,old)=>({old,caption:name[0].toUpperCase()+name.slice(1),src:src(name)}))});
    }
    const proof=read('comparison.html.in').toString().replace('SCREENSHOTS',()=>JSON.stringify(groups));
    writeFileSync(join(output,'comparison-lamp-web.html'),proof);
  }
}finally{await browser.close();server.closeAllConnections();server.close()}
