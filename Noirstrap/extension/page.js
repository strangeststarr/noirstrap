// Runs inside the YouTube Music page (main world, so it can read the app's own element data).
// Reads the queue ("Up next") and your playlists from the sidebar, and plays what Noirstrap asks for.
// It never reads cookies or account details; nothing leaves this PC except to Noirstrap on 127.0.0.1.
(() => {
  if (window.__noirstrapLink) return;
  window.__noirstrapLink = true;
  const TAG = 'noirstrap-link';

  const post = msg => window.postMessage({ tag: TAG, dir: 'state', msg }, location.origin);
  const text = r => (r && (r.simpleText || (r.runs || []).map(x => x.text).join(''))) || '';
  const dataOf = el => (el && (el.data || (el.__data && el.__data.data))) || null;
  const q = (el, sel) => { const e = el.querySelector(sel); return e ? (e.textContent || '').trim() : ''; };

  function thumbOf(t) {
    let a = (t && t.thumbnails) || (t && t.musicThumbnailRenderer && t.musicThumbnailRenderer.thumbnail &&
                                    t.musicThumbnailRenderer.thumbnail.thumbnails) || [];
    a = a.slice().sort((x, y) => (x.width || 0) - (y.width || 0));
    const pick = a.find(x => (x.width || 0) >= 60) || a[a.length - 1];
    let u = pick ? pick.url : '';
    if (u.startsWith('//')) u = 'https:' + u;
    return u;
  }

  // Queue items, in order. Song/video "counterpart" twins are hidden duplicates: skip them.
  function queueEls() {
    const seen = new Set(), out = [];
    for (const el of document.querySelectorAll('ytmusic-player-queue-item')) {
      if (seen.has(el) || el.closest('#counterpart-renderer')) continue;
      seen.add(el);
      out.push(el);
    }
    return out;
  }

  function isCurrent(el, d) {
    if (d && d.selected) return true;
    if (el.hasAttribute('selected')) return true;
    const st = el.getAttribute('play-button-state');
    return !!st && st !== 'default';
  }

  function readQueue() {
    return queueEls().map((el, i) => {
      const d = dataOf(el) || {};
      const img = el.querySelector('img');
      return {
        i,
        id: d.videoId || '',
        title: text(d.title) || q(el, '.song-title'),
        artist: text(d.shortBylineText) || text(d.longBylineText) || q(el, '.byline'),
        dur: text(d.lengthText) || q(el, '.duration'),
        thumb: thumbOf(d.thumbnail) || (img && img.src && !img.src.startsWith('data:') ? img.src : ''),
        cur: isCurrent(el, d)
      };
    }).filter(x => x.title);
  }

  function readPlaylists() {
    const out = [], seen = new Set();
    for (const el of document.querySelectorAll('ytmusic-guide-entry-renderer')) {
      const d = dataOf(el) || {};
      const ep = d.navigationEndpoint || {};
      const bid = (ep.browseEndpoint && ep.browseEndpoint.browseId) || '';
      if (!bid.startsWith('VL')) continue;
      const id = bid.slice(2);
      if (seen.has(id)) continue;
      seen.add(id);
      out.push({ id, title: text(d.formattedTitle) || q(el, '.title') || (el.textContent || '').trim(), sub: text(d.formattedSubtitle) || q(el, '.subtitle') });
    }
    if (!out.length) {   // fallback: plain links in the sidebar
      for (const a of document.querySelectorAll('ytmusic-guide-renderer a[href*="list="]')) {
        const m = /[?&]list=([^&]+)/.exec(a.getAttribute('href') || '');
        if (!m || seen.has(m[1])) continue;
        seen.add(m[1]);
        out.push({ id: decodeURIComponent(m[1]), title: (a.textContent || '').trim(), sub: '' });
      }
    }
    return out;
  }

  let lastJson = '', lastSent = 0;
  function report(force) {
    let state;
    try {
      state = { type: 'state', site: 'ytmusic', queue: readQueue(), playlists: readPlaylists(),
                guide: document.querySelectorAll('ytmusic-guide-entry-renderer').length };
    } catch (e) {
      state = { type: 'state', site: 'ytmusic', queue: [], playlists: [], error: String(e) };
    }
    const json = JSON.stringify(state);
    const now = Date.now();
    if (force || json !== lastJson || now - lastSent > 10000) {
      lastJson = json; lastSent = now;
      post(state);
    }
  }

  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const log = m => post({ type: 'log', msg: m });

  // Several ways to start a queue item; each is checked before trying the next one.
  async function playIndex(index, videoId) {
    const pick = () => {
      const els = queueEls();
      return (videoId && els.find(e => (dataOf(e) || {}).videoId === videoId)) || els[index];
    };
    let el = pick();
    if (!el) return log('play: item ' + index + ' not found');
    // The pick is marked selected within ~200 ms when a method works; give it up to 2.5 s.
    const ok = async () => {
      for (let t = 0; t < 2500; t += 150) {
        await sleep(150);
        const e = pick();
        if (e && isCurrent(e, dataOf(e))) return true;
      }
      return false;
    };
    const adShowing = () => { const p = document.getElementById('movie_player'); return !!(p && p.classList.contains('ad-showing')); };
    const tries = [
      ['play-button', () => { const b = el.querySelector('ytmusic-play-button-renderer'); if (!b) return false; b.click(); return true; }],
      ['item-click', () => { const s = el.querySelector('.song-info') || el.querySelector('.song-title') || el; s.click(); return true; }],
      ['queue-store', () => { const qe = document.querySelector('ytmusic-player-queue'); if (!qe || typeof qe.dispatch !== 'function') return false; qe.dispatch({ type: 'SET_INDEX', payload: index }); return true; }],
    ];
    for (const [name, fn] of tries) {
      let did = false;
      try { did = fn(); } catch (e) { did = false; }
      if (did && await ok()) { log('play: ' + name + ' ok'); report(true); return; }
      el = pick() || el;
    }
    if (adShowing()) return log('play: an ad is playing, YouTube Music ignores the queue until it ends');
    // Last resort: open the song inside the same playlist (reloads the page, keeps the queue's list)
    const d = dataOf(el) || {};
    const we = (d.navigationEndpoint && d.navigationEndpoint.watchEndpoint) || {};
    if (d.videoId) {
      log('play: falling back to navigation');
      location.assign('https://music.youtube.com/watch?v=' + encodeURIComponent(d.videoId) +
                      (we.playlistId ? '&list=' + encodeURIComponent(we.playlistId) : ''));
    } else log('play: no method worked');
  }

  function playPlaylist(id, shuffle) {
    log('playlist: ' + id);
    location.assign('https://music.youtube.com/watch?list=' + encodeURIComponent(id) + (shuffle ? '&shuffle=1' : ''));
  }

  window.addEventListener('message', e => {
    if (e.source !== window || !e.data || e.data.tag !== TAG || e.data.dir !== 'cmd') return;
    const m = e.data.msg || {};
    if (m.type === 'play') playIndex(m.index | 0, m.videoId || '');
    else if (m.type === 'playlist' && m.id) playPlaylist(String(m.id), !!m.shuffle);
    else if (m.type === 'refresh') report(true);
  });

  // Report on changes (throttled) and every couple of seconds
  let pending = false;
  new MutationObserver(() => {
    if (pending) return;
    pending = true;
    setTimeout(() => { pending = false; report(false); }, 400);
  }).observe(document.documentElement, { subtree: true, childList: true, attributes: true, attributeFilter: ['selected', 'play-button-state'] });
  setInterval(() => report(false), 2000);
  setTimeout(() => report(true), 1500);
})();
