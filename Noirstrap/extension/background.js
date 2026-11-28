// Holds one WebSocket to Noirstrap (127.0.0.1 only) and routes messages to/from YouTube Music and Spotify tabs.
const PORTS = [47821, 47822, 47823];
let ws = null, open = false, portIdx = 0, retry = null;
const tabs = new Map();   // tabId -> runtime port
const last = new Map();   // tabId -> last state, replayed after a reconnect

function send(o) { if (ws && open) { try { ws.send(JSON.stringify(o)); } catch (e) {} } }

function schedule() {
  if (retry || tabs.size === 0) return;
  retry = setTimeout(() => { retry = null; connect(); }, 3000);
}

function connect() {
  if (ws) return;
  const p = PORTS[portIdx++ % PORTS.length];
  let s;
  try { s = new WebSocket('ws://127.0.0.1:' + p + '/noirstrap'); } catch (e) { schedule(); return; }
  ws = s;
  s.onopen = () => {
    open = true;
    send({ type: 'hello', version: chrome.runtime.getManifest().version, ua: navigator.userAgent });
    for (const st of last.values()) send(st);
  };
  s.onmessage = ev => {
    let m; try { m = JSON.parse(ev.data); } catch (e) { return; }
    if (m.type === 'ping') return send({ type: 'pong' });
    const port = tabs.get(m.tab);
    if (port) port.postMessage(m);
  };
  const down = () => { if (ws === s) { ws = null; open = false; schedule(); } };
  s.onclose = down;
  s.onerror = down;
}

chrome.runtime.onConnect.addListener(port => {
  if (port.name !== 'ytm' || !port.sender || !port.sender.tab) return;
  const id = port.sender.tab.id;
  tabs.set(id, port);
  port.onMessage.addListener(m => {
    m.tab = id;
    if (m.type === 'state') last.set(id, m);
    if (!ws) connect();
    send(m);
  });
  port.onDisconnect.addListener(() => {
    if (tabs.get(id) === port) { tabs.delete(id); last.delete(id); send({ type: 'gone', tab: id }); }
  });
});

setInterval(() => send({ type: 'ping' }), 20000);   // keeps the worker and the socket alive
