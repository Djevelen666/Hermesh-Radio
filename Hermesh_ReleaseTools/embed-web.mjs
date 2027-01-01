import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';

const root=resolve(dirname(fileURLToPath(import.meta.url)),'..');
const data=join(root,'BasicGateway','data');
const names=['index.html','style.css','app.js','qrcode.js'];
const app=readFileSync(join(data,'app.js'),'utf8');
const version=app.match(/const WEB_UI_VERSION\s*=\s*'([0-9]+\.[0-9]+\.[0-9]+)'/ )?.[1];
if(!version) throw new Error('WEB_UI_VERSION ontbreekt in app.js');

let header='#pragma once\n#include <Arduino.h>\n\n';
header+=`static constexpr char HM_WEB_BUNDLE_VERSION[]="${version}";\n`;
header+='struct HMWebAsset { const char* name; const uint8_t* bytes; size_t length; };\n\n';
const entries=[];
for(let i=0;i<names.length;i++) {
  const bytes=readFileSync(join(data,names[i]));
  if(!bytes.length) throw new Error(`${names[i]} is leeg`);
  const hex=Array.from(bytes,b=>`0x${b.toString(16).padStart(2,'0')}`);
  header+=`static const uint8_t hmWebData${i}[] PROGMEM = {\n`;
  for(let offset=0;offset<hex.length;offset+=24) header+=`  ${hex.slice(offset,offset+24).join(',')},\n`;
  header+='};\n';
  entries.push(`  {"/${names[i]}",hmWebData${i},sizeof(hmWebData${i})}`);
}
header+=`\nstatic const HMWebAsset hmWebAssets[] = {\n${entries.join(',\n')}\n};\n`;
writeFileSync(join(root,'BasicGateway','HM_WebAssets.h'),header);
console.log(`Webbundel ${version}: ${names.join(', ')}`);
