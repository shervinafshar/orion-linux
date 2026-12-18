// Cancels /ads/gpt.js and /ads/ad.png, redirects /ads/analytics.js to a stub.
const BASE = "http://127.0.0.1:__PORT__";
chrome.webRequest.onBeforeRequest.addListener((d) => {
  const u = new URL(d.url);
  if (u.pathname === "/ads/analytics.js") return { redirectUrl: BASE + "/stub/analytics.js" };
  if (u.pathname.startsWith("/ads/")) return { cancel: true };
}, { urls: ["http://127.0.0.1/*"] }, ["blocking"]);
fetch(BASE + "/log?" + encodeURIComponent("BLOCKER_READY")).catch(() => {});
