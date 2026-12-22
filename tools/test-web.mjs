#!/usr/bin/env node
// =============================================================================
// tools/test-web.mjs
//
// Smoke test for the web build: loads every example in headless Chromium,
// drives it with synthetic input and fails on anything that looks wrong:
// page errors, console errors, WebGL warnings, engine "Fatal"/"Aborted" lines,
// blank screenshots, a stalled frame loop, a canvas that does not follow a
// window resize, or an engine that was destroyed behind the page's back.
//
// Usage: node tools/test-web.mjs [options] [example ...]
//
//   --dir <path>      Folder with the build (default: .build/web-release/examples/bin)
//   --preset <name>   Label used in screenshot names (default: from --dir, else web)
//   --shots <path>    Screenshot folder (default: .build/web-shots)
//   --dpr <n>         Device pixel ratio for the main pass (default: 1)
//   --hidpi           Also run each example once at deviceScaleFactor 2
//   --port <n>        Port of the built-in static server (default: 8099)
//   --url <url>       Test an already running server instead of starting one
//   --page <file>     Page to load for each example (default: <name>.html)
//   --swiftshader     Force the software WebGL2 flags
//
// Needs `npm i playwright` (or a global install) and a Chromium it can launch.
// =============================================================================

import { createRequire } from 'node:module';
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const ALL = ['00-hello-world', '01-renderer', '06-ui', '07-lighting', '08-sprite-sheet', '09-particles'];

// -----------------------------------------------------------------------------
// Options
// -----------------------------------------------------------------------------

const opt = {
    dir: path.join(ROOT, '.build/web-release/examples/bin'),
    preset: null,
    shots: path.join(ROOT, '.build/web-shots'),
    dpr: 1, hidpi: false, port: 8099, url: null, page: null, swiftshader: false,
    names: [],
};
for (let i = 2; i < process.argv.length; i++) {
    const a = process.argv[i];
    if      (a === '--dir')         opt.dir = path.resolve(process.argv[++i]);
    else if (a === '--preset')      opt.preset = process.argv[++i];
    else if (a === '--shots')       opt.shots = path.resolve(process.argv[++i]);
    else if (a === '--dpr')         opt.dpr = +process.argv[++i];
    else if (a === '--hidpi')       opt.hidpi = true;
    else if (a === '--port')        opt.port = +process.argv[++i];
    else if (a === '--url')         opt.url = process.argv[++i];
    else if (a === '--page')        opt.page = process.argv[++i];
    else if (a === '--swiftshader') opt.swiftshader = true;
    else if (a.startsWith('--'))    { console.error('unknown option ' + a); process.exit(2); }
    else opt.names.push(a);
}
if (!opt.preset) {
    const m = /web-(debug|release)/.exec(opt.dir);
    opt.preset = m ? 'web-' + m[1] : 'web';
}
const names = opt.names.length ? opt.names : ALL;
fs.mkdirSync(opt.shots, { recursive: true });

// -----------------------------------------------------------------------------
// Static server (right MIME types, no caching)
// -----------------------------------------------------------------------------

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm',
               '.png': 'image/png', '.data': 'application/octet-stream' };
function serve() {
    const server = http.createServer((req, res) => {
        const p = path.join(opt.dir, decodeURIComponent(req.url.split('?')[0]));
        if (!p.startsWith(opt.dir) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) {
            res.writeHead(404); res.end('not found'); return;
        }
        res.writeHead(200, { 'Content-Type': MIME[path.extname(p)] || 'application/octet-stream',
                             'Cache-Control': 'no-store' });
        fs.createReadStream(p).pipe(res);
    });
    return new Promise(r => server.listen(opt.port, '127.0.0.1', () => r(server)));
}

// -----------------------------------------------------------------------------
// Page instrumentation: counts requestAnimationFrame callbacks and GL draw
// calls (the engine issues at least one draw per frame), and polls getError.
// -----------------------------------------------------------------------------

