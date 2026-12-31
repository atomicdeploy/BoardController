'use strict';
const $=id=>document.getElementById(id);
const art={ON:LAMP_ON,OFF:LAMP_OFF};
const accents=['semantic','green','red','blue','orange','yellow','magenta','cyan','white'];
const prefsKey='rayan-lamp-preferences', sessionKey='BoardSession';
const colorScheme=matchMedia('(prefers-color-scheme:dark)');
const sheet=$('sheet'),content=$('content');
const bus='BroadcastChannel' in window?new BroadcastChannel('rayan-lamp'):null;
let prefs={},auth={},data,settings,route='',selected=1,revision=0,ws,retry,waiting,errors=0;
let memory='',busy=false,connected=false,noticeTimer,authTimer,serial=0,navId=0;
const cap=s=>s[0].toUpperCase()+s.slice(1);
function paint(){
  try{prefs=JSON.parse(localStorage.getItem(prefsKey))||{}}catch{}
  const theme=prefs.theme==='light'||prefs.theme==='dark'?prefs.theme:colorScheme.matches?'dark':'light';
  document.documentElement.dataset.theme=theme;
  document.documentElement.dataset.accent=accents.includes(prefs.accent)?prefs.accent:'semantic';
  document.querySelector('[name=theme-color]').content=theme==='dark'?'#10131a':'#f4f3f0';
}
function preference(name,value){
  prefs[name]=value;
  try{localStorage.setItem(prefsKey,JSON.stringify(prefs))}catch{}
  paint();bus?.postMessage('appearance');drawQuick();
}
function haptic(){if(prefs.vibrate!==false)navigator.vibrate?.(16)}
function token(value){
  if(value!==undefined)memory=value;
  try{
    const store=auth.storage==='local'?localStorage:auth.storage==='session'?sessionStorage:null;
    if(value!==undefined){
      if(store && value)store.setItem(sessionKey,value);
      if(!value)for(const s of [localStorage,sessionStorage])s.removeItem(sessionKey);
    }
    return store?.getItem(sessionKey)||memory;
  }catch{return memory}
}
function report(message){
  const area=sheet.open?$('error'):$('toast');
  area.textContent=message;area.hidden=false;
  clearTimeout(noticeTimer);noticeTimer=setTimeout(()=>area.hidden=true,4200);
}
function node(tag,text='',cls=''){
  const n=document.createElement(tag);n.className=cls;n.textContent=text;return n;
}
function icon(name){
  const ns='http://www.w3.org/2000/svg',svg=document.createElementNS(ns,'svg'),use=document.createElementNS(ns,'use');
  use.setAttribute('href','#i-'+name);svg.setAttribute('aria-hidden','true');svg.append(use);return svg;
}
function bind(b,fn){
  b.onclick=async()=>{
    if(b.disabled)return;
    $('error').hidden=true;b.disabled=true;
    try{await fn()}catch(e){report(e.message)}
    finally{if(b.isConnected)b.disabled=false}
  };
  return b;
}
function button(text,fn,cls='secondary',target=content){
  const b=node('button',text,cls);b.type='button';target.append(b);return bind(b,fn);
}
function row(target,symbol,title,sub,fn,enabled){
  const b=button('',fn,'row',target),name=node('span',title);
  if(sub)name.append(node('small',sub));
  b.append(icon(symbol),name);
  if(typeof enabled==='boolean'){
    b.setAttribute('role','switch');b.setAttribute('aria-checked',enabled);
    b.append(node('i','','switch'));
  }else b.append(icon('more'));
  return b;
}
function line(name,value,target=content){
  const a=node('div','','pair'), boolean=typeof value==='boolean';
  a.append(node('span',name),node('b',boolean?(value?'Enabled':'Disabled'):String(value??'—'),boolean?value?'good':'bad':''));
  target.append(a);
}
function group(text){content.append(node('h3',text))}
function hint(text){content.append(node('p',text,'muted'))}
function field(name,value='',type='text',limit=64){
  const label=node('label',name),v=node('input');v.type=type;
  if(type==='checkbox'){v.checked=!!value;label.prepend(v)}
  else{v.value=value;v.maxLength=limit;v.autocomplete=type==='password'?'new-password':'off';v.spellcheck=false;label.append(v)}
  content.append(label);return v;
}
function select(name,values,value){
  const label=node('label',name),v=node('select');
  for(const [key,text] of Object.entries(values))v.append(new Option(text,key));
  v.value=String(value);label.append(v);content.append(label);return v;
}
async function request(path,fields,asJSON=false,withAuth=true){
  const options={cache:'no-store',credentials:'same-origin',redirect:'error',headers:{Accept:'application/json'},signal:AbortSignal.timeout(11000)};
  const key=auth.enabled && withAuth && token();
  if(key)options.headers.Authorization='Bearer '+key;
  if(fields!==undefined){
    options.method='POST';
    if(asJSON){options.body=JSON.stringify(fields);options.headers['Content-Type']='application/json'}
    else options.body=new URLSearchParams(fields);
  }
  let res;
  try{res=await fetch(path,options)}catch{throw Error('No response. Check the connection before trying again.')}
  const result=await res.json().catch(()=>({}));
  if(res.status===401 && path!=='/login'){
    token('');disconnect();setOnline(false);
    clearTimeout(authTimer);authTimer=setTimeout(start,350);
  }
  if(!res.ok)throw Error(result.error||('Request failed ('+res.status+')'));
  return result;
}
const fence=d=>({board_id:d.board_id,boot_id:d.boot_id,revision:d.revision});
const validName=s=>typeof s==='string' && !/[\u0000-\u001f\u007f]/.test(s) && s===s.trim() && s.length>0 && new TextEncoder().encode(s).length<=32;
const valid=d=>!!d && d.mode==='lampcontroller' && d.product==='rayanlamp' && !!d.board_id && !!d.boot_id &&
  Number.isInteger(d.revision) && d.revision>=0 && d.revision<4294967296 && typeof d.buzzer==='boolean' &&
  Array.isArray(d.lamps) && d.lamps.length===(d.slots??4) && d.lamps.length>=1 && d.lamps.length<=4 &&
  d.lamps.every((l,i)=>l.id===i+1 && validName(l.name) && ['ON','OFF'].includes(l.state) &&
    typeof l.active_low==='boolean' && typeof l.enabled==='boolean' && (i?[12,13,14].includes(l.pin):l.pin===5 && l.enabled && !l.active_low));
