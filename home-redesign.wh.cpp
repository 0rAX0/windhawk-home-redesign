// ==WindhawkMod==
// @id              windhawk-home-redesign
// @name            Windhawk Home Redesign (prototype)
// @description     Enabled and disabled sections, global search and area filters on the Windhawk 2.0 home page
// @version         0.5.0
// @author          Reda
// @include         windhawk-ui.exe
// @compilerOptions -ladvapi32
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Windhawk Home Redesign (prototype)

Replaces the home page of the Windhawk 2.0 beta with:

* **Enabled** mods first, **Disabled** mods as compact rows, then **Featured**
  (which can be turned off in the mod's settings).
* One search box for installed and online mods.
* Filter pills by area (File Explorer, Taskbar, Start menu, ...).
* The first screenshot of each mod's readme on its card. GIFs play on hover.
* **Windows 11 style**, **Screenshots** and **Featured** are in the mod's
  **Settings** tab. Without the Windows 11 style, the layout stays and the look
  matches the original Windhawk.

Groups and multi-select are not part of the prototype: use **Classic view**.

It relies on the app's internal commands, so a Windhawk update can break it.
Disabling the mod restores the original home page.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- windows11Style: true
  $name: Windows 11 style
  $description: Turn off to keep the new layout with the original Windhawk look
- screenshots: true
  $name: Screenshots
  $description: Show the first screenshot of each mod's readme on its card
- featured: true
  $name: Featured mods
  $description: Show the Featured section at the bottom of the home page
*/
// ==/WindhawkModSettings==

#include <windows.h>

#include <string>

typedef void(__cdecl* MessageHandler_t)(void*, UINT64, const wchar_t*, size_t);
typedef UINT64(__cdecl* Register_t)(const wchar_t*, MessageHandler_t, void*);
typedef void(__cdecl* Unregister_t)(UINT64);

static Register_t g_register;
static Unregister_t g_unregister;
static UINT64 g_extension;

static const wchar_t* kScript = LR"JS(
const port = windhawkExtension;
const AREAS = [
  ['explorer', 'File Explorer', /explorer(?!\.exe)|folder|file (size|list|name)|dotfile|context menu/i],
  ['taskbar', 'Taskbar', /taskbar|system tray|\btray\b|clock in the/i],
  ['start', 'Start menu', /start menu|start button/i],
  ['notify', 'Notifications', /notification|toast|action cent|quick settings/i],
  ['input', 'Mouse and input', /mouse|pointer|cursor|keyboard|hotkey|scroll|radial/i],
  ['dialog', 'Dialogs', /dialog|picker|message box/i],
  ['desktop', 'Desktop', /desktop|wallpaper|widget/i],
  ['windows', 'Windows', /title ?bar|window (frame|border|corner)|alt.?tab|virtual desktop|resiz/i],
];
const PROCESS_AREAS = {
  'startmenuexperiencehost.exe': 'start',
  'searchhost.exe': 'start',
  'shellexperiencehost.exe': 'notify',
};

function areasOf(meta, config) {
  const text = (meta.name || '') + ' ' + (meta.description || '');
  const found = new Set(AREAS.filter((a) => a[2].test(text)).map((a) => a[0]));
  const include = ((config && config.include) || meta.include || []).map((s) => s.toLowerCase());
  for (const p of include) {
    const name = p.split('\\').pop();
    if (PROCESS_AREAS[name]) found.add(PROCESS_AREAS[name]);
  }
  if (!found.size && include.includes('explorer.exe')) found.add('explorer');
  if (!found.size) found.add('other');
  return found;
}

// The version on offer, or null. The app sends no "update available" flag, only
// the terms of this rule, which is the one its own pages apply.
function updateOf(m) {
  const off = (m.config && m.config.updatesDisabledForVersion) || '';
  if (off === '*') return null;
  const external = m.externalOffer;
  if (external) {
    return external.kind === 'catalog' && off === '=' + external.version ? null : external.version;
  }
  const latest = m.latestVersion;
  return latest && latest !== (m.metadata || {}).version && off !== '=' + latest ? latest : null;
}

const state = {
  installed: {}, featured: {}, repo: null, placed: {}, query: '', area: 'all',
  error: '', loaded: false, classic: false,
  showDisabled: localStorage.getItem('whr.showDisabled') !== '0',
};

// The same envelope protocol the front-end speaks. Ids start high so that they
// never match one of its own requests.
let nextId = 0x40000000 + Math.floor(Math.random() * 0x1000000);
const pending = new Map();
let unlisten = null;
let closed = false;

function request(command, data) {
  return new Promise((resolve, reject) => {
    const messageId = ++nextId;
    const timer = setTimeout(() => {
      pending.delete(messageId);
      reject(new Error(command + ' timed out'));
    }, 30000);
    pending.set(messageId, { command, resolve, timer });
    window.__TAURI__.core
      .invoke('wh_ipc', { envelope: { type: 'messageWithReply', command, data, messageId } })
      .catch(reject);
  });
}

function onEnvelope(event) {
  const msg = event.payload;
  if (msg && msg.type === 'event' && msg.command === 'updateInstalledModsDetails') reload(true);
  if (!msg || msg.type !== 'reply') return;
  const p = pending.get(msg.messageId);
  if (!p || p.command !== msg.command) return;
  pending.delete(msg.messageId);
  clearTimeout(p.timer);
  p.resolve(msg.data);
}

function el(tag, props, ...children) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (k.startsWith('on')) node.addEventListener(k.slice(2), v);
    else if (k === 'class') node.className = v;
    else node.setAttribute(k, v);
  }
  node.append(...children.filter((c) => c !== null && c !== false && c !== undefined));
  return node;
}

