import {sanitizeText} from './script-console.mjs';

// A single transient line during transfer, permanent milestones for non-terminals.
export function lampConsole(out=process.stdout,env=process.env) {
  const tty=!!out.isTTY && env.NO_COLOR===undefined && env.TERM!=='dumb';
  const columns=()=>Math.min(96,Math.max(28,(out.columns||80)-1));
  const style=(n,text)=>tty?'\x1b['+n+'m'+text+'\x1b[0m':text;
  let active=false,seen=-1;
  function clear(){if(active){out.write('\r\x1b[2K');active=false;}}
  function step(label,text='',tone='96'){
    clear();
    const clean=s=>sanitizeText(s).replace(/[\n\r\t]/g,' ');
    out.write(style('1;'+tone,clean(label).padEnd(11))+' '+clean(text)+'\n');
  }
  function progress(n) {
    if(!Number.isInteger(n)||n<0||n>100||n<=seen)return;
    const previous=seen;seen=n;
    if(!tty){
      if(previous<0||n===100||Math.floor(previous/10)!==Math.floor(n/10))step('Flash',n+'%');
      return;
    }
    const width=columns()-22,filled=Math.floor(n*width/100);
    out.write('\r\x1b[2K'+style('1;96','  FLASH  ')+style('92','#'.repeat(filled))+
      style('90','-'.repeat(width-filled))+'  '+style('1;97',String(n).padStart(3)+'%'));
    active=true;
  }
  return {step,progress,clear,begin:()=>step('RAYAN LAMP','BoardController   /   ESP8266   /   OTA','95')};
}
export function flashEvent(view,payload) {
  const match=/^update:(\d{1,3})%$/.exec(payload);
  if(match)view.progress(Number(match[1]));
  else if(payload==='update:start')view.step('Writing','Device accepted the image stream');
  else if(payload==='update:end')view.step('Finalized','Device finished writing');
  else if(payload==='rebooting')view.step('Restart','Waiting for the new application','93');
  else if(/^update:error,\d{1,3}$/.test(payload))view.step('Device',payload,'91');
}
