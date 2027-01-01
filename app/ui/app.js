const S = { set: {}, server: { runs: false }, firewall: 'open', page: 'server', chat: [], found: null, busy: '', file: null, saved: '', vps: null, version: '' };
const USUAL = { name: 'LINK', password: '', players: 32, practice: 0, pvp: true, auto: false, ip: '', join: 'here', own: false, vpsIp: '', vpsUser: 'root', vpsName: 'LINK', vpsPassword: '', vpsPlayers: 32, vpsPvp: true, open: false, codePassword: '', code: '' };
const $ = s => document.querySelector(s), main = $('main');

// ── talking to the program ──
let n = 0; const waiting = new Map(), host = window.chrome?.webview;
const call = (cmd, args = {}) => new Promise((ok, no) => { waiting.set(++n, { ok, no }); host.postMessage({ id: n, cmd, args }); });
host.addEventListener('message', ({ data: m }) => { if (m.ev) return hears[m.ev]?.(m.data); const w = waiting.get(m.id); waiting.delete(m.id); m.ok ? w.ok(m.data) : w.no(new Error(m.error)); });
const set = (k, v) => { S.set[k] = v; call('settings', { settings: S.set }); };
const attempt = async (busy, f) => { if (S.busy) return; S.busy = busy; draw(); try { return await f(); } catch (e) { toast(e.message, true); } finally { S.busy = ''; draw(); } };

// Names and chat come from other people, so all of it goes in as text and never as HTML.
function h(tag, p, ...kids) {
  const [name, ...cls] = tag.split('.'), e = document.createElement(name || 'div');
  if (cls.length) e.className = cls.join(' ');
  if (p != null && (typeof p !== 'object' || p instanceof Node || Array.isArray(p))) { kids.unshift(p); p = null; }
  for (const [k, v] of Object.entries(p ?? {})) { if (v == null || v === false) continue; if (k.startsWith('on')) e.addEventListener(k.slice(2), v); else if (k === 'class') e.className += ' ' + v; else if (k in e && k !== 'list') e[k] = v; else e.setAttribute(k, v === true ? '' : v); }
  e.append(...kids.flat(9).filter(x => x != null && x !== false)); return e;
}
function toast(text, bad) { const box = $('#toasts'), t = h('.toast', { class: bad ? 'bad' : '' }, text); if ([...box.children].some(c => c.textContent === text)) return; box.append(t); while (box.children.length > 3) box.firstChild.remove(); setTimeout(() => t.remove(), bad ? 9000 : 4000); }
const copy = (text, what) => call('copy', { text }).then(() => toast(what + ' copied')).catch(e => toast(e.message, true));
function ask(title, text, yes, then) { const d = h('dialog', h('h2', title), h('p', text), h('.row', h('button.btn', { onclick: () => d.close() }, 'Cancel'), h('button.btn.main', { onclick: () => { d.close(); then(); } }, yes))); d.addEventListener('close', () => d.remove()); document.body.append(d); d.showModal(); }

// ── what the server tells ──
const WHY = { 1: 'left', 3: 'lost the connection', 7: 'was removed', 8: 'left' };
const hears = {
  server(s) { const was = S.server; S.server = s; drawState(); if (S.page !== 'server') return; if (was.runs !== s.runs) draw(); else if (s.runs) { if (was.way !== s.way || was.code !== s.code) $('.friends')?.replaceChildren(...friends(s)); drawPlayers(); } },
  news(all) {
    for (const e of all) S.chat.push(e.kind === 1 ? { sys: `${e.name} is here` } : e.kind === 2 ? { sys: `${e.name} ${WHY[e.reason] ?? 'left'}` } : { name: e.name, n: e.player, text: e.text });
    drawChat();
  },
  closing(players) { ask('End the game?', players === 1 ? 'One player is still in it.' : `${players} players are still in it.`, 'End it', () => call('window', { do: 'end' })); },
};