const INIT = () => {
    window.__t = { raf: 0, draws: 0, clears: 0, glErrors: [] };
    const raf = window.requestAnimationFrame.bind(window);
    window.requestAnimationFrame = cb => raf(t => { window.__t.raf++; cb(t); });
    const proto = window.WebGL2RenderingContext && WebGL2RenderingContext.prototype;
    if (proto) {
        for (const f of ['drawArrays', 'drawElements', 'drawArraysInstanced', 'drawElementsInstanced', 'drawRangeElements']) {
            const o = proto[f];
            proto[f] = function (...a) { window.__t.draws++; return o.apply(this, a); };
        }
        for (const f of ['clear', 'clearBufferfv', 'clearBufferiv', 'clearBufferuiv', 'clearBufferfi']) {
            const o = proto[f];
            proto[f] = function (...a) { window.__t.clears++; return o.apply(this, a); };
        }
    }
};

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

const sleep = ms => new Promise(r => setTimeout(r, ms));

// Decodes a PNG screenshot in the page and returns colour statistics.
async function analyse(page, buf) {
    return page.evaluate(async b64 => {
        const img = new Image();
        img.src = 'data:image/png;base64,' + b64;
        await img.decode();
        const c = document.createElement('canvas');
        c.width = img.width; c.height = img.height;
        const g = c.getContext('2d', { willReadFrequently: true });
        g.drawImage(img, 0, 0);
        const d = g.getImageData(0, 0, c.width, c.height).data;
        const seen = new Map();
        let sum = 0;
        for (let i = 0; i < d.length; i += 4) {
            const k = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
            seen.set(k, (seen.get(k) || 0) + 1);
            sum += d[i] + d[i + 1] + d[i + 2];
        }
        let top = 0;
        for (const v of seen.values()) top = Math.max(top, v);
        return { w: c.width, h: c.height, colors: seen.size,
                 dominant: top / (d.length / 4), mean: sum / (d.length / 4 * 3) };
    }, buf.toString('base64'));
}

const BAD_LOG = /fatal|aborted|\berror\b|exception|failed|assert/i;

// -----------------------------------------------------------------------------
// One example, one device pixel ratio
// -----------------------------------------------------------------------------