// Readme screenshots. The page's security policy only loads images from these
// hosts, which is also what the mod repository asks authors to use.
const IMAGE = /(?:!\[[^\]]*\]\(\s*|<img[^>]*?\ssrc\s*=\s*["'])(https:\/\/(?:i\.imgur\.com|raw\.githubusercontent\.com)\/[^\s)"'>]+)/i;
const thumbs = new Map();
const queue = [];
let loading = 0;

function pump() {
  while (!closed && loading < 3 && queue.length) {
    const job = queue.shift();
    loading++;
    job().finally(() => { loading--; pump(); });
  }
}

function fill(box, url) {
  // Imgur refuses requests that name a local page, as this one is.
  const image = () => el('img', { referrerpolicy: 'no-referrer', src: url, alt: '' });
  if (!/\.gif($|\?)/i.test(url)) {
    const img = image();
    img.addEventListener('error', () => img.remove());
    box.append(img);
    return;
  }
  // A still of the first frame, with the animation laid over it on hover.
  const probe = new Image();
  probe.referrerPolicy = 'no-referrer';
  probe.onload = () => {
    const still = el('canvas', { width: probe.naturalWidth, height: probe.naturalHeight });
    still.getContext('2d').drawImage(probe, 0, 0);
    let playing = null;
    box.append(still, el('span', { class: 'gif' }, 'GIF'));
    box.parentElement.addEventListener('mouseenter', () => { playing = image(); box.append(playing); });
    box.parentElement.addEventListener('mouseleave', () => { if (playing) playing.remove(); });
  };
  probe.src = url;
}

const watcher = new IntersectionObserver((entries) => {
  for (const entry of entries) {
    if (!entry.isIntersecting) continue;
    watcher.unobserve(entry.target);
    const { command, id } = entry.target.thumb;
    queue.push(async () => {
      try {
        const reply = await request(command, { modId: id });
        const found = IMAGE.exec((reply.data && reply.data.readme) || '');
        if (found) fill(entry.target, found[1]);
      } catch (e) {
        console.error(e);
      }
    });
  }
  pump();
}, { rootMargin: '200px' });

// Kept between renders, so that a picture is fetched once and does not flicker.
function thumb(x, command) {
  if (!SETTINGS.screenshots) return null;
  const key = x.id + ' ' + x.meta.version;
  let box = thumbs.get(key);
  if (!box) {
    box = el('div', { class: 'shot', 'aria-hidden': 'true' }, (x.meta.name || x.id).charAt(0));
    box.thumb = { command, id: x.id };
    thumbs.set(key, box);
    watcher.observe(box);
  }
  return box;
}

const STYLES = `
#whr{position:fixed;inset:0;z-index:900;display:flex;flex-direction:column;
  background:var(--bg);color:var(--fg);
  font:14px/20px 'Segoe UI Variable Text','Segoe UI',sans-serif}
#whr[hidden]{display:none}
#whr{--bg:#202020;--card:#2b2b2b;--hover:#323232;--line:#ffffff14;--fg:#fff;--fg2:#ffffffb3;--on:#000}
#whr{color-scheme:dark}#whr.light{color-scheme:light;--bg:#f3f3f3;--card:#fbfbfb;--hover:#f6f6f6;--line:#0000000f;--fg:#1b1b1b;--fg2:#0000009e;--on:#fff}
#whr *{box-sizing:border-box}
#whr button,#whr input{font:inherit;color:inherit}
#whr button{background:var(--card);border:1px solid var(--line);border-radius:4px;padding:5px 12px;cursor:pointer}
#whr button:hover{background:var(--hover)}
#whr :focus-visible{outline:2px solid var(--fg);outline-offset:1px}
#whr header{display:flex;flex-wrap:wrap;gap:8px;align-items:center;padding:12px 24px}
#whr header b{font:600 20px/28px 'Segoe UI Variable Display','Segoe UI',sans-serif;margin-right:8px}
#whr header input{flex:1;min-width:240px;background:var(--card);border:1px solid var(--line);
  border-bottom:1px solid var(--fg2);border-radius:4px;padding:6px 12px}
#whr header input:focus{outline:0;border-bottom:2px solid var(--accent)}
#whr main{flex:1;overflow:auto;padding:0 24px 32px}
#whr .pills{display:flex;flex-wrap:wrap;gap:8px}
#whr .pills button{border-radius:16px;padding:3px 14px}
#whr .pills button[aria-pressed=true]{background:var(--accent);color:var(--on);border-color:transparent}
#whr h2{display:flex;align-items:center;gap:8px;font-size:14px;line-height:20px;font-weight:600;margin:24px 0 8px}
#whr h2 span{color:var(--fg2);font-weight:400}
#whr h2 button{margin-left:auto}
#whr .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(260px,100%),1fr));gap:4px}
#whr .list{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(420px,100%),1fr));gap:4px}
#whr .card{display:flex;align-items:center;gap:16px;background:var(--card);border:1px solid var(--line);
  border-radius:4px;padding:12px 16px;cursor:pointer;min-width:0}
#whr .card:hover{background:var(--hover)}
#whr .row{display:flex;align-items:center;gap:16px;min-width:0}
#whr .grid .card{flex-direction:column;align-items:stretch;gap:12px;padding:12px}
#whr .shot{position:relative;flex:none;display:flex;align-items:center;justify-content:center;overflow:hidden;
  background:var(--bg);border-radius:4px;color:var(--fg2);font-size:24px}
#whr .grid .shot{width:100%;aspect-ratio:16/9}
#whr .list .shot{width:72px;height:40px;font-size:16px}
#whr .shot img,#whr .shot canvas{position:absolute;inset:0;width:100%;height:100%;object-fit:contain;background:var(--bg)}
#whr .shot .gif{position:absolute;right:4px;bottom:4px;background:#000a;color:#fff;border-radius:3px;padding:0 4px;font-size:10px}
#whr .list .shot .gif{display:none}
#whr .list .card{padding:8px 16px}
#whr .text{flex:1;min-width:0}
#whr .name{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#whr .sub{color:var(--fg2);font-size:12px;line-height:16px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#whr button.switch{flex:none;width:40px;height:20px;padding:0;border-radius:10px;position:relative;
  background:transparent;border:1px solid var(--fg2)}
#whr button.switch::after{content:'';position:absolute;top:3px;left:3px;width:12px;height:12px;
  border-radius:50%;background:var(--fg2);transition:left .15s}
#whr button.switch[aria-checked=true]{background:var(--accent);border-color:var(--accent)}
#whr button.switch[aria-checked=true]::after{left:23px;background:var(--on)}
#whr .note{color:var(--fg2);padding:12px 0}
/* Windows 11 style off: the colors and shapes of Windhawk's own pages. */
#whr.plain{--bg:#1f1f1f;--card:#141414;--hover:#1d1d1d;--line:#303030;--fg:#ffffffd9;--fg2:#ffffff73;
  font-family:'Segoe UI',sans-serif}
#whr.plain.light{--bg:#fff;--card:#fff;--hover:#fafafa;--line:#d9d9d9;--fg:#000000e0;--fg2:#00000073}
#whr.plain header b{font-family:'Segoe UI',sans-serif}
#whr.plain button,#whr.plain header input{border-radius:6px}
#whr.plain header input{border:1px solid var(--line)}
#whr.plain header input:focus{border:1px solid var(--accent)}
#whr.plain .card{border-radius:8px}
#whr.plain .pills button{border-radius:6px}
#whr.plain .pills button[aria-pressed=true]{background:transparent;color:var(--accent);border-color:var(--accent)}
#whr.plain button.switch{width:44px;height:22px;border:0;border-radius:11px;background:#ffffff40}
#whr.plain.light button.switch{background:#00000040}
#whr.plain button.switch::after{top:2px;left:2px;width:18px;height:18px;background:#fff}
#whr.plain button.switch[aria-checked=true]{background:var(--accent)}
#whr.plain button.switch[aria-checked=true]::after{left:24px;background:#fff}
#whr .update{display:inline-block;margin-top:4px;padding:0 8px;border-radius:8px;font-size:11px;line-height:16px;
  background:#f7b50029;color:#ffd666}
#whr.light .update{color:#7a4f00}
#whr .error{background:#c42b1c33;border-radius:4px;padding:8px 12px;margin-bottom:12px}
#whr-back{position:fixed;left:16px;bottom:16px;z-index:900;padding:6px 14px;border-radius:4px}
`;

const style = el('style', null, STYLES);
const search = el('input', { type: 'search', placeholder: "Search installed and online mods ( / )", 'aria-label': 'Search mods' });
const pills = el('div', { class: 'pills' });
const body = el('div');
const go = (route) => () => { location.hash = route; };
const root = el('div', { id: 'whr' },
  el('header', null,
    el('b', null, 'Windhawk'), search,
    el('button', { onclick: go('#/mods-browser') }, 'Explore'),
    el('button', { onclick: go('#/settings') }, 'Settings'),
    el('button', { onclick: go('#/about') }, 'About'),
    el('button', { onclick: () => { state.classic = true; sync(); } }, 'Classic view')),
  el('main', null, el('div', { class: 'col' }, pills, body)));
const back = el('button', { id: 'whr-back', onclick: () => { state.classic = false; reload(); sync(); } }, 'New home view');

const installedList = () => Object.entries(state.installed).map(([id, m]) => {
  const meta = m.metadata || {};
  return { id, m, meta, areas: areasOf(meta, m.config), on: !!m.config && !m.config.disabled };
}).sort((a, b) => (a.meta.name || a.id).localeCompare(b.meta.name || b.id));

const matches = (x) => {
  if (state.area !== 'all' && !x.areas.has(state.area)) return false;
  const hay = (x.id + ' ' + (x.meta.name || '') + ' ' + (x.meta.description || '')).toLowerCase();
  return state.query.toLowerCase().split(/\s+/).every((w) => hay.includes(w));
};

const subtitle = (x) => [...x.areas].map((a) => (AREAS.find((d) => d[0] === a) || [0, 'Other'])[1])
  .concat(x.id.startsWith('local@') ? ['Local'] : []).join(' \u00b7 ');

function card(x, route, sub, control, picture, tall, flag) {
  const open = () => { location.hash = route; };
  const text = el('div', { class: 'text' },
    el('div', { class: 'name' }, x.meta.name || x.id),
    el('div', { class: 'sub' }, sub),
    flag);
  return el('div', { class: 'card', tabindex: '0', title: x.meta.description || '',
    onclick: open, onkeydown: (e) => { if (e.key === 'Enter' && e.target === e.currentTarget) open(); } },
    ...(tall ? [picture, el('div', { class: 'row' }, text, control)] : [picture, text, control]));
}

async function toggle(x) {
  const enable = !x.on;
  state.error = '';
  try {
    const reply = await request('enableMod', { modId: x.id, enable });
    if (reply.succeeded) x.m.config.disabled = !enable;
    else state.error = (reply.error && reply.error.message) || 'Could not change the mod.';
  } catch (e) {
    state.error = e.message;
  }
  render();
}

const badge = (x) => {
  const version = updateOf(x.m);
  return version ? el('span', { class: 'update' }, 'Update to ' + version) : null;
};

const installedCard = (tall) => (x) => card(x, '#/mods/local/' + x.id, subtitle(x),
  el('button', { class: 'switch', role: 'switch', 'aria-checked': String(x.on),
    'aria-label': (x.on ? 'Disable ' : 'Enable ') + (x.meta.name || x.id),
    'data-mod': x.id,
    onclick: (e) => { e.stopPropagation(); toggle(x); } }),
  thumb(x, 'getModSourceData'), tall, badge(x));

function section(title, items, cls, make, action) {
  if (!items.length) return null;
  return el('section', null,
    el('h2', null, title, el('span', null, String(items.length)), action),
    cls ? el('div', { class: cls }, ...items.map(make)) : null);
}

function render() {
  const focused = document.activeElement && document.activeElement.getAttribute('data-mod');
  const installed = installedList();
  // A toggled mod keeps its section until the page is opened again, so that it
  // does not jump away from under the pointer.
  for (const x of installed) if (!(x.id in state.placed)) state.placed[x.id] = x.on;

  const used = new Set(installed.flatMap((x) => [...x.areas]));
  const pill = (key, label) => el('button', { 'aria-pressed': String(state.area === key),
    onclick: () => { state.area = key; render(); } }, label);
  pills.replaceChildren(pill('all', 'All'),
    ...AREAS.filter((a) => used.has(a[0])).map((a) => pill(a[0], a[1])),
    ...(used.has('other') ? [pill('other', 'Other')] : []));

  const shown = installed.filter(matches);
  const enabled = shown.filter((x) => state.placed[x.id]);
  const disabled = shown.filter((x) => !state.placed[x.id]);
  const updates = shown.filter((x) => updateOf(x.m));
  const parts = [
    state.error && el('div', { class: 'error', role: 'alert' }, state.error),
    !state.loaded && el('div', { class: 'note' }, 'Loading mods\u2026'),
    section('Updates available', updates, 'list', (x) => card(x, '#/mods/local/' + x.id, subtitle(x), null, null, false, badge(x))),
    section('Enabled', enabled, 'grid', installedCard(true)),
    section('Disabled', disabled, state.showDisabled || state.query ? 'list' : '', installedCard(false),
      el('button', { onclick: () => {
        state.showDisabled = !state.showDisabled;
        localStorage.setItem('whr.showDisabled', state.showDisabled ? '1' : '0');
        render();
      } }, state.showDisabled ? 'Collapse' : 'Expand')),
  ];

  const online = (id, entry) => ({ id, meta: entry.metadata || {}, areas: areasOf(entry.metadata || {}), entry });
  const available = (x) => !state.installed[x.id] && matches(x);
  const users = (x) => subtitle(x) + ((x.entry.details || {}).users ? ' \u00b7 ' + x.entry.details.users.toLocaleString() + ' users' : '');

  if (state.query) {
    if (!state.repo) parts.push(el('div', { class: 'note' }, 'Searching online mods\u2026'));
    else {
      const found = Object.entries(state.repo).filter(([id]) => !id.startsWith('external@'))
        .map(([id, v]) => online(id, v.repository)).filter(available)
        .sort((a, b) => ((b.entry.details || {}).users || 0) - ((a.entry.details || {}).users || 0));
      parts.push(section('Available online', found.slice(0, 30), 'grid',
        (x) => card(x, '#/mods-browser/' + x.id, users(x), null, thumb(x, 'getRepositoryModSourceData'), true)));
      if (!found.length && !shown.length) parts.push(el('div', { class: 'note' }, 'No mods match your search.'));
    }
  } else if (SETTINGS.featured) {
    const featured = Object.entries(state.featured).map(([id, v]) => online(id, v)).filter(available).slice(0, 6);
    parts.push(section('Featured', featured, 'grid',
      (x) => card(x, '#/mods/featured/' + x.id, users(x), null, thumb(x, 'getRepositoryModSourceData'), true)));
  }

  body.replaceChildren(...parts.filter(Boolean));
  if (focused) {
    const again = body.querySelector('[data-mod="' + CSS.escape(focused) + '"]');
    if (again) again.focus();
  }
}

async function loadRepo() {
  if (state.repo || state.repoPending) return;
  state.repoPending = true;
  try {
    const reply = await request('getRepositoryMods', {});
    state.repo = reply.mods || {};
  } catch (e) {
    state.error = e.message;
    state.repo = {};
  }
  state.repoPending = false;
  render();
}

async function reload(keepPlaces) {
  if (!keepPlaces) state.placed = {};
  try {
    const reply = await request('getInstalledMods', {});
    state.installed = reply.installedMods || {};
    state.error = (reply.error && reply.error.message) || '';
  } catch (e) {
    state.error = e.message;
  }
  state.loaded = true;
  render();
}

search.addEventListener('input', () => {
  state.query = search.value.trim();
  if (state.query) loadRepo();
  render();
});

function onKey(e) {
  if (root.hidden) return;
  const typing = /^(INPUT|TEXTAREA|SELECT)$/.test(e.target.tagName);
  if (e.key === '/' && !typing) {
    e.preventDefault();
    e.stopPropagation();
    search.focus();
  } else if (e.key === 'Escape' && e.target === search) {
    search.value = '';
    search.dispatchEvent(new Event('input'));
  }
}

// The router changes the address with pushState, which raises no event.
let wasHome = null;
function sync() {
  const home = location.hash === '' || location.hash === '#' || location.hash === '#/';
  root.hidden = !home || state.classic;
  back.hidden = !home || !state.classic;
  const light = isLight();
  root.classList.toggle('light', light);
  root.classList.toggle('plain', !SETTINGS.windows11Style);
  const system = light ? ACCENT.light : ACCENT.dark;
  root.style.setProperty('--accent', SETTINGS.windows11Style ? system : light ? '#1677ff' : '#1668dc');
  if (home && wasHome === false) reload();
  wasHome = home;
}

function isLight() {
  const rgb = getComputedStyle(document.body).backgroundColor.match(/[\d.]+/g);
  if (!rgb || rgb[3] === '0') return false;
  return (+rgb[0] + +rgb[1] + +rgb[2]) / 3 > 128;
}

const timer = setInterval(sync, 200);
window.addEventListener('keydown', onKey, true);
document.head.append(style);
document.body.append(root, back);
sync();

port.addEventListener('close', () => {
  closed = true;
  watcher.disconnect();
  clearInterval(timer);
  window.removeEventListener('keydown', onKey, true);
  if (unlisten) unlisten();
  root.remove();
  back.remove();
  style.remove();
});

(async () => {
  while (!window.__TAURI__ && !closed) await new Promise((r) => setTimeout(r, 30));
  if (closed) return;
  unlisten = await window.__TAURI__.event.listen('wh-ipc', onEnvelope);
  if (closed) return unlisten();
  render();
  await reload();
  if (!SETTINGS.featured) return;
  try {
    state.featured = (await request('getFeaturedMods', {})).featuredMods || {};
    render();
  } catch (e) {
    console.error(e);
  }
})();
)JS";

// Windows 11 fills controls with a lighter shade of the accent color on a dark
// theme and a darker one on a light theme. The palette holds 8 RGBA entries:
// light 3, 2, 1, the accent, then dark 1, 2, 3 and a complement.
static std::wstring AccentLine() {
    BYTE p[32];
    DWORD size = sizeof(p);
    wchar_t dark[8] = L"#4cc2ff";
    wchar_t light[8] = L"#0067c0";
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
            L"AccentPalette", RRF_RT_REG_BINARY, nullptr, p,
            &size) == ERROR_SUCCESS &&
        size == sizeof(p)) {
        swprintf_s(dark, L"#%02x%02x%02x", p[4], p[5], p[6]);
        swprintf_s(light, L"#%02x%02x%02x", p[16], p[17], p[18]);
    }
    return std::wstring(L"const ACCENT = { dark: '") + dark + L"', light: '" +
           light + L"' };\n";
}

