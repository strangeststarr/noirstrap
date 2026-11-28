// Isolated world: relays between the page script (page.js) and the extension worker.
(() => {
  const TAG = 'noirstrap-link';
  let port = null;
  function connect() {
    try { port = chrome.runtime.connect({ name: 'ytm' }); } catch (e) { port = null; return; }
    port.onMessage.addListener(m => window.postMessage({ tag: TAG, dir: 'cmd', msg: m }, location.origin));
    port.onDisconnect.addListener(() => { port = null; setTimeout(connect, 1000); });
  }
  connect();
  window.addEventListener('message', e => {
    if (e.source !== window || !e.data || e.data.tag !== TAG || e.data.dir !== 'state') return;
    if (!port) connect();
    try { port && port.postMessage(e.data.msg); } catch (err) { port = null; }
  });
})();
