// Registers a content script for all frames, then opens a page with an iframe.
// The page is opened only in the test phase that checks content scripts (the server's
// /phase.txt says "cs"), so other phases start with no tab opened by this extension.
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
    const phase = (await (await fetch(BASE + "/phase.txt", { cache: "no-store" })).text()).trim();
    if (phase === "cs") await browser.tabs.create({ url: BASE + "/edge.html" });
    else L("CS_NO_TAB phase=" + phase);
  } catch (e) { L("CS_ERROR " + e); }
})();
