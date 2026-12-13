import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const root = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const psp = readFileSync(new URL('../public/psp/index.html', import.meta.url), 'utf8');
const script = readFileSync(new URL('../public/psp/psp.js', import.meta.url), 'utf8');

for (const html of [root, psp]) {
  assert.match(html, /\/psp\/psp\.css/);
  assert.match(html, /\/psp\/psp\.js/);
  assert.match(html, /id="content"/);
}
assert.match(script, /\/auth\/qr\/inspect/);
assert.match(script, /\/auth\/qr\/approve/);
assert.match(script, /\/auth\/qr\/status/);
assert.match(script, /Cache-Control','no-store/);
assert.match(script, /location\.pathname==='\/auth\/device'/);
assert.match(script, /150000/);
assert.doesNotMatch(script, /localStorage\.setItem\(['"](?:animori_)?(?:session|token)/i);
console.log('Static portal and QR flow smoke checks passed.');
