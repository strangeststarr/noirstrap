// Runs inside the Spotify web player (open.spotify.com, main world).
// Reads "Up next" from Spotify's queue panel and your playlists from the "Your Library" sidebar,
// and plays what Noirstrap asks for by pressing Spotify's own play buttons.
// It never reads cookies, tokens or account details; nothing leaves this PC except to Noirstrap on 127.0.0.1.
(() => {
  if (window.__noirstrapLink) return;
  window.__noirstrapLink = true;
  const TAG = 'noirstrap-link';

  const post = msg => window.postMessage({ tag: TAG, dir: 'state', msg }, location.origin);
  const log = m => post({ type: 'log', msg: 'spotify: ' + m });
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const txt = el => (el && (el.textContent || '').trim()) || '';
  const $ = (root, sels) => { for (const s of sels) { const e = root.querySelector(s); if (e) return e; } return null; };
  const $$ = (root, sels) => { for (const s of sels) { const e = root.querySelectorAll(s); if (e.length) return Array.from(e); } return []; };

  // ---- queue panel (only rendered while Spotify's queue view is open)
  function queuePanel() {
    return $(document, ['aside[aria-label="Queue"]', 'aside[aria-label="Cola"]', '[data-testid="queue-page"]',
                        'div[aria-label="Queue"]', '#Desktop_PanelContainer_Id [aria-label*="ueue"]']);
  }

  function rowInfo(row, i) {
    const link = $(row, ['a[data-testid="internal-track-link"]', 'a[href*="/track/"]']);
    const href = (link && link.getAttribute('href')) || '';
    const m = /\/track\/([A-Za-z0-9]+)/.exec(href);
    const title = txt($(row, ['a[data-testid="internal-track-link"] div', 'a[data-testid="internal-track-link"]', 'div[dir="auto"]']));
    const artists = Array.from(row.querySelectorAll('a[href*="/artist/"]')).map(a => txt(a)).filter(Boolean);
    let dur = '';
    for (const d of row.querySelectorAll('div, span')) { const t = txt(d); if (/^\d{1,2}:\d{2}$/.test(t) && !d.children.length) { dur = t; } }
    const img = row.querySelector('img');
    return { i, id: m ? m[1] : '', title, artist: artists.join(', '), dur, thumb: img && img.src && !img.src.startsWith('data:') ? img.src : '', cur: false };
  }

  function readQueue() {
    const panel = queuePanel();
    if (!panel) return { open: false, items: [] };
    const rows = $$(panel, ['div[data-testid="tracklist-row"]', '[role="row"]']);
    const items = [];
    rows.forEach((r, i) => { const x = rowInfo(r, i); if (x.title) items.push(x); });
    // the first row under "Now playing" is the current song
    if (items.length) items[0].cur = true;
    return { open: true, items };
  }

  // ---- library sidebar
  function readPlaylists() {
    const out = [], seen = new Set();
    // rows carry ids like "listrow-title-spotify:playlist:37i9dQZF1DXcBWIGoYBM5M"
    for (const el of document.querySelectorAll('[id^="listrow-title-spotify:"], [aria-labelledby^="listrow-title-spotify:"]')) {
      const key = el.id || el.getAttribute('aria-labelledby') || '';
      const m = /listrow-title-(spotify:(playlist|album|artist|collection|show)(:[A-Za-z0-9:]+)?)/.exec(key);
      if (!m || seen.has(m[1])) continue;
      seen.add(m[1]);
      const titleEl = document.getElementById('listrow-title-' + m[1]) || el;
      const subEl = document.getElementById('listrow-subtitle-' + m[1]);
      out.push({ id: m[1], title: txt(titleEl), sub: txt(subEl) });
    }
    if (!out.length) {   // fallback: plain links in the sidebar
      const nav = $(document, ['nav[aria-label="Main"]', '#Desktop_LeftSidebar_Id', 'nav']);
      for (const a of (nav ? nav.querySelectorAll('a[href^="/playlist/"], a[href^="/album/"], a[href="/collection/tracks"]') : [])) {
        const h = a.getAttribute('href');
        const id = h === '/collection/tracks' ? 'spotify:collection:tracks' : 'spotify:' + h.split('/')[1] + ':' + h.split('/')[2];
        if (seen.has(id)) continue;
        seen.add(id);
        out.push({ id, title: txt(a), sub: '' });
      }
    }
    return out;
  }

  function nowPlaying() {
    const w = $(document, ['[data-testid="now-playing-widget"]']);
    return w ? (w.getAttribute('aria-label') || txt(w)) : '';
  }

  let lastJson = '', lastSent = 0;
  function report(force) {
    let state;
    try {
      const q = readQueue();
      state = { type: 'state', site: 'spotify', queue: q.items, queueOpen: q.open, playlists: readPlaylists(), now: nowPlaying() };
    } catch (e) {
      state = { type: 'state', site: 'spotify', queue: [], playlists: [], error: String(e) };
    }
    const json = JSON.stringify(state);
    const now = Date.now();
    if (force || json !== lastJson || now - lastSent > 10000) { lastJson = json; lastSent = now; post(state); }
  }

  function press(el) {
    if (!el) return false;
    el.click();
    return true;
  }

  function dbl(el) {
    if (!el) return false;
    const r = el.getBoundingClientRect();
    const o = { bubbles: true, cancelable: true, view: window, clientX: r.left + 8, clientY: r.top + r.height / 2 };
    el.dispatchEvent(new MouseEvent('mousedown', o)); el.dispatchEvent(new MouseEvent('mouseup', o)); el.dispatchEvent(new MouseEvent('click', o));
    el.dispatchEvent(new MouseEvent('mousedown', o)); el.dispatchEvent(new MouseEvent('mouseup', o)); el.dispatchEvent(new MouseEvent('click', o));
    el.dispatchEvent(new MouseEvent('dblclick', o));
    return true;
  }

  async function changed(before) {
    for (let t = 0; t < 2500; t += 150) { await sleep(150); if (nowPlaying() !== before) return true; }
    return false;
  }

  async function playIndex(index, trackId) {
    const panel = queuePanel();
    if (!panel) return log('play: the queue panel is closed');
    const rows = $$(panel, ['div[data-testid="tracklist-row"]', '[role="row"]']);
    let row = rows.find(r => trackId && (r.querySelector('a[href*="/track/' + trackId + '"]'))) || rows[index];
    if (!row) return log('play: item ' + index + ' not found');
    const before = nowPlaying();
    const tries = [
      ['row-button', () => press($(row, ['button[data-testid="play-button"]', 'button[aria-label^="Play"]', 'button[aria-label^="Reproducir"]']))],
      ['double-click', () => dbl(row)],
    ];
    for (const [name, fn] of tries) {
      let did = false;
      try { did = fn(); } catch (e) { did = false; }
      if (did && await changed(before)) { log('play: ' + name + ' ok'); report(true); return; }
    }
    log('play: no method worked');
  }

  async function playPlaylist(id, shuffle) {
    log('playlist: ' + id);
    const before = nowPlaying();
    // 1) the row's own play button in Your Library
    const title = document.getElementById('listrow-title-' + id);
    const row = title && (title.closest('[role="row"]') || title.closest('li') || title.closest('[data-encore-id="listRow"]'));
    if (row) {
      const b = $(row, ['button[data-testid="play-button"]', 'button[aria-label^="Play"]', 'button[aria-label^="Reproducir"]']);
      if (b && press(b) && await changed(before)) { log('playlist: library button ok'); return; }
    }
    // 2) open it inside the app (no page reload) and press the big play button
    const parts = id.split(':');
    const path = parts[1] === 'collection' ? '/collection/tracks' : '/' + parts[1] + '/' + parts[2];
    const link = document.querySelector('a[href="' + path + '"]');
    if (link) link.click();
    else if (row) row.click();
    else { history.pushState({}, '', path); window.dispatchEvent(new PopStateEvent('popstate')); }
    for (let t = 0; t < 4000; t += 200) {
      await sleep(200);
      if (location.pathname !== path) continue;
      const big = $(document, ['[data-testid="action-bar-row"] [data-testid="play-button"]', '[data-testid="action-bar"] button[data-testid="play-button"]']);
      if (big) {
        if (shuffle) press($(document, ['[data-testid="action-bar-row"] button[aria-label*="huffle"]']));
        press(big);
        if (await changed(before)) { log('playlist: page button ok'); return; }
        break;
      }
    }
    log('playlist: no method worked');
  }

  window.addEventListener('message', e => {
    if (e.source !== window || !e.data || e.data.tag !== TAG || e.data.dir !== 'cmd') return;
    const m = e.data.msg || {};
    if (m.type === 'play') playIndex(m.index | 0, m.videoId || '');
    else if (m.type === 'playlist' && m.id) playPlaylist(String(m.id), !!m.shuffle);
    else if (m.type === 'openQueue') press($(document, ['button[data-testid="control-button-queue"]']));
    else if (m.type === 'refresh') report(true);
  });

  let pending = false;
  new MutationObserver(() => {
    if (pending) return;
    pending = true;
    setTimeout(() => { pending = false; report(false); }, 500);
  }).observe(document.documentElement, { subtree: true, childList: true });
  setInterval(() => report(false), 2000);
  setTimeout(() => report(true), 2000);
})();
