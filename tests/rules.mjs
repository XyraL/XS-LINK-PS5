// The server settings and the admins through the real window, with players on this PC only. Like app.mjs:
// PLAYWRIGHT=<a package.json next to it> LINK_PLAYER=<build/example in WSL> node tests/rules.mjs <LINK.exe> <LINK.elf> <folder for pictures>
import { spawn } from 'node:child_process'; import fs from 'node:fs'; import net from 'node:net'; import os from 'node:os'; import path from 'node:path'; import { createRequire } from 'node:module';
const { chromium } = createRequire(process.env.PLAYWRIGHT)('playwright'), [exe, , pics] = process.argv.slice(2);
const free = () => new Promise(ok => { const s = net.createServer().listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)); }); });
const [port, debug] = [await free(), await free()], home = fs.mkdtempSync(path.join(os.tmpdir(), 'link-rules-')); fs.mkdirSync(pics, { recursive: true });
const sleep = ms => new Promise(r => setTimeout(r, ms)), until = async (f, ms = 8000) => { for (const end = Date.now() + ms; Date.now() < end; await sleep(40)) { const r = await f(); if (r) return r; } return null; };
let bad = 0, checks = 0; const ok = (x, what) => { checks++; if (!x) { bad++; console.log('FAILED', what); } };
const started = [], player = name => { const p = spawn('wsl', ['-d', 'Ubuntu-24.04', '--', process.env.LINK_PLAYER, `127.0.0.1:${port}`, name], { env: { ...process.env, MSYS_NO_PATHCONV: '1' } }); p.out = ''; p.stdout.on('data', d => p.out += d); started.push(p); return p; };
const open = () => spawn(exe, [], { env: { ...process.env, LINK_HOME: home, LINK_DEBUG: String(debug), LINK_PORT: String(port), LINK_FIREWALL: 'open' } });
const kept = () => JSON.parse(fs.readFileSync(path.join(home, 'settings.json'), 'utf8'));
let app = open(), b; const errs = [];
try {
  b = await until(() => chromium.connectOverCDP(`http://127.0.0.1:${debug}`).catch(() => null), 15000); const page = b.contexts()[0].pages()[0]; page.on('pageerror', e => errs.push(e.message)); page.on('console', m => m.type() === 'error' && errs.push(m.text())); await page.waitForSelector('body.awake');
  const shot = n => page.screenshot({ path: path.join(pics, n + '.png') }), nav = n => page.click(`nav button:has-text("${n}")`), click = (t, in_ = 'main') => page.click(`${in_} button:has-text("${t}")`), see = (t, ms) => until(() => page.getByText(t).first().isVisible().catch(() => false), ms);
  const fits = async n => { const w = await page.evaluate(() => [...document.querySelectorAll('main, .panel, .btn, nav button, h1, h2, label, header, select')].filter(e => e.scrollWidth > e.clientWidth + 1).map(e => e.className + ' ' + e.textContent.slice(0, 40))); ok(!w.length, n + ' has something that does not fit: ' + w[0]); };
  const pair = t => page.locator(`label.pair:has-text("${t}") > *`), flip = t => page.locator(`label.t:has-text("${t}") input`), slide = (t, v) => page.locator(`label.num:has-text("${t}") input`).evaluate((e, x) => { e.value = x; e.dispatchEvent(new Event('input')); e.dispatchEvent(new Event('change')); }, v);
  // before the server runs
  await click('Server settings'); ok(await see('They count at once'), 'the button on the first page'); await fits('rules'); await shot('r1-usual');
  await page.fill('label:has-text("Password for admins") input', 'boss me'); await flip('No guns').check(); await slide('Everybody jumps', 6); ok(await see('6 m'), 'the slider says it');
  await pair('Weather').selectOption('10'); ok(await until(() => kept().rules.time === 1 && kept().rules.weather === 10), 'weather needs the time of the host: ' + JSON.stringify(kept().rules)); ok(await pair('Time').inputValue() === '1', 'and the page shows that');
  await pair('Clock').fill('21:45'); ok(await until(() => kept().rules.clock === 21 * 60 + 45), 'the clock: ' + kept().rules.clock);
  // while it runs
  await nav('Your server'); await click('Start the server'); ok(await see('Address of your server'), 'it starts'); const anna = player('Anna'); ok(await until(async () => await page.locator('.who').count() === 1), 'a player');
  await sleep(1800); ok(kept().rules.jump === 6 && kept().rules.guns === 1 && kept().rules.voice === undefined | kept().rules.voice === 40, 'the server has the same: ' + JSON.stringify(kept().rules));
  await nav('Server settings'); await pair('Cars').selectOption('2'); await sleep(2200); ok(await pair('Cars').inputValue() === '2' && kept().rules.cars === 2, 'a change while it runs stays'); await shot('r2-changed');
  await nav('Your server'); await click('More'); ok(await see('Make admin'), 'what I can do to one player'); await shot('r3-more'); await click('Make admin', 'dialog'); ok(await see('Admin, '), 'the row says it'); ok(await until(() => anna.out.includes('You are an admin now.')), 'and they know: ' + anna.out.slice(-200));
  await click('More'); await click('Silence', 'dialog'); ok(await see('silenced, '), 'silenced'); ok(await until(() => anna.out.includes('An admin has silenced you.')), 'they know that too'); await click('More'); ok(await page.locator('dialog').getByText('Take admin rights').isVisible(), 'the other way round'); await click('Let them talk again', 'dialog');
  ok(await until(async () => !(await page.locator('.who').textContent()).includes('silenced')), 'talks again'); await page.fill('.box form input', 'Race at nine'); await click('Announce'); ok(await see('On all screens: Race at nine'), 'announced'); await fits('the server'); await shot('r4-server');
  // ready-made ones
  await nav('Server settings'); await page.click('.top button:has-text("Roleplay")'); await sleep(200); ok(kept().rules.voice === 20 && kept().rules.names === 1 && kept().rules.jump === 0 && kept().rules.cars === 0, 'roleplay: ' + JSON.stringify(kept().rules)); await page.click('.top button:has-text("Fun")'); await sleep(200); ok(kept().rules.jump === 8 && kept().rules.names === 0, 'fun'); await shot('r5-fun');
  await sleep(1800); ok(kept().rules.jump === 8 && await pair('Cars').inputValue() === '2', 'and it stays'); await page.click('.top button:has-text("As usual")'); await sleep(200); ok(kept().rules.jump === 0 && kept().pvp === true, 'as usual');
  // the internet server
  await page.selectOption('.top select', 'vps'); ok(await see('Save its files again'), 'the other server'); await page.fill('label:has-text("Password for admins") input', 'far away'); await slide('Speed limit', 120); await flip('No police').check(); ok(kept().vpsRules.limit === 120 && kept().rules.limit === 0, 'has its own'); await fits('rules of the other one');
  await nav('Internet server'); ok(await page.locator('label:has-text("Password for admins") input').inputValue() === 'far away', 'the same field there'); await fits('net'); await click('Save the files'); ok(await see('Open the folder'), 'saved'); await shot('r6-net');
  const set = fs.readFileSync(path.join(home, 'out', 'link-server', 'settings'), 'utf8'); ok(set.includes('\nadmin=far away\n') && set.includes('\npolice=off\n') | set.includes('\npolice=1\n') && set.includes('\nlimit=120\n') && !set.includes('jump='), 'the file: ' + set); ok(fs.existsSync(path.join(home, 'out', 'link-server', 'src', 'link', 'xl_rules.c')), 'with the source of it');
  fs.cpSync(path.join(home, 'out', 'link-server'), path.join(pics, '..', 'vps-rules'), { recursive: true });
  await nav('Server settings'); await page.setViewportSize({ width: 926, height: 632 }).catch(() => { }); await sleep(300); await fits('the smallest window'); await shot('r7-small');
  ok(!errs.length, 'the page: ' + errs[0]);
} catch (e) { bad++; console.log('FAILED', e.message.slice(0, 700), errs[0] ?? ''); }
await b?.close().catch(() => { }); app.kill(); started.forEach(p => p.kill()); await sleep(700); try { fs.rmSync(home, { recursive: true, force: true, maxRetries: 5, retryDelay: 300 }); } catch { }
console.log(`${checks} checks, ${bad} failed`); process.exit(bad ? 1 : 0);
