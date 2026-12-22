// Compiles every shader in assets/shaders as the web build would: rewritten to
// GLSL ES 3.00 the same way GLDevice does it (src/Nezumi/RHI/Backends/OpenGL/
// GLShaderSource.hpp), compiled by a real WebGL2 context in headless Chromium,
// and linked in the pairs the engine uses. Prints info logs; exits 1 on any
// failure.
//
//   node tools/check-web-shaders.mjs
//
// Needs `playwright` (npm i playwright) with a Chromium install.

import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const shaderDir = join(root, 'assets', 'shaders');
const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

// The rewrite, kept in step with to_glsl_es300(): the precision line is read
// out of the C++ header so the two can't drift apart.
const header = readFileSync(join(root, 'src/Nezumi/RHI/Backends/OpenGL/GLShaderSource.hpp'), 'utf8');
const block = header.match(/GLSL_ES_PRECISION =([\s\S]*?\\n";)/)[1];
const precision = [...block.matchAll(/"((?:[^"\\]|\\.)*)"/g)].map(m => m[1]).join('').replace(/\\n/g, '\n');

function rewrite(source) {
  return '#version 300 es\n' + precision + source.replace(/^#version 330[^\n]*/m, '');
}

const files = readdirSync(shaderDir).filter(f => f.endsWith('.glsl')).sort();
const shaders = Object.fromEntries(files.map(f => [f, rewrite(readFileSync(join(shaderDir, f), 'utf8'))]));

// Vertex/fragment pairs: same stem, plus the post-processing passes that all
// share post.vert.glsl.
const pairs = [];
for (const f of files) {
  if (!f.endsWith('.vert.glsl')) continue;
  const frag = f.replace('.vert.', '.frag.');
  if (shaders[frag]) pairs.push([f, frag]);
}
for (const f of files) if (f.startsWith('post-') && f.endsWith('.frag.glsl')) pairs.push(['post.vert.glsl', f]);

const browser = await chromium.launch({
  args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'],
});
const page = await browser.newPage();
const results = await page.evaluate(({ shaders, pairs }) => {
  const gl = document.createElement('canvas').getContext('webgl2');
  if (!gl) return { error: 'no WebGL2 context' };
  const out = { info: gl.getParameter(gl.VERSION) + ' | ' + gl.getParameter(gl.SHADING_LANGUAGE_VERSION), compile: [], link: [] };
  const compiled = {};
  for (const [name, src] of Object.entries(shaders)) {
    const s = gl.createShader(name.includes('.vert.') ? gl.VERTEX_SHADER : gl.FRAGMENT_SHADER);
    gl.shaderSource(s, src);
    gl.compileShader(s);
    const ok = gl.getShaderParameter(s, gl.COMPILE_STATUS);
    out.compile.push({ name, ok, log: gl.getShaderInfoLog(s) });
    if (ok) compiled[name] = s;
  }
  for (const [v, f] of pairs) {
    if (!compiled[v] || !compiled[f]) { out.link.push({ name: `${v} + ${f}`, ok: false, log: 'skipped: a stage failed to compile' }); continue; }
    const p = gl.createProgram();
    gl.attachShader(p, compiled[v]);
    gl.attachShader(p, compiled[f]);
    gl.linkProgram(p);
    out.link.push({ name: `${v} + ${f}`, ok: gl.getProgramParameter(p, gl.LINK_STATUS), log: gl.getProgramInfoLog(p) });
  }
  return out;
}, { shaders, pairs });
await browser.close();

if (results.error) { console.error(results.error); process.exit(1); }
console.log(results.info);
let failed = 0;
for (const r of [...results.compile.map(r => ({ ...r, kind: 'compile' })), ...results.link.map(r => ({ ...r, kind: 'link   ' }))]) {
  console.log(`${r.ok ? 'ok  ' : 'FAIL'} ${r.kind} ${r.name}${r.log ? '\n' + r.log.trim() : ''}`);
  if (!r.ok) failed++;
}
console.log(failed ? `${failed} failure(s)` : `all ${results.compile.length} shaders compile, ${results.link.length} pairs link`);
process.exit(failed ? 1 : 0);