static std::wstring SettingsLine() {
    std::wstring line = L"const SETTINGS = {";
    for (PCWSTR name : {L"windows11Style", L"screenshots", L"featured"}) {
        line += name;
        line += Wh_GetIntSetting(name) ? L": true, " : L": false, ";
    }
    return line + L"};\n";
}

static BOOL RunScript() {
    std::wstring script = AccentLine() + SettingsLine() + kScript;
    g_extension = g_register(script.c_str(), nullptr, nullptr);
    return g_extension != 0;
}

BOOL Wh_ModInit() {
    HMODULE exe = GetModuleHandleW(nullptr);
    auto registerExtension =
        (Register_t)GetProcAddress(exe, "WhUiExtensionRegister");
    g_unregister =
        (Unregister_t)GetProcAddress(exe, "WhUiExtensionUnregister");
    if (!registerExtension || !g_unregister) {
        Wh_Log(L"This Windhawk has no UI extension support (2.0+ needed)");
        return FALSE;
    }

    g_register = registerExtension;
    return RunScript();
}

// Closing the old script removes its page, and the new one draws it again with
// the new settings.
void Wh_ModSettingsChanged() {
    g_unregister(g_extension);
    RunScript();
}

void Wh_ModUninit() {
    if (g_extension) {
        g_unregister(g_extension);
    }
}
