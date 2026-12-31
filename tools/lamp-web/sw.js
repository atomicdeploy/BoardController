const prefix='rayan-lamp-', cache=prefix+'LAMP_DIGEST';
const assets=['/offline','/manifest.webmanifest','/favicon.svg','/icon-192.png','/icon-512.png'];
self.addEventListener('install',event=>event.waitUntil((async()=>{
  const store=await caches.open(cache);
  for(const path of assets)await store.add(new Request(path,{credentials:'omit',cache:'reload'}));
  await self.skipWaiting();
})()));
self.addEventListener('activate',event=>event.waitUntil((async()=>{
  for(const name of await caches.keys())if(name.startsWith(prefix) && name!==cache)await caches.delete(name);
  await self.clients.claim();
})()));
self.addEventListener('fetch',event=>{
  const r=event.request,u=new URL(r.url);
  if(r.method!=='GET'||u.origin!==location.origin||r.headers.has('Authorization'))return;
  if(r.mode==='navigate' && u.pathname==='/'){
    event.respondWith(fetch(r).catch(()=>caches.open(cache).then(store=>store.match('/offline'))));
  }else if(assets.includes(u.pathname) && !u.search){
    event.respondWith(caches.open(cache).then(async store=>await store.match(r)||fetch(r)));
  }
});
