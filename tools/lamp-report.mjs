import { createHash } from 'node:crypto';
import { appendFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { readPackage } from './lamp-upload.mjs';

export function lampSummary(image) {
  const {raw, bytes, headroom} = image;
  if (image.mode !== 'lampcontroller') throw Error('Expected the standalone lamp image');
  const reserve = 8192;
  const remaining = headroom - reserve - bytes.length;
  const count = n => n.toLocaleString('en-US') + ' B';
  const sha = data => createHash('sha256').update(data).digest('hex');
  const percent = (100 * (1 - bytes.length / raw.length)).toFixed(1);
  return [
    '## 💡 BoardController · ESP8266 lampcontroller',
    '',
    '| Sketch | OTA gzip | Transfer saved | Staging | After 8 KiB reserve and OTA |',
    '|---:|---:|---:|---:|---:|',
    '| '+[count(raw.length), count(bytes.length), percent+'%', count(headroom), count(remaining)].join(' | ')+' |',
    '',
    remaining >= 0 ? '✅ The image fits a direct update with the configured reserve.' :
      '⚠️ This image requires a smaller intermediate build for the next update.',
    '',
    '<details><summary>Verified package · MD5 and SHA-256</summary>', '',
    '| File | MD5 | SHA-256 |', '|---|---|---|',
    '| Sketch | `'+image.raw_md5+'` | `'+sha(raw)+'` |',
    '| Gzip | `'+image.compressed_md5+'` | `'+sha(bytes)+'` |',
    '', '</details>', '',
    'The CI profile runs on the LAN. Verify board identity, recovery and live space before an upload.', ''
  ].join('\n');
}
if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const image = readPackage('build/lampcontroller/lampcontroller.ino.bin.gz');
  const report = lampSummary(image);
  console.log(report);
  if (process.env.GITHUB_STEP_SUMMARY) appendFileSync(process.env.GITHUB_STEP_SUMMARY, report+'\n');
  if (image.compressed_size + 8192 > image.headroom) throw Error('The CI LAN image no longer fits its own OTA slot');
}