// ── pieces ──
const color = i => `hsl(${(i * 137 + 190) % 360} 85% 72%)`;
const text = (label, key, note, p = {}, then) => h('label.f', label, h('input', { type: 'text', value: S.set[key], maxLength: 23, spellcheck: false, oninput: e => { set(key, e.target.value); then?.(); }, ...p }), note ? h('small', note) : null);
const toggle = (label, on, change) => h('label.t', label, h('input', { type: 'checkbox', checked: on, onchange: e => change(e.target.checked) }));
function slider(label, value, min, max, change, done) { const o = h('output', String(value)); return h('label.num', label, o, h('input', { type: 'range', min, max, value, oninput: e => { o.value = e.target.value; change(+e.target.value); }, onchange: e => done?.(+e.target.value) })); }

// ── your server ──
// Without a password of their own, friends from anywhere get one that is in the friend code.
const used = () => S.set.password || (S.set.open ? S.set.codePassword : '');
async function start() { await attempt('start', async () => { S.chat = []; if (S.set.open && !S.set.codePassword) set('codePassword', await call('password')); S.server = await call('start', { name: S.set.name, password: used(), open: S.set.open, players: S.set.players, practice: S.set.practice, pvp: S.set.pvp }); drawState(); }); }
const stop = () => { const real = S.server.players.filter(p => !p.practice).length, go = () => attempt('stop', async () => { S.server = await call('stop'); drawState(); }); real ? ask('Stop the server?', real === 1 ? 'One player is still in it.' : `${real} players are still in it.`, 'Stop it', go) : go(); };
async function allow() { await attempt('wall', async () => { const r = await call('firewall'); S.firewall = r.state; toast(r.state === 'open' ? 'Windows lets others in now' : 'Nothing was changed', r.state !== 'open'); }); }
function wall() { return S.firewall === 'open' ? null : h('.warn', h('span', S.firewall === 'blocked' ? 'Windows blocks this program. Others can not join until you allow it.' : 'Windows may keep others out. Allow LINK once, and they can join.'), h('button.btn.small', { onclick: allow, disabled: !!S.busy }, 'Allow LINK')); }
const again = () => attempt('open', async () => { S.server = await call('open'); });
const NO = { answer: 'Your router does not answer. Turn on UPnP in its settings, or open UDP port 38600 there.', refused: 'Your router does not let friends in. Turn on UPnP in its settings, or open UDP port 38600 there.', shared: 'Your internet provider gives you no address of your own, so friends can not reach you. Let one of them host, or use the page Internet server.', network: 'This PC has no network.' };
function friends(s) {
  if (!s.way || s.way === 'none') return []; if (NO[s.way]) return [h('.warn', h('span', NO[s.way]), h('button.btn.small', { onclick: again, disabled: !!S.busy }, 'Try again'))];
  if (s.way === 'asking') return [h('p.note', 'Asking your router to let friends in...')];
  return [h('.address', h('span.note', 'Friend code'), h('b.code', s.code), h('.row', h('button.btn.small', { onclick: () => copy(s.code, 'Friend code') }, 'Copy')), h('p.note', 'In LINK they pick Join with a friend code. ', S.set.password ? 'They need your password too. ' : '', 'Your internet address is in the code.'))];
}
function side() {
  const s = S.server, set1 = S.set;
  if (!s.runs) return h('section.side.panel', h('h2', 'Your server'), text('Name', 'name', 'What others see when they look for games'), text('Password', 'password', null, { maxLength: 31, placeholder: 'None' }), slider('Most players', set1.players, 2, 32, v => set('players', v)), slider('Practice players', set1.practice, 0, 16, v => set('practice', v)), h('p.note', 'They copy the first player, so you can try it alone.'), toggle('Players can hurt each other', set1.pvp, v => set('pvp', v)), toggle('Friends from anywhere can join', set1.open, v => set('open', v)), h('p.note', 'Your router lets them in, and you get a friend code for them.'), set1.codePassword ? h('.row', h('button.btn.small', { onclick: () => { set('codePassword', ''); draw(); toast('The old code does not work anymore'); } }, 'New friend code')) : null, toggle('Start when LINK opens', set1.auto, v => set('auto', v)), h('.end', wall(), h('button.btn.main.big', { onclick: start, disabled: !!S.busy }, 'Start the server')));
  return h('section.side.panel', h('.address', h('span.note', 'Address of your server'), h('b', s.address ?? 'No network'), h('.row', h('button.btn.small', { onclick: () => copy(s.address, 'Address'), disabled: !s.address }, 'Copy'), h('button.btn.small', { onclick: () => go('ps5') }, 'Set up a PS5'))), h('.friends', friends(s)), h('p.note', s.way && s.way !== 'none' ? 'At home, open LINK on the PS5 and pick Games nearby. ' : 'On the PS5, open LINK and pick Games nearby. ', S.set.password ? 'It asks for your password.' : used() ? 'The password is ' + used() + '.' : 'No password is needed.'), slider('Practice players', s.practice, 0, 16, v => set('practice', v), v => call('practice', { n: v })), toggle('Players can hurt each other', s.pvp, v => { set('pvp', v); call('pvp', { on: v }); }), h('.end', wall(), h('button.btn.big.stop', { onclick: stop, disabled: !!S.busy }, 'Stop the server')));
}
function drawPlayers() {
  const box = $('.rows'), s = S.server; if (!box || !s.runs) return; $('#many').textContent = `Players (${s.players.length} of ${s.most})`; $('#forgive').hidden = !s.bans; $('.map p').hidden = s.players.length > 0;
  const old = new Map([...box.children].map(e => [e.dataset.id, e])), rows = s.players.map(p => {
    const id = `${p.n} ${p.name} ${p.address}`, e = old.get(id) ?? h('.who', { 'data-id': id }, h('i', { style: `background:${color(p.n)}` }), h('b', p.name), h('small', p.practice ? 'Copies the first player' : `${p.menu}, ${p.address}`), h('span'), h('div', p.practice ? null : [h('button.btn.small', { onclick: () => call('kick', { n: p.n }) }, 'Kick'), h('button.btn.small', { onclick: () => ask(`Ban ${p.name}?`, 'They can not join again until you let them back in, or close LINK.', 'Ban', () => call('ban', { n: p.n })) }, 'Ban')]));
    e.querySelector('span').textContent = p.practice ? '' : p.ping + ' ms'; return e;
  });
  const want = rows.length ? rows : [old.get('none') ?? h('p.none', { 'data-id': 'none' }, 'Nobody is here yet.')]; if (want.length !== box.children.length || want.some((e, i) => box.children[i] !== e)) box.replaceChildren(...want);
}
function drawChat() {
  while (S.chat.length > 400) S.chat.shift(); const box = $('.chat'); if (!box) return; const low = box.scrollHeight - box.scrollTop - box.clientHeight < 30;
  box.replaceChildren(...S.chat.map(c => c.sys ? h('p.sys', c.sys) : h('p', h('b', { style: c.n >= 0 ? `color:${color(c.n)}` : '' }, c.name + ': '), c.text))); if (low) box.scrollTop = box.scrollHeight;
}
function serverPage() {
  const s = S.server, say = e => { e.preventDefault(); const i = e.target.elements[0], t = i.value.trim(); if (!t) return; call('say', { text: t }); S.chat.push({ name: 'You', n: -1, text: t }); i.value = ''; drawChat(); };
  return h('.server', side(), h('.stage', h('section.map.panel', h('canvas', { 'aria-hidden': 'true' }), h('p', s.runs ? 'Waiting for players' : 'Start the server, and each PS5 that joins shows up here')), h('.below', h('section.box.panel', h('h2', h('span', { id: 'many' }, 'Players'), h('button.btn.small', { id: 'forgive', hidden: true, onclick: () => call('forgive').then(() => toast('Everybody can come back')) }, 'Lift bans')), h('.rows', h('p.none', 'The server is off.'))), h('section.box.panel', h('h2', 'Chat'), h('.chat'), h('form', { onsubmit: say }, h('input', { type: 'text', maxLength: 127, placeholder: 'Write to everybody', 'aria-label': 'Write to everybody', disabled: !s.runs }), h('button.btn', { disabled: !s.runs }, 'Send'))))));
}