const same=(a,b)=>a.board_id===b.board_id && a.boot_id===b.boot_id && a.revision===b.revision;
function setOnline(ok){
  connected=ok;
  $('link').textContent=ok?'Online':'Offline';$('link').dataset.status=ok?'online':'offline';
  $('power').disabled=$('art').disabled=$('edit').disabled=busy||!ok;
  if(!ok){$('state').textContent='Waiting for the lamp';document.body.dataset.on='no'}
  drawQuick();
}
function showState(){
  if(!data)return;
  const lamp=data.lamps[0],on=lamp.state==='ON';
  document.body.dataset.on=on?'yes':'no';
  $('state').textContent=on?'On':'Off';$('name').textContent=lamp.name;
  $('host').textContent=data.hostname.replace(/\.local$/i,'')+'.local';
  for(const id of ['art','power']){
    $(id).setAttribute('aria-pressed',String(on));
    $(id).setAttribute('aria-label',(on?'Turn off ':'Turn on ')+lamp.name);
  }
  document.title='Rayan Lamp · '+(on?'On':'Off');
  const favicon='<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><rect width="32" height="32" rx="8" fill="#192034"/><path d="M4 16a12 11 0 0 1 24 0H4M15 16h2v8h6v2H9v-2h6z" fill="'+(on?'#ffc365':'#94a1ba')+'"/></svg>';
  $('favicon').href='data:image/svg+xml,'+encodeURIComponent(favicon);
  const extra=$('moreLamps');extra.replaceChildren();
  const others=data.lamps.slice(1).filter(l=>l.enabled);
  extra.hidden=!others.length;
  for(const l of others)row(extra,'lamp',l.name,'',()=>control(l.id),l.state==='ON');
}
function snapshot(d){
  if(!valid(d))throw Error('Unexpected lamp response.');
  if(data && d.boot_id===data.boot_id && d.revision<data.revision)return;
  data=d;showState();setOnline(true);
}
async function refresh(){snapshot(await request('/api/status'))}
function disconnect(){
  clearTimeout(retry);clearTimeout(waiting);
  if(ws){ws.onclose=ws.onmessage=ws.onerror=null;ws.close();ws=null}
}
function later(){
  clearTimeout(retry);
  retry=setTimeout(start,Math.min(15000,1000*2**Math.min(4,errors++)));
}
function connect(){
  disconnect();
  ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
  ws.onopen=()=>{errors=0;ws.send('get')};
  ws.onmessage=e=>{
    try{
      const s=e.data;
      if(s==='ON'||s==='OFF'){if(data){data.lamps[0].state=s;showState();setOnline(true)}}
      else if(s.startsWith('lamps:'))snapshot(JSON.parse(s.slice(6)));
      else if(s.startsWith('message:'))report(s.slice(8));
      else if(s.startsWith('update:'))report('Firmware · '+s.slice(7));
    }catch{later()}
  };
  ws.onclose=()=>{setOnline(false);later()};
  ws.onerror=()=>ws?.close();
}
async function start(){
  const mine=++serial;
  clearTimeout(retry);
  try{
    paint();
    const policy=await request('/api/auth/info',undefined,false,false);
    if(mine!==serial)return;
    auth=policy;
    if(auth.enabled && !auth.authenticated){
      const key=token();
      if(key){
        try{await request('/login',{token:key},false,false);auth.authenticated=true}
        catch{token('')}
      }
      if(!auth.authenticated){disconnect();setOnline(false);openPage('login');return}
    }
    if(!auth.enabled)token('');
    if(route==='login')sheet.close();
    if(mine!==serial)return;
    await refresh();
    if(mine===serial)connect();
  }catch(e){setOnline(false);later()}
}
async function control(id){
  if(busy||!connected||!data)return;
  const l=data.lamps[id-1],action=l.state==='ON'?'off':'on';
  busy=true;$('power').disabled=$('art').disabled=true;
  haptic();$('art').classList.remove('pulse');void $('art').offsetWidth;$('art').classList.add('pulse');
  try{
    const result=await request('/api/lamps/control',{...fence(data),id,action},true);
    snapshot(result);bus?.postMessage('refresh');
  }catch(e){report(e.message);await refresh().catch(()=>setOnline(false))}
  finally{busy=false;$('power').disabled=$('art').disabled=$('edit').disabled=!connected}
}
async function buzzer(){
  if(!connected || !data)return;
  const result=await request('/api/buzzer',{enabled:!data.buzzer},true);
  data.buzzer=result.enabled;haptic();drawQuick();bus?.postMessage('refresh');
  if(route==='sound')openPage('sound');
}
function drawQuick(){
  const a=$('quick'),b=$('device');a.replaceChildren();b.replaceChildren();
  row(a,'bell','Buzzer','Switch sounds',buzzer,!!data?.buzzer).disabled=!connected;
  row(a,'paint','Appearance',cap(prefs.accent||'semantic')+' · '+cap(prefs.theme||'system'),()=>openPage('appearance'));
  row(b,'wifi','Network','Wi-Fi and access point',()=>openPage('network')).disabled=!connected;
  row(b,'terminal','Commands','Lamp and device controls',()=>openPage('commands')).disabled=!connected;
  row(b,'info','Info','System and connections',()=>openPage('info')).disabled=!connected;
}
const titles={settings:'Settings',lamp:'Lamp',appearance:'Appearance',info:'Info',network:'Network',wifi:'Client Wi-Fi',ap:'Access point',scan:'Wi-Fi scan',discover:'Network scan',connections:'Connections',commands:'Commands',sound:'Sound & touch',accounts:'Accounts',login:'Sign in',firmware:'Firmware',artwork:'Artwork',editAccount:'Account',more:'Lamps',services:'Services'};
const parent={wifi:'network',ap:'network',discover:'network',scan:'network',accounts:'settings',editAccount:'accounts',artwork:'info',lamp:'settings'};
let accountId=0,chosenSSID;
function menu(page,symbol,sub=''){row(content,symbol,titles[page],sub,()=>openPage(page))}
async function openPage(page){
  const here=++navId;
  route=page;
  $('heading').textContent=titles[page];
  $('back').hidden=page==='settings'||page==='login';$('error').hidden=true;$('close').hidden=page==='login';
  content.replaceChildren();sheet.scrollTop=0;
  if(!sheet.open)sheet.showModal();
  try{
    if(['info','network','wifi','ap','connections','services','firmware'].includes(page)){
      hint('Reading device…');
      settings=await request('/api/settings');if(navId!==here)return;content.replaceChildren();
    }
    if(page==='settings'){
      menu('appearance','paint');
      if(!connected){hint('Connect to the lamp for device settings.');return}
      if(data.lamps.length===1){selected=1;menu('lamp','lamp',data.lamps[0].name)}else menu('more','lamp');
      menu('sound','bell');menu('network','wifi');menu('services','tools');menu('connections','terminal');
      if(auth.available)menu('accounts','user');
      menu('commands','terminal');menu('firmware','power');menu('info','info');
      if(auth.enabled)button('Sign out',async()=>{await request('/logout',{});token('');bus?.postMessage('session');start()});
    }
    if(page==='more'){
      for(const l of data.lamps)row(content,'lamp',l.enabled?l.name:'Configure output '+l.id,'GPIO '+l.pin,()=>{selected=l.id;openPage('lamp')});
    }
    if(page==='lamp'){
      const l=data.lamps[selected-1],before=fence(data);
      const name=field('Name',l.name,'text',32);
      const pin=l.id===1?null:select('GPIO',{12:12,13:13,14:14},l.pin);
      const enabled=l.id===1?null:field('Enabled',l.enabled,'checkbox');
      const low=l.id===1?null:field('Active low',l.active_low,'checkbox');
      if(!pin){line('Relay','GPIO 5');line('Switch','GPIO 4');line('Buzzer','GPIO 15')}
      button('Save lamp',async()=>{
        if(!validName(name.value))throw Error('Choose a name up to 32 UTF-8 bytes.');
        if(!same(data,before))throw Error('Lamp changed. Reopen this page.');
        snapshot(await request('/api/lamps/config',{...before,id:l.id,name:name.value,pin:pin?+pin.value:5,enabled:enabled?enabled.checked:true,active_low:low?low.checked:false},true));
        sheet.close();bus?.postMessage('refresh');report('Lamp saved');
      },'primary');
    }
    if(page==='appearance'){
      const theme=select('Theme',{system:'System',light:'Light',dark:'Dark'},prefs.theme||'system');
      theme.onchange=()=>preference('theme',theme.value);
      group('Accent');const grid=node('div','','swatches');content.append(grid);
      for(const a of accents){
        const swatch=button(cap(a),()=>{
          preference('accent',a);
          for(const cell of grid.children)cell.setAttribute('aria-pressed',cell.dataset.accent===a);
        },'',grid);
        swatch.dataset.accent=a;swatch.setAttribute('aria-pressed',a===(prefs.accent||'semantic'));
      }
      group('Feedback');row(content,'tools','Haptics','On supported devices',()=>{preference('vibrate',prefs.vibrate===false);haptic();openPage(page)},prefs.vibrate!==false);
    }
    if(page==='sound'){
      row(content,'bell','Buzzer','Switch and web calls',buzzer,data.buzzer);
      row(content,'tools','Haptics','On supported devices',()=>{preference('vibrate',prefs.vibrate===false);haptic();openPage(page)},prefs.vibrate!==false);
      button('Play test sound',()=>request('/beep?count=1'));
    }
    if(page==='info'){
      line('Name',data.name);line('Model',data.model);line('Hostname',settings.hostname);
      line('Firmware',data.firmware);line('Uptime',Math.floor(settings.uptime/60)+' min');
      line('Free heap',settings.heap.toLocaleString()+' B');line('Signal',settings.rssi+' dBm');
      line('Address',settings.address);line('Gateway',settings.gateway);
      if('time_synced' in data)line('Clock sync',data.time_synced);
      if('mqtt_enabled' in data){line('MQTT',data.mqtt_enabled);if(data.mqtt_enabled)line('Broker',data.mqtt_connected?'Connected':'Offline')}
      menu('artwork','lamp');menu('firmware','tools');
    }
    if(page==='artwork')content.append(node('pre',art[data.lamps[0].state]));
    if(page==='network'){
      row(content,'wifi','Client Wi-Fi',settings.ssid||'Choose a network',()=>openPage('wifi'));
      row(content,'wifi','Access point',settings.ap_ssid||'Set up',()=>openPage('ap'));
      line('Client',!!(settings.mode&1));line('Access point',!!(settings.mode&2));line('DHCP',settings.dhcp);
      line('IP address',settings.address);line('Gateway',settings.gateway);line('AP clients',settings.ap_clients);
      menu('scan','wifi','Nearby wireless networks');menu('discover','wifi','Devices advertising UPnP');
      button('Reconnect',async()=>{await action('reconnect');sheet.close();report('Reconnecting…')});
    }
    if(page==='wifi'||page==='ap'){
      const ap=page==='ap';
      const host=field('Hostname',settings.hostname,'text',24);
      const mode=select('Wi-Fi mode',{1:'Client',2:'Access point',3:'Client + access point'},settings.mode);
      const ssid=field('SSID',ap?settings.ap_ssid:(chosenSSID??settings.ssid),'text',32);
      chosenSSID=undefined;
      const password=field('Password','','password');password.placeholder='Leave blank to keep current';
      const clear=field('Remove saved password',false,'checkbox');
      if(!ap)button('Scan Wi-Fi',()=>openPage('scan'));
      else line('Access point address',settings.ap_address);
      hint('Applying changes reconnects the lamp. Failed client connections revert after 35 seconds.');
      button('Apply network',async()=>{
        if(!confirm('Reconnect with these settings?'))return;
        await request('/api/network',{hostname:host.value,mode:mode.value,ssid:ap?settings.ssid:ssid.value,ap_ssid:ap?ssid.value:settings.ap_ssid,
          password:ap?'':password.value,ap_password:ap?password.value:'',forget_sta:!ap&&clear.checked?1:0,forget_ap:ap&&clear.checked?1:0});
        sheet.close();report('Connecting at '+host.value+'.local');
      },'primary');
    }
    if(page==='scan'||page==='discover'){
      const lan=page==='discover',path='/api/network/'+page;
      hint('Scanning…');let d=await request(path,{});
      for(let i=0;i<16 && d.running && here===navId;i++){await new Promise(r=>setTimeout(r,750));if(here!==navId)return;d=await request(path)}
      if(here!==navId)return;content.replaceChildren();
      for(const n of d.items){
        if(lan)line(n.address,n.name||'UPnP device');
        else row(content,'wifi',n.name||'Hidden network',n.rssi+' dBm · Channel '+n.channel,()=>{chosenSSID=n.name;openPage('wifi')});
      }
      if(!d.items.length)hint(d.failed||d.running?'Scan unavailable. Try again.':'No devices found.');
      button('Scan again',()=>openPage(page));
    }
    if(page==='services'){
      row(content,'terminal','Telnet','Two sessions · port 23',async()=>{await action('telnet',+!settings.telnet);openPage(page)},settings.telnet);
      if('mqtt_enabled' in data)row(content,'wifi','MQTT','Broker connection',async()=>{await action('mqtt',+!data.mqtt_enabled);await refresh();openPage(page)},data.mqtt_enabled);
      menu('connections','user','Sessions and clients');
    }
    if(page==='connections'){
      line('WebSockets',settings.websockets);line('Telnet sessions',settings.terminals.length);
      for(const t of settings.terminals)row(content,'terminal',t.address,t.idle+' s idle · Disconnect',async()=>{await action('disconnect',t.id);openPage(page)});
      if(auth.enabled)menu('accounts','user','Users and sessions');
      button('Refresh',()=>openPage(page));
    }
    if(page==='commands'){
      hint('Run a device command. Changes take effect immediately.');
      const input=field('Command','','text',64);input.placeholder='get Lamp';
      const result=node('pre','Ready');
      const run=async()=>{
        const cmd=input.value.trim().toLowerCase();
        if(['set lamp on','set lamp off','lamp 1 toggle'].includes(cmd)){
          await request('/lamp/'+cmd.split(' ').pop(),{});await refresh();result.textContent=data.lamps[0].state;
        }else if(['buzzer on','buzzer off'].includes(cmd)){
          const value=await request('/api/buzzer',{enabled:cmd==='buzzer on'},true);result.textContent=value.enabled?'On':'Off';await refresh();
        }else if(/^beep ([1-9]|10)$/.test(cmd)){await request('/beep?count='+cmd.slice(5));result.textContent='Sent'}
        else if(['get lamp','get hostname','lamps','status','buzzer','get firmware_hash','get uptime','get station_ssid','get ap_ssid'].includes(cmd)){
          await refresh();const s=await request('/api/settings');
          result.textContent=({'get lamp':data.lamps[0].state,'get hostname':s.hostname,'lamps':data.lamps.filter(l=>l.enabled).map(l=>l.name+' · '+l.state).join('\n'),
            status:s.hostname+' · '+s.address+' · '+s.rssi+' dBm',buzzer:data.buzzer?'On':'Off','get firmware_hash':s.hash,'get uptime':s.uptime+' s','get station_ssid':s.ssid,'get ap_ssid':s.ap_ssid})[cmd];
        }else throw Error('Choose a command below.');
      };
      const go=button('Run',run,'primary');input.onkeydown=e=>{if(e.key==='Enter')go.click()};content.append(result);
      const list=select('Available commands',Object.fromEntries(['get Lamp','set Lamp ON','set Lamp OFF','lamp 1 toggle','lamps','status','get Hostname','get Uptime','get Firmware_Hash','get Station_SSID','get AP_SSID','buzzer','buzzer on','buzzer off','beep 1'].map(x=>[x,x])),'get Lamp');
      list.onchange=()=>input.value=list.value;input.value=list.value;
      button('Save settings',async()=>{await action('save');result.textContent='Saved'});
      button('Restart lamp',async()=>{if(confirm('Restart the lamp?')){await action('restart');sheet.close()}},'secondary danger');
    }
    if(page==='firmware'){
      line('Revision',data.firmware);line('Sketch MD5',settings.hash);line('OTA space',settings.staging.toLocaleString()+' B');
      const a=node('a','Download sketch','secondary');a.href='/firmware/download';a.download='RayanLamp.bin';content.append(a);
      hint('Use the BoardController uploader to verify the image, available space and recovery before installing an update.');
    }
    if(page==='login'){
      const user=field('Username');user.autocomplete='username';
      const pass=field('Password','','password');pass.autocomplete='current-password';
      const login=button('Sign in',async()=>{
        const reply=await request('/login',{username:user.value,password:pass.value},false,false);
        token(reply.token||'');pass.value='';sheet.close();bus?.postMessage('session');start();
      },'primary');
      pass.onkeydown=e=>{if(e.key==='Enter')login.click()};user.focus();
    }
    if(page==='accounts'){
      const a=await request('/api/auth');if(here!==navId)return;
      if(!a.enabled){
        hint('Set up a username and password to require sign-in on this lamp.');
        button('Set up sign-in',()=>{accountId=0;openPage('editAccount')},'primary');
      }else{
        for(const user of a.users){
          const sub=user.static?'Static session':user.active?'Active session':'Signed out';
          if(a.owner){
            row(content,'user',user.username,sub,()=>{accountId=user.id;openPage('editAccount')});
            if(user.active)button('End session · '+user.username,async()=>{await account('revoke',user.id);openPage(page)});
          }else line(user.username,sub);
        }
        if(a.owner){
          const free=[1,2].find(i=>!a.users.some(u=>u.id===i));
          if(free)button('Add account',()=>{accountId=free;openPage('editAccount')});
          button('Turn off sign-in',async()=>{if(confirm('Remove all accounts and sessions?'))await account('disable',0)},'secondary danger');
        }
      }
    }
    if(page==='editAccount'){
      const user=field('Username','','text',32),pass=field('New password','','password');
      hint('Use 8–64 characters. Sessions are created at sign-in.');
      const mode=select('Session type',{dynamic:'Dynamic',static:'Static'},'dynamic');
      const key=field('Static token','','password');key.parentNode.hidden=true;mode.onchange=()=>key.parentNode.hidden=mode.value!=='static';
      button('Save account',async()=>{
        if(mode.value==='static' && key.value.length<16)throw Error('Enter a token of 16–64 characters.');
        await account('save',accountId,user.value,pass.value,mode.value==='static'?key.value:'');
      },'primary');
      if(accountId && auth.enabled)button('Remove account',async()=>{if(confirm('Remove this account?'))await account('remove',accountId)},'secondary danger');
    }
  }catch(e){if(navId===here)report(e.message)}
}
async function account(action,id,username='',password='',key=''){
  await request('/api/auth',{action,id,username,password,key});
  if(action!=='revoke'){token('');sheet.close();bus?.postMessage('session');start()}
}
function action(action,value=''){return request('/api/settings',{action,value})}
$('close').onclick=()=>sheet.close();
$('back').onclick=()=>openPage(route==='lamp' && data.lamps.length>1?'more':parent[route]||'settings');
sheet.onclose=()=>{if(sheet.open)return;route='';navId++;content.replaceChildren()};
sheet.oncancel=e=>{if(route==='login')e.preventDefault()};
for(const b of document.querySelectorAll('[data-page]'))b.onclick=()=>{selected=1;openPage(b.dataset.page)};
$('power').onclick=$('art').onclick=()=>control(1);
if(bus)bus.onmessage=e=>{
  if(e.data==='appearance'){paint();drawQuick()}
  if(e.data==='session')start();
  if(e.data==='refresh' && !connected)start();
};
addEventListener('storage',e=>{if(e.key===prefsKey){paint();drawQuick()}else if(e.key===sessionKey)start()});
addEventListener('online',start);
addEventListener('offline',()=>{disconnect();setOnline(false)});
addEventListener('pagehide',disconnect);
addEventListener('pageshow',e=>{if(e.persisted)start()});
document.addEventListener('visibilitychange',()=>{if(!document.hidden && !connected)start()});
colorScheme.addEventListener('change',paint);
if(isSecureContext && 'serviceWorker' in navigator)navigator.serviceWorker.register('/sw.js',{updateViaCache:'none'}).catch(()=>{});
paint();drawQuick();start();
