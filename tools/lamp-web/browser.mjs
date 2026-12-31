// Drives only the isolated lamp.invalid fixture. No physical lamps, accounts or networks.
import { createRequire } from 'node:module';
import { strict as assert } from 'node:assert';
import { mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { resolve, join } from 'node:path';
import { gunzipSync } from 'node:zlib';
import { art, unpack, policy, generate } from './generate.mjs';

generate(true);
const require = createRequire(import.meta.url);
const { chromium } = require('playwright');
const html = gunzipSync(unpack()).toString();
const origin='http://lamp.invalid';
const secret='synthetic'.repeat(5);
const proof=process.argv[2] ? resolve(process.argv[2]) : '';
if (proof) mkdirSync(proof,{recursive:true});
const browser=await chromium.launch({
  executablePath:process.env.CHROME || undefined, headless:true,
  args:['--disable-background-networking','--disable-sync','--no-default-browser-check','--no-first-run']
});
const groups=[];
function snapshot(){
  return {
    mode:'lampcontroller',name:'Rayan Lamp',product:'rayanlamp',model:'RayanLamp',hostname:'rayanlamp.local',
    board_id:'lamp-1234abcd',boot_id:'b'.repeat(32),firmware:'3.0.0-test',revision:4,
    buzzer:true,storage_ready:true,mqtt_enabled:true,mqtt_connected:true,time_synced:true,
    lamps:['Reading','Desk','Window','Lamp 4'].map((name,i)=>({
      id:i+1,name,pin:[5,12,13,14][i],enabled:i!==3,active_low:false,state:i===1||i===3?'OFF':'ON'
    }))
  };
}
async function run(size,width,height,theme,scale=1){
  const key=size+'-'+theme, old=[], frames=[], errors=[], writes=[];
  const data=snapshot();
  const context=await browser.newContext({viewport:{width,height},colorScheme:theme,deviceScaleFactor:scale,offline:true,serviceWorkers:'block'});
  await context.addInitScript(()=>{
    const ids=new Set(),set=window.setInterval,clear=window.clearInterval;
    window.setInterval=(cb,ms,...args)=>{
      const id=set(cb,ms,...args);
      if(ms===7000)ids.add(id);
      return id;
    };
    window.clearInterval=id=>{ids.delete(id);clear(id)};
    window.pollCount=()=>ids.size;
  });
  const page=await context.newPage();
  page.setDefaultTimeout(4000);
  page.on('pageerror',e=>errors.push(String(e)));
  const $=sel=>page.locator(sel);
  let before='on',conflict=false,invalid=false,offline=false,postPending=false;
  const sockets=[];
  page.on('websocket',ws=>sockets.push(ws.url()));
  async function route(r){
    const req=r.request(), url=new URL(req.url()), path=url.pathname;
    assert.equal(url.origin,origin);
    assert.equal(url.search,'');
    assert.equal(req.headers().cookie,undefined);
    if(path==='/'){
      if(before)return r.fulfill({contentType:'text/plain; charset=utf-8',body:art(before)+'\n'});
      return r.fulfill({contentType:'text/html; charset=utf-8',headers:{'Content-Security-Policy':policy(html)},body:html});
    }
    const reply=(value,status=200)=>r.fulfill({status,contentType:'application/json',body:JSON.stringify(value)});
    assert.equal(req.headers().accept,'application/json');
    if(path==='/api/status'){
      assert(!postPending, 'Overlapping poll and command');
      assert.equal(req.method(),'GET');
      assert.equal(req.headers().authorization,undefined);
      if(offline)return r.abort();
      return reply(invalid?{...data,board_id:'unknown'}:data);
    }
    assert.equal(req.method(),'POST');
    assert.match(req.headers()['content-type'],/^application\/x-www-form-urlencoded/);
    const payload=new URLSearchParams(req.postData());
    assert(!req.postData().includes(secret));
    const param=Object.fromEntries(payload);
    if(req.headers().authorization!=='Bearer '+secret)return reply({},401);
    writes.push(path);
    if(path==='/api/buzzer'){
      assert.deepEqual([...payload.keys()],['enabled']);
      data.buzzer=param.enabled==='1';
      return reply({enabled:data.buzzer});
    }
    assert.equal(data.board_id,param.board_id);
    assert.equal(data.boot_id,param.boot_id);
    assert.equal(String(data.revision),param.revision);
    if(conflict){conflict=false; data.revision++;return reply({},409)}
    const item=data.lamps[Number(param.id)-1];
    if(path==='/api/lamps/control'){
      assert.equal(payload.size,5);
      assert(['get','on','off'].includes(param.action));
      assert(item.enabled);
      if(param.action!=='get')item.state=param.action.toUpperCase();
    }else{
      assert.equal(path,'/api/lamps/config');
      assert.equal(payload.size,8);
      Object.assign(item,{name:param.name,pin:Number(param.pin),enabled:param.enabled==='1',active_low:param.active_low==='1'});
      data.revision++;
    }
    return reply(data);
  }
  await page.route('**/*',async r=>{
    const post=r.request().method()==='POST';
    if(post)postPending=true;
    try{await route(r)}
    catch(e){errors.push(e.message);await r.abort()}
    finally{if(post)postPending=false}
  });
  async function shot(id){
    if(!proof||scale!==1)return;
    await page.mouse.move(1,1);
    const buf=await page.screenshot({type:'png',animations:'disabled',scale:'css'});
    assert(buf.length>2400);
    writeFileSync(join(proof,key+'-'+id+'.png'),buf);
    return 'data:image/png;base64,'+buf.toString('base64');
  }
  async function capture(caption){
    const overflow=await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth ||
      [...document.querySelectorAll('dialog[open]')].some(element=>element.scrollWidth>element.clientWidth));
    assert(!overflow,key+': horizontal overflow');
    frames.push({caption,old:data.lamps[0].state==='ON'?0:1,src:await shot(frames.length)});
  }
  async function unlock(){
    if(!await $('dialog').isVisible())await $('#access').click();
    await $('#token').fill(secret);
    await $('#auth button').click();
    await page.waitForFunction(()=>document.querySelector('#lockText').textContent==='Lock');
    assert.equal(await $('#token').inputValue(),'');
  }
  async function settle(){
    await page.waitForFunction(()=>!document.querySelector('#refresh').disabled);
  }
  try{
    if(proof&&scale===1)for(before of ['on','off']){
      await page.goto(origin);
      old.push(await shot(before));
    }
    before='';
    await page.goto(origin);
    await page.waitForFunction(()=>document.querySelector('#link').textContent==='Online');
    assert.equal(await $('#summary').textContent(),'2 of 3 on');
    assert.deepEqual(await page.evaluate(()=>{
      const counts=[window.pollCount()];
      for(const value of [true,false]){
        Object.defineProperty(document,'hidden',{value,configurable:true});
        document.dispatchEvent(new Event('visibilitychange'));
        counts.push(window.pollCount());
      }
      delete document.hidden;
      return counts;
    }),[1,0,1]);
    await settle();
    assert.equal(await $('html').getAttribute('data-theme'),theme);
    await capture('Live status');
    const card=$('.power').first();
    const geometry=()=>card.evaluate(button=>[button,button.querySelector('bdi')].map(e=>{
      const r=e.getBoundingClientRect();return [r.x,r.y,r.width,r.height];
    }));
    const first=await geometry();
    await card.hover();assert.deepEqual(await geometry(),first);
    await page.mouse.down();assert.deepEqual(await geometry(),first);
    await page.mouse.up();
    assert.equal(writes.length,0);
    await capture('Unlock controls');
    await $('#token').fill('x'.repeat(32));
    await $('#auth button').click();
    await page.getByText(/Token rejected/).waitFor();
    assert.equal(await $('#token').inputValue(),'');
    await unlock();
    assert.equal(writes.length,1);
    await card.click();await settle();
    assert.equal(data.lamps[0].state,'OFF');
    await $('#sound').click();await settle();
    assert.equal(data.buzzer,false);
    await capture('Lamp off · buzzer muted');
    await $('.edit').nth(2).click();
    assert(await $('#pin').isDisabled());
    await $('#dismiss').click();
    await $('.edit').first().click();
    assert(!await $('#wiring').isVisible());
    await page.keyboard.press('Escape');
    await $('.edit').last().click();
    await $('#label').fill('Kitchen');
    await $('#enabled').selectOption('1');
    await $('#low').selectOption('1');
    await capture('Configure channel 4');
    await $('#pin').selectOption('12');
    assert(await $('#edit button').isDisabled());
    await $('#pin').selectOption('14');
    await $('#label').fill('س'.repeat(17));
    assert(await $('#edit button').isDisabled());
    await $('#label').fill('Kitchen');
    await $('#edit button').click();await settle();
    assert.equal(data.lamps[3].name,'Kitchen');
    assert(data.lamps[3].enabled&&data.lamps[3].active_low);
    await $('.power').last().click();await settle();
    assert.equal(data.lamps[3].state,'ON');
    assert(await $('#sound').getAttribute('aria-checked')==='false');
    await capture('Updated lamps');
    await $('#device').click();
    assert.equal(await $('pre').textContent(),art('off').trim());
    await capture('Diagnostics');
    await page.keyboard.press('Escape');
    await $('#theme').selectOption(theme==='light'?'dark':'light');
    assert.notEqual(await $('html').getAttribute('data-theme'),theme);
    await $('#theme').selectOption('system');
    assert.deepEqual(await page.evaluate(()=>Object.keys(localStorage)),['board-appearance']);
    assert(!JSON.stringify(await context.storageState()).includes(secret));
    const count=writes.length;
    conflict=true;
    await card.click();await settle();
    assert.equal(data.lamps[0].state,'OFF');
    assert.equal(writes.length,count+1);
    await $('.edit').nth(1).click();
    data.revision++;
    await page.evaluate(()=>document.dispatchEvent(new Event('visibilitychange')));
    await settle();
    assert(await $('#edit button').isDisabled());
    await page.keyboard.press('Escape');
    data.boot_id='c'.repeat(32);
    const previous=writes.length;
    await card.click();await settle();
    assert.equal(writes.length,previous,'No bearer sent when the board changed before a write');
    assert.equal(await $('#lockText').textContent(),'Unlock');
    invalid=true;
    await $('#refresh').click();await settle();
    assert(await $('#access').isDisabled());
    invalid=false;
    data.lamps[1].name='<img src=x onerror=alert(1)>';
    await $('#refresh').click();await settle();
    assert.equal(await $('bdi').nth(1).textContent(),data.lamps[1].name);
    assert.equal(await $('#lamps img').count(),0);
    offline=true;
    await $('#refresh').click();await settle();
    assert.equal(await $('#link').textContent(),'Offline');
    assert(await card.isDisabled());
    assert.deepEqual(sockets,[]);
    assert.equal(errors.length,0);
    console.log('PASS',key,scale+'x');
    if(scale===1)groups.push({size,theme,old,frames});
  }catch(e){console.error(errors,await $('#link').textContent({timeout:200}).catch(()=>''));throw e}
  finally{await context.close()}
}
try{
  for(const [size,w,h] of [['Desktop',1152,780],['Phone',390,844]]){
    for(const theme of ['light','dark'])await run(size,w,h,theme);
  }
  for(const theme of ['light','dark'])await run('Narrow',320,680,theme,1.25);
}finally{await browser.close()}

if(proof){
  const template=readFileSync(new URL('comparison.html.in',import.meta.url),'utf8');
  const proofPage=template.replace('SCREENSHOTS',JSON.stringify(groups));
  assert(Buffer.byteLength(proofPage)<3_000_000);
  assert(!proofPage.includes(secret));
  writeFileSync(join(proof,'comparison-lamp-web.html'),proofPage);
}