async function runOne(browser, base, name, dpr, main) {
    const problems = [];
    const fail = m => { problems.push(m); };
    const logs = [];
    const ctx = await browser.newContext({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: dpr });
    const page = await ctx.newPage();
    await page.addInitScript(INIT);
    const t0 = Date.now();

    page.on('pageerror', e => fail('page error: ' + e.message));
    // Missing files (favicon, .data, ...) must not go unnoticed
    page.on('response', r => { if (r.status() >= 400) fail(`HTTP ${r.status()}: ${r.url()}`); });
    page.on('requestfailed', r => fail(`request failed: ${r.url()} ${r.failure()?.errorText}`));
    page.on('console', m => {
        const t = m.type(), text = m.text();
        logs.push(`[${t}] ${text}`);
        if (t === 'error') fail('console error: ' + text);
        // ANGLE's "GL Driver Message ... Performance" notes (GPU stall due to
        // ReadPixels) come from the screenshot readbacks of this test itself
        else if (t === 'warning' && /performance/i.test(text) && /GL Driver Message/.test(text)) {}
        else if (t === 'warning' && /webgl|gl_invalid|gl error|glerror|GL Driver Message/i.test(text)) fail('WebGL warning: ' + text);
        else if (BAD_LOG.test(text)) fail('suspicious log: ' + text);
    });

    const url = `${base}/${opt.page || name + '.html'}`;
    await page.goto(url);

    // Loading overlay hides, first frame
    try {
        await page.waitForFunction(() => document.getElementById('loading').hidden && window.__t.draws + window.__t.clears > 0,
                                   null, { timeout: 60000 });
    } catch { fail('loading overlay never hid / no GL draw/clear within 60s'); }
    const firstFrame = Date.now() - t0;

    await sleep(3000);
    const tag = `${opt.preset}-${name}` + (dpr !== 1 ? `-dpr${dpr}` : '');
    const shot = await page.screenshot({ path: path.join(opt.shots, `${tag}.png`) });
    const st = await analyse(page, shot);
    // Frames must keep coming
    const a = await page.evaluate(() => ({ ...window.__t, glErrors: undefined }));
    await sleep(1000);
    const b = await page.evaluate(() => ({ ...window.__t, glErrors: undefined }));
    if (!(b.raf > a.raf)) fail('requestAnimationFrame counter stalled');
    if (!(b.draws + b.clears > a.draws + a.clears)) fail(`GL draws/clears stalled (${a.draws}/${a.clears} -> ${b.draws}/${b.clears})`);

    const cv = () => page.evaluate(() => {
        const c = document.getElementById('canvas');
        return { w: c.width, h: c.height, cw: c.clientWidth, ch: c.clientHeight, dpr: devicePixelRatio,
                 focused: document.activeElement === c, focusShown: !document.getElementById('focus').hidden };
    });
    const c0 = await cv();
    if (c0.w !== 1280 * dpr || c0.h !== 720 * dpr) fail(`canvas ${c0.w}x${c0.h}, expected ${1280 * dpr}x${720 * dpr}`);
    if (!main?.clearOnly) {
        if (st.colors < 4) fail(`screenshot nearly uniform (${st.colors} colors)`);
        if (st.mean < 1) fail('screenshot is black');
    }

    // Input: click to focus, then mouse, wheel, keys
    const before = await page.screenshot();
    await page.mouse.move(640, 360);
    await page.mouse.click(640, 360);
    await sleep(200);
    const c1 = await cv();
    if (!c1.focused) fail('canvas not focused after click');
    if (c1.focusShown) fail('"click to focus" overlay still shown after click');
    for (const [x, y] of [[300, 200], [900, 500], [640, 360]]) { await page.mouse.move(x, y); await sleep(50); }
    await page.mouse.move(500, 300);
    await page.mouse.down({ button: 'middle' });
    await page.mouse.move(560, 340, { steps: 5 });
    await page.mouse.up({ button: 'middle' });
    await page.mouse.move(400, 300);
    await page.mouse.down();
    await page.mouse.move(520, 380, { steps: 8 });
    await page.mouse.up();
    await page.mouse.wheel(0, -300);
    await sleep(100);
    await page.mouse.wheel(0, 300);
    for (const k of ['d', 'a', 'w', 's', 'ArrowRight', 'ArrowUp', 'Space', 'Shift+a']) {
        await page.keyboard.press(k);
        await sleep(40);
    }
    await page.keyboard.down('d'); await sleep(400); await page.keyboard.up('d');
    await page.keyboard.down('ArrowDown'); await sleep(400); await page.keyboard.up('ArrowDown');
    if (main) await main.input?.(page, sleep);
    await sleep(500);
    const after = await page.screenshot({ path: path.join(opt.shots, `${tag}-input.png`) });
    const changed = !before.equals(after);
    if (main?.mustRespond && !changed) fail('screen did not change in response to input');

    // Resize: the drawing buffer follows the CSS size
    await page.setViewportSize({ width: 800, height: 600 });
    await sleep(1000);
    const c2 = await cv();
    if (c2.w !== 800 * dpr || c2.h !== 600 * dpr) fail(`after resize canvas ${c2.w}x${c2.h}, expected ${800 * dpr}x${600 * dpr}`);
    const resized = await page.screenshot({ path: path.join(opt.shots, `${tag}-800x600.png`) });
    const st2 = await analyse(page, resized);
    if (!main?.clearOnly && st2.colors < 4) fail('screenshot after resize nearly uniform');
    await page.setViewportSize({ width: 1280, height: 720 });
    await sleep(500);
    const c3 = await cv();
    if (c3.w !== 1280 * dpr || c3.h !== 720 * dpr) fail(`after restore canvas ${c3.w}x${c3.h}`);

    const e = await page.evaluate(() => ({ ...window.__t, glErrors: undefined }));
    if (!(e.raf > b.raf && e.draws + e.clears > b.draws + b.clears)) fail('frames stopped after input/resize');

    // Engine lifetime: nothing may have been destroyed or shut down
    const shutdown = logs.filter(l => /destroy|shutdown|goodbye|game exited|ran \d+ (ticks|draws)/i.test(l));
    if (shutdown.length) fail('engine shut down: ' + shutdown.join(' | '));

    const title = await page.title();
    if (/^(Game Window|Window)$/.test(title)) fail(`page title is the engine default: "${title}"`);

    const errOverlay = await page.evaluate(() => !document.getElementById('error').hidden);
    if (errOverlay) fail('error overlay is visible');

    const warnings = logs.filter(l => l.startsWith('[warning]'));
    await ctx.close();
    return { name, dpr, problems, firstFrame, colors: st.colors, dominant: st.dominant, canvas: `${c0.w}x${c0.h}`,
             resized: `${c2.w}x${c2.h}`, draws: e.draws, clears: e.clears, raf: e.raf, changed, warnings, logs };
}

