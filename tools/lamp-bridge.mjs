import {readPackage} from './lamp-upload.mjs';
const [file,space,length]=process.argv.slice(2);
const bridge=readPackage(file);
if(bridge.mode!=='lampcontroller'||!(bridge.compressed_size+8192<=Number(space))||
  !(bridge.headroom>=Number(length)+8192))throw Error('Two-step image would not fit in both directions');
console.warn('Two-step OTA required. Retain the LAN-only image and manifest for the return update.');
