// Registers a content script for all frames, then opens a page with an iframe.
const BASE = "http://127.0.0.1:__PORT__";
const L = (m) => fetch(BASE + "/log?" + encodeURIComponent(m)).catch(() => {});
browser.runtime.onMessage.addListener((msg, s) => {
  L("CS top=" + msg.top + " frameId=" + s.frameId + " path=" + msg.path);
  return Promise.resolve({ ok: 1 });
});
(async () => {
  try {
    await browser.contentScripts.register({
      matches: ["http://127.0.0.1/*"], js: [{ file: "cs.js" }], allFrames: true, runAt: "document_idle"
    });
    await L("CS_REGISTERED");
    await browser.tabs.create({ url: BASE + "/edge.html" });
  } catch (e) { L("CS_ERROR " + e); }
})();