// ── a PS5 ──
const find = () => attempt('find', async () => { S.found = await call('find'); if (S.found.length === 1) set('ip', S.found[0].ip); });
async function send() {
  const s = S.set, here = s.join === 'here'; if (here && !S.server.runs) return toast('Start your server first, or pick another way to join.', true);
  await attempt('send', async () => { await call('send', { ip: s.ip, own: s.own, join: s.join, address: s.vpsIp, code: s.code, password: here ? used() : s.vpsPassword }); S.sent = true; toast('Sent. Look at the PS5'); });
}
function ps5Page() {
  const s = S.set, li = (i, done, title, ...k) => h('li.panel', { class: done ? 'done' : '' }, h('.n', String(i)), h('h2', title), ...k), f = S.found;
  return h('.page', h('h1', 'Set up a PS5'), h('p.lead', 'Do this for each PS5 that plays, every time the game starts.'), h('ol.steps',
    li(1, !!s.ip, 'Pick the PS5', h('p.note', 'It has to be jailbroken, with your ELF loader running.'), h('.row', h('button.btn', { onclick: find, disabled: !!S.busy }, S.busy === 'find' ? 'Looking...' : 'Find it'), h('input', { type: 'text', value: s.ip, placeholder: '192.168.1.50', 'aria-label': 'Address of the PS5', oninput: e => set('ip', e.target.value.trim()) })), f && (f.length ? h('.picks', f.map(c => h('button', { 'aria-pressed': String(c.ip === s.ip), onclick: () => { set('ip', c.ip); draw(); } }, c.name ?? 'PS5', h('small', c.ip + (c.titleName ? ', ' + c.titleName : ''))))) : h('p.note', 'No PS5 answered. Type its address: the PS5 shows it under Settings, Network, Connection Status.'))),
    li(2, true, 'Pick the menu', h('.picks', h('button', { 'aria-pressed': String(!s.own), onclick: () => { set('own', false); draw(); } }, 'LINK.elf', h('small', 'multiplayer, no mods')), h('button', { 'aria-pressed': String(!!s.own), onclick: async () => { try { const r = await call('pick'); if (!r) return; S.file = r; set('own', true); if (!r.hasLink) set('join', 'menu'); draw(); } catch (e) { toast(e.message, true); } } }, S.file && s.own ? S.file.name : 'Another file...', h('small', 'like Vexx 1.2, which has LINK in it'))), h('p.note', 'With another mod menu, send that one first and then LINK.elf. It opens with L1 + R3.')),
    li(3, true, 'Pick the game to join', h('.row', h('select', { 'aria-label': 'Which game the PS5 joins', onchange: e => { set('join', e.target.value); draw(); } }, [['here', 'My server on this PC'], ['vps', 'My internet server'], ['code', 'A game with a friend code'], ['menu', 'I join in the menu']].map(([v, t]) => h('option', { value: v, selected: s.join === v }, t))), s.join === 'vps' ? h('input', { type: 'text', value: s.vpsIp, placeholder: '203.0.113.5', 'aria-label': 'Address of the internet server', oninput: e => set('vpsIp', e.target.value.trim()) }) : s.join === 'code' ? h('input', { type: 'text', value: s.code, placeholder: '7KQF-M2PX-9TRA-4WNB', maxLength: 24, spellcheck: false, 'aria-label': 'Friend code', oninput: e => set('code', e.target.value.trim()) }) : null), h('p.note', s.join === 'menu' ? 'Open LINK on the PS5 and pick Games nearby, or host there.' : 'The PS5 joins by itself as soon as you are in the game.')),
    li(4, S.sent, 'Send it', h('p.note', 'Start GTA 6 and load into the world first.'), h('.row', h('button.btn.main', { onclick: send, disabled: !!S.busy || !s.ip }, S.busy === 'send' ? 'Sending...' : 'Send to the PS5'), h('button.btn', { onclick: () => call('saveElf').then(ok => ok && toast('Saved')).catch(e => toast(e.message, true)) }, 'Save LINK.elf')))));
}

