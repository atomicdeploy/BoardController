import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';
const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8');
const source=read('assets/themes/browser-appearance.js');
const migrate=vm.runInNewContext('('+source.slice(source.indexOf('function migrateBoardPreferences'),source.indexOf('try{migrateBoardPreferences'))+')');
function fixture(values){
  return Object.assign(Object.create({
    getItem(key){return this[key]??null;},
    setItem(key,value){this[key]=value;}
  }),values);
}
const old='prior-workspace:atomicdeploy.priorcontroller:';
const current='board-workspace:atomicdeploy.boardcontroller:';
const storage=fixture({
  [old+'red']:'{"draft":"red"}',[old+'blue']:'{"draft":"blue"}',
  [current+'red']:'{"draft":"new"}','prior-locale':'fa','prior-token':'private',
  'prior-workspace:atomicdeploy.othercontroller:unrelated':'{}'
});
migrate(storage);
assert.equal(storage[current+'red'],'{"draft":"new"}');
assert.equal(storage[current+'blue'],storage[old+'blue']);
assert.equal(storage['board-locale'],'fa');
assert.equal(storage['board-token'],undefined);
assert.equal(storage[current+'unrelated'],undefined);
const migrated=JSON.stringify(storage);
migrate(storage);
assert.equal(JSON.stringify(storage),migrated);
const ambiguous=fixture({[old+'red']:'{}','other-workspace:atomicdeploy.othercontroller:red':'{}'});
migrate(ambiguous);
assert.equal(ambiguous[current+'red'],undefined);
const release=JSON.parse(read('interfaces/client-release.json'));
assert.equal(release.product,'BoardController');
assert.equal(JSON.parse(read('web/manifest.webmanifest')).name,release.product);
assert.equal(JSON.parse(read('.github/repository-settings.json')).repository,'atomicdeploy/'+release.product);
assert(read('desktop/src/application_identity.rs').includes('"'+release.product+'"'));
assert(read('mobile/android/app/src/main/AndroidManifest.xml').includes('android:label="'+release.product+'"'));
assert(read('desktop/Cargo.toml').includes('name = "'+release.product.toLowerCase()+'"'));
console.log('Controller product names agree. Existing drafts, new settings and private key boundaries are preserved.');
