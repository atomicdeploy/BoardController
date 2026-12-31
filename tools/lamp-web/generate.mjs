import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { portableGzip } from '../portable-gzip.mjs';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { resolve } from 'node:path';

const here = path => new URL(path, import.meta.url);
const read = path => readFileSync(here(path), 'utf8').replace(/\r\n/g, '\n');
const output = here('../../firmware/lampcontroller/LampWeb.h');
export const limit = 12 * 1024;

export function art(state) {
  const src = read('../../firmware/lampcontroller/LocalLib/AsyncWebServer.h');
  const start = 'const char ' + state + '_index_content[] PROGMEM = R"rawliteral(';
  const text = src.split(start)[1]?.split(')rawliteral"')[0];
  if (!text || !/^[\u2800-\u28ff\s]+$/.test(text)) throw Error('Missing lamp artwork');
  return text;
}

export function page() {
  const icon = read('../../assets/branding/app-icon.svg').trim();
  const colors = JSON.parse(read('../../assets/themes/palettes.json')).studio;
  const css = theme => Object.entries(colors[theme]).map(([k,v]) => '--' + k + ':' + v).join(';');
  return read('index.html')
    .replaceAll('BOARD_ICON', 'data:image/svg+xml,' + encodeURIComponent(icon))
    .replace('STUDIO_DARK', css('dark')).replace('STUDIO_LIGHT', css('light'))
    .replace('LAMP_ON', JSON.stringify(art('on').trim()))
    .replace('LAMP_OFF', JSON.stringify(art('off').trim()));
}

export function policy(html) {
  const digest = s => "'sha256-" + createHash('sha256').update(s).digest('base64') + "'";
  const scripts = [...html.matchAll(/<script>([\s\S]+?)<\/script>/g)].map(m => digest(m[1]));
  const style = digest(html.match(/<style>([\s\S]+?)<\/style>/)[1]);
  return "default-src 'none'; script-src " + scripts.join(' ') + "; style-src " + style +
    "; img-src data:; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'none'";
}

export function unpack(header = readFileSync(output,'utf8')) {
  const hex = header.match(/payload\[\] PROGMEM = \{([^}]*)\}/)?.[1];
  if (!hex) throw Error('Missing flash resource');
  return Buffer.from(hex.replaceAll(/\s/g, '').split(',').map(Number));
}

function header(bytes, html) {
  if (bytes.length > limit) throw Error('Lamp web UI exceeds 12 KiB gzip');
  const lines = [];
  for (let i=0; i<bytes.length; i+=20)
    lines.push('    ' + [...bytes.subarray(i,i+20)].map(b=>'0x'+b.toString(16).padStart(2,'0')).join(','));
  return read('serve.h.in').replace('PAGE_BYTES', lines.join(',\n')).replace('PAGE_CSP', policy(html));
}

export function generate(check=false) {
  const html = page();
  const old = existsSync(output) ? readFileSync(output,'utf8').replace(/\r\n/g,'\n') : '';
  const bytes = portableGzip(Buffer.from(html));
  const next = header(bytes,html);
  if (next !== old) {
    if (check) throw Error('Regenerate LampWeb.h with node tools/lamp-web/generate.mjs');
    writeFileSync(output,next);
  }
  return bytes.length;
}

if (process.argv[1] && resolve(process.argv[1])===fileURLToPath(import.meta.url))
  console.log('Lamp web UI · '+generate(process.argv.includes('--check'))+' bytes gzip');