// ── a server on the internet ──
const command = () => { const c = h('code'); return h('.cmd', c, h('button.btn.small', { onclick: () => copy(c.textContent, 'Line') }, 'Copy')); };
function netPage() {
  const s = S.set, li = (i, title, ...k) => h('li.panel', h('.n', String(i)), h('h2', title), ...k), v = S.vps, lines = [command(), command()], code = h('b.code', '-');
  const save = () => attempt('vps', async () => { const r = await call('vps', { name: s.vpsName, password: s.vpsPassword, players: s.vpsPlayers, pvp: s.vpsPvp }); if (r) { S.saved = r; toast('Saved'); } });
  const test = () => attempt('ask', async () => { S.vps = (await call('ask', { address: s.vpsIp })) ?? { off: true }; });
  const make = () => call('password').then(p => { set('vpsPassword', p); draw(); }).catch(e => toast(e.message, true));
  const asks = h('button.btn', { onclick: test }, S.busy === 'ask' ? 'Asking...' : 'Is it there?'), invite = h('button.btn.small', { onclick: () => copy(code.textContent, 'Friend code') }, 'Copy'), easy = h('.row', h('button.btn.small', { onclick: make }, 'Make a password'), h('span.note', 'One that is in the friend code, so nobody has to type it.'));
  // While somebody types, only these change. A page that is drawn again would swallow the next click.
  let last = 0; const fresh = () => {
    const user = /^[a-z_][a-z0-9_-]{0,31}$/.test(s.vpsUser) ? s.vpsUser : 'root', ip = /^\d{1,3}(\.\d{1,3}){3}$/.test(s.vpsIp.trim()) ? s.vpsIp.trim() : '203.0.113.5', to = `${user}@${ip}`, mine = ++last;
    lines[0].firstChild.textContent = `scp -r "${S.saved || 'link-server'}" ${to}:`; lines[1].firstChild.textContent = user === 'root' ? `ssh ${to} "sh link-server/install.sh"` : `ssh -t ${to} "sudo sh link-server/install.sh"`;
    asks.disabled = !!S.busy || !s.vpsIp; easy.hidden = !!s.vpsPassword; call('code', { address: s.vpsIp, password: s.vpsPassword }).then(c => { if (mine !== last) return; code.textContent = c ?? '-'; invite.disabled = !c; });
  };
  fresh();
  return h('.page', h('h1', 'Server on the internet'), h('p.lead', 'One server for friends all over the world. It runs while your PC and your PS5 are off. Rent a small Linux server (VPS): 1 core and 512 MB are enough.'), h('ol.steps',
    li(1, 'Your server', h('.two', text('Address', 'vpsIp', 'Your host shows it', { placeholder: '203.0.113.5', maxLength: 15 }, fresh), text('User', 'vpsUser', 'root, or ubuntu with some hosts', { maxLength: 32 }, fresh), text('Name of the game', 'vpsName'), text('Password', 'vpsPassword', null, { maxLength: 31, placeholder: 'None' }, fresh)), easy, slider('Most players', s.vpsPlayers, 2, 32, x => set('vpsPlayers', x)), toggle('Players can hurt each other', s.vpsPvp, x => set('vpsPvp', x))),
    li(2, 'Save its files', h('.row', h('button.btn.main', { onclick: save, disabled: !!S.busy }, 'Save the files'), S.saved ? h('button.btn', { onclick: () => call('folder', { path: S.saved }) }, 'Open the folder') : null), h('p.note', S.saved || 'After a change above, save them again and repeat step 3.')),
    li(3, 'Put them on the server', h('p.note', 'Open Terminal on this PC and run both lines. They ask for the password of your server.'), lines, h('p.note', 'It starts by itself from then on, also after a restart. Many hosts have a firewall on their website: open UDP port 38600 there.')),
    li(4, 'Test it', h('.row', asks, v ? h('span', { class: v.off || v.other ? 'bad' : 'good' }, v.off ? 'No answer. Check the address and UDP port 38600.' : v.other ? 'It has another version of LINK. Save the files again and repeat step 3.' : `${v.name}: ${v.players} of ${v.most} players`) : null)),
    li(5, 'Invite your friends', h('.row', code, invite), h('p.note', 'Wherever they live, they open LINK and pick Join with a friend code. You do the same, or pick My internet server under Set up a PS5.'))));
}