// Per-example input that the generic pass does not cover
const SPECIAL = {
    // Draws nothing but the (black) clear color
    '00-hello-world': { clearOnly: true },
    '06-ui': { mustRespond: true,
        input: async (page, sleep) => {
            // Sweep clicks over the panels so some widget reacts
            for (const [x, y] of [[200, 100], [200, 160], [260, 220], [640, 200], [1000, 150], [1000, 400]]) {
                await page.mouse.move(x, y); await sleep(60);
                await page.mouse.click(x, y); await sleep(100);
            }
        } },
};

// -----------------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------------

const server = opt.url ? null : await serve();
const base = opt.url ? opt.url.replace(/\/$/, '') : `http://127.0.0.1:${opt.port}`;
const SW = ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'];

async function launch() {
    if (!opt.swiftshader) {
        const b = await chromium.launch();
        const p = await b.newPage();
        const ok = await p.evaluate(() => !!document.createElement('canvas').getContext('webgl2'));
        await p.close();
        if (ok) return b;
        await b.close();
        console.log('plain chromium has no WebGL2, using SwiftShader flags');
    }
    return chromium.launch({ args: SW });
}

const browser = await launch();
const results = [];
for (const name of names) {
    for (const dpr of (opt.hidpi && opt.dpr !== 2 ? [opt.dpr, 2] : [opt.dpr])) {
        let r;
        try { r = await runOne(browser, base, name, dpr, SPECIAL[name]); }
        catch (e) { r = { name, dpr, problems: ['test crashed: ' + e.message], warnings: [], logs: [] }; }
        results.push(r);
        console.log(`${r.problems.length ? 'FAIL' : 'PASS'}  ${opt.preset}  ${name}  dpr=${dpr}` +
            (r.canvas ? `  first-frame=${r.firstFrame}ms colors=${r.colors} canvas=${r.canvas} resized=${r.resized} draws=${r.draws} clears=${r.clears} input-changed=${r.changed}` : ''));
        for (const p of r.problems) console.log('      - ' + p);
        for (const w of r.warnings) console.log('      (warning) ' + w);
        if (r.problems.length && process.env.NEZUMI_TEST_VERBOSE) console.log(r.logs.map(l => '      | ' + l).join('\n'));
    }
}
await browser.close();
server?.close();
const failed = results.filter(r => r.problems.length).length;
console.log(`\n${results.length - failed}/${results.length} passed`);
process.exit(failed ? 1 : 0);
