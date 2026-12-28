import { createHash, createPrivateKey, createPublicKey, sign, verify } from 'node:crypto';
import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { basename, join } from 'node:path';

// Usage: HERMESH_UPDATE_SIGNING_KEY=private.pem node package-update.mjs 0.1.14 BasicGateway.ino.bin output-dir
const [version, firmwarePath, outputDir] = process.argv.slice(2);
if (!/^\d+\.\d+\.\d+$/.test(version || '') || !firmwarePath || !outputDir) {
  throw new Error('Gebruik: node package-update.mjs <versie> <BasicGateway.ino.bin> <uitvoermap>');
}
const signingKeyPath = process.env.HERMESH_UPDATE_SIGNING_KEY;
if (!signingKeyPath) throw new Error('HERMESH_UPDATE_SIGNING_KEY ontbreekt');
const firmware = readFileSync(firmwarePath);
if (!firmware.length || firmware.length > 0x300000) throw new Error('Firmware past niet in de OTA-partitie');
// Een publieke release mag nooit een complete ingebedde PEM-privesleutel bevatten.
for (const match of firmware.toString('latin1').matchAll(/-----BEGIN (?:EC |RSA )?PRIVATE KEY-----[\s\S]*?-----END (?:EC |RSA )?PRIVATE KEY-----/g)) {
  try { createPrivateKey(match[0]); throw new Error('Firmware bevat een privesleutel'); }
  catch (error) { if (error.message === 'Firmware bevat een privesleutel') throw error; }
}
const key = createPrivateKey(readFileSync(signingKeyPath));
const filename = `Hermesh-Gateway-v${version}.bin`;
const manifest = {
  schema: 1,
  hardware: 'esp32s3-16mb',
  gatewayVersion: version,
  firmwareUrl: `https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/firmware/${filename}`,
  firmwareSize: firmware.length,
  firmwareSha256: createHash('sha256').update(firmware).digest('hex')
};
const body = Buffer.from(JSON.stringify(manifest) + '\n');
const signature = sign('sha256', body, key);
if (!verify('sha256', body, createPublicKey(key), signature)) throw new Error('Ondertekening ongeldig');
mkdirSync(outputDir, { recursive: true });
copyFileSync(firmwarePath, join(outputDir, filename));
writeFileSync(join(outputDir, 'stable.json'), body);
writeFileSync(join(outputDir, 'stable.sig'), signature.toString('hex') + '\n');
console.log(`Release v${version}: ${basename(firmwarePath)} -> ${filename}, ${firmware.length} bytes; manifest ondertekend`);