// ── about ──
const url = (t, u) => h('button.btn', { onclick: () => call('url', { url: u }) }, t);
const aboutPage = () => h('.page.about', h('h1', 'LINK ' + S.version), h('p.lead', 'Multiplayer for GTA 6 on jailbroken PS5s, by XyraLScripts. It never connects to Rockstar or Sony, and sends nothing about you anywhere.'), h('.links', url('GitHub', 'https://github.com/XyraL/XS-LINK-PS5'), url('Website', 'https://xyralscripts.dev/xs-link-ps5')), h('h2', 'Inside'), h('ul', { style: 'padding-left:18px;margin-top:6px' }, h('li', 'OpenLeonidaMenu by James St-Pierre (MIT), in LINK.elf'), h('li', 'Newtonsoft.Json by James Newton-King (MIT)'), h('li', 'WebView2 by Microsoft (BSD)'), h('li', 'Archivo by Omnibus-Type (OFL)')));

// ── drawing ──
const PAGES = { server: ['Your server', serverPage], ps5: ['Set up a PS5', ps5Page], net: ['Internet server', netPage], about: ['About', aboutPage] };
const go = p => { S.page = p; draw(); main.scrollTop = 0; };
function drawState() { const s = S.server, e = $('#state'); e.className = s.runs ? 'on' : ''; e.textContent = s.runs ? `On, ${s.players.length} of ${s.most} players` : 'Server is off'; }
function draw() {
  const at = document.activeElement, name = at && main.contains(at) ? at.getAttribute('aria-label') || at.closest('label')?.firstChild?.textContent || at.textContent : null, top = main.scrollTop;
  $('nav').replaceChildren(...Object.entries(PAGES).map(([id, [t]]) => h('button', { 'aria-current': S.page === id ? 'page' : null, onclick: () => go(id) }, t)));
  main.replaceChildren(PAGES[S.page][1]()); main.scrollTop = top; drawState(); if (S.page === 'server') { drawPlayers(); drawChat(); sky.take($('.map canvas')); }
  if (name) [...main.querySelectorAll('button, input, select')].find(e => (e.getAttribute('aria-label') || e.closest('label')?.firstChild?.textContent || e.textContent) === name)?.focus({ preventScroll: true });
}

