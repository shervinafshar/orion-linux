// Orion: YouTube ad blocking (Settings > Privacy > "Block YouTube ads").
// Injected at document start into YouTube pages only (see youtube_adblock.cpp).
// 1. Removes ad fields from the player data, so most video ads never load.
// 2. Skips video ads that still play: jumps to their end, clicks Skip.
// 3. Hides ad slots in the feed, sidebar and player.
(function () {
    'use strict';
    if (window.__orionYoutubeAdblock) return;
    Object.defineProperty(window, '__orionYoutubeAdblock', { value: true });

    // --- 1. Player data ----------------------------------------------------
    const AD_KEYS = ['adPlacements', 'adSlots', 'playerAds', 'adBreakHeartbeatParams'];

    function prune(obj) {
        if (!obj || typeof obj !== 'object') return obj;
        try {
            for (const key of AD_KEYS) {
                if (key in obj) delete obj[key];
            }
            if (obj.playerResponse && typeof obj.playerResponse === 'object') prune(obj.playerResponse);
        } catch (e) { /* frozen or exotic object: leave it */ }
        return obj;
    }

    const originalParse = JSON.parse;
    JSON.parse = function parse() {
        return prune(originalParse.apply(this, arguments));
    };

    const originalJson = Response.prototype.json;
    Response.prototype.json = function json() {
        return originalJson.apply(this, arguments).then(prune);
    };

    // The first video's data arrives as a page global, not through JSON.parse.
    let initialPlayerResponse;
    try {
        Object.defineProperty(window, 'ytInitialPlayerResponse', {
            configurable: true,
            get() { return initialPlayerResponse; },
            set(value) { initialPlayerResponse = prune(value); },
        });
    } catch (e) { /* already defined by the page */ }

    // --- 2. Video ads that still play ---------------------------------------
    let mutedByUs = false;

    function skipVideoAd() {
        const player = document.querySelector('.html5-video-player');
        if (!player) return;
        const video = player.querySelector('video');
        if (player.classList.contains('ad-showing')) {
            if (video) {
                if (!video.muted) { video.muted = true; mutedByUs = true; }
                if (Number.isFinite(video.duration) && video.duration > 0 && video.currentTime < video.duration - 0.1) {
                    video.currentTime = video.duration;
                }
            }
            const skip = document.querySelector('.ytp-skip-ad-button, .ytp-ad-skip-button, .ytp-ad-skip-button-modern');
            if (skip) skip.click();
        } else if (mutedByUs && video) {
            video.muted = false;
            mutedByUs = false;
        }
    }
    setInterval(skipVideoAd, 250);

    // --- 3. Ad slots --------------------------------------------------------
    const CSS = `
        #masthead-ad,
        #player-ads,
        ytd-ad-slot-renderer,
        ytd-in-feed-ad-layout-renderer,
        ytd-banner-promo-renderer,
        ytd-display-ad-renderer,
        ytd-promoted-sparkles-web-renderer,
        ytd-promoted-video-renderer,
        ytd-compact-promoted-video-renderer,
        ytd-player-legacy-desktop-watch-ads-renderer,
        ytd-engagement-panel-section-list-renderer[target-id="engagement-panel-ads"],
        ytd-rich-item-renderer:has(ytd-ad-slot-renderer),
        ytd-search-pyv-renderer,
        .ytp-ad-overlay-container,
        .ytp-ad-image-overlay,
        .ytp-featured-product,
        ytm-promoted-sparkles-web-renderer,
        ytm-companion-ad-renderer,
        ad-slot-renderer {
            display: none !important;
        }
    `;

    function addStyle() {
        const style = document.createElement('style');
        style.id = 'orion-youtube-adblock';
        style.textContent = CSS;
        (document.head || document.documentElement).appendChild(style);
    }
    if (document.documentElement) addStyle();
    else document.addEventListener('DOMContentLoaded', addStyle, { once: true });
})();