// The server in the middle, and a line to each player. A dot runs along it, slower when their ping is high.
const sky = {
  nodes: new Map(), still: matchMedia('(prefers-reduced-motion: reduce)').matches,
  take(c) { this.c = c; if (!this.runs) { this.runs = true; this.turn(0); } },
  turn(t) { if (!this.c?.isConnected) { this.runs = false; return; } if (!document.hidden) this.paint(t); requestAnimationFrame(x => this.turn(x)); },
  paint(t) {
    const c = this.c, k = devicePixelRatio, w = c.clientWidth, v = c.clientHeight, g = c.getContext('2d'), s = S.server, on = s.runs; if (c.width !== Math.round(w * k) || c.height !== Math.round(v * k)) { c.width = Math.round(w * k); c.height = Math.round(v * k); }
    g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, w, v); const X = w / 2, Y = v / 2 - (on && s.players.length ? 0 : 12), list = on ? s.players : [], many = Math.max(list.length, on ? 0 : 7), keep = new Set(); if (this.still) t = 0;
    const spot = i => { const outer = many > 12 && i % 2, a = i / Math.max(many, 1) * Math.PI * 2 - Math.PI / 2 + .35 + (this.still ? 0 : Math.sin(t / 9000 + i) * .05), r = many > 12 ? outer ? 1 : .62 : .86; return [X + Math.cos(a) * (w / 2 - 92) * r, Y + Math.sin(a) * (v / 2 - 34) * r]; };
    if (!on) for (let i = 0; i < many; i++) { const [x, y] = spot(i); g.strokeStyle = '#2c366b'; g.setLineDash([3, 7]); g.beginPath(); g.moveTo(X, Y); g.lineTo(x, y); g.stroke(); g.setLineDash([]); g.fillStyle = '#39447f'; g.beginPath(); g.arc(x, y, 4, 0, 7); g.fill(); }
    list.forEach((p, i) => {
      const id = p.n + p.name, [x, y] = spot(i); keep.add(id); let m = this.nodes.get(id); if (!m) this.nodes.set(id, m = { x: X, y: Y, at: Math.random() }); const e = this.still ? 1 : .08; m.x += (x - m.x) * e; m.y += (y - m.y) * e;
      const q = color(p.n), l = g.createLinearGradient(X, Y, m.x, m.y); l.addColorStop(0, '#7fe6ff66'); l.addColorStop(1, q); g.strokeStyle = l; g.globalAlpha = .55; g.lineWidth = 1.4; g.beginPath(); g.moveTo(X, Y); g.lineTo(m.x, m.y); g.stroke(); g.globalAlpha = 1;
      if (!this.still) { const f = (t / (700 + p.ping * 12) + m.at) % 1; g.fillStyle = '#fff'; g.beginPath(); g.arc(X + (m.x - X) * f, Y + (m.y - Y) * f, 1.8, 0, 7); g.fill(); }
      g.fillStyle = q; g.shadowColor = q; g.shadowBlur = 14; g.beginPath(); g.arc(m.x, m.y, p.practice ? 4.5 : 7, 0, 7); g.fill(); g.shadowBlur = 0;
      if (list.length <= 12 || !p.practice) { g.font = '600 13px Archivo'; g.textAlign = 'center'; g.fillStyle = '#e8ecff'; g.fillText(p.name, m.x, m.y + (m.y < Y ? -14 : 24)); }
    });
    for (const id of this.nodes.keys()) if (!keep.has(id)) this.nodes.delete(id);
    const r = 15 + (on && !this.still ? Math.sin(t / 900) * 1.5 : 0), m = g.createLinearGradient(X - r, Y - r, X + r, Y + r); m.addColorStop(0, '#7fe6ff'); m.addColorStop(1, '#ff8cc6'); g.fillStyle = on ? m : '#2c366b'; if (on) { g.shadowColor = '#9db4ff'; g.shadowBlur = 30; } g.beginPath(); g.arc(X, Y, r, 0, 7); g.fill(); g.shadowBlur = 0;
  },
};

document.querySelectorAll('[data-win]').forEach(b => b.addEventListener('click', () => call('window', { do: b.dataset.win })));
const first = await call('init'); S.set = { ...USUAL, ...first.settings, own: false }; S.server = first.server; S.firewall = first.firewall; S.version = first.version; draw(); document.body.classList.add('awake');
if (S.set.auto && !S.server.runs) start();
addEventListener('focus', () => { if (S.set.auto || S.server.runs) call('init').then(r => { if (r.firewall !== S.firewall) { S.firewall = r.firewall; draw(); } }); });
