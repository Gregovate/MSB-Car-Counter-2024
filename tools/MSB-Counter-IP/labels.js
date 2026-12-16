// Use the browser destination even when the other counter's firmware is installed.
// Keep the original updater, file input, drop handlers and device ID untouched.
(() => {
    'use strict';
    const ip = location.hostname;
    const station = {'192.168.3.30': 'Gate', '192.168.3.31': 'Car'}[ip];
    const update = /^\/update\/?$/.test(location.pathname);
    if (!station || location.protocol !== 'http:' || location.port ||
        (!update && location.pathname !== '/')) return;

    const prefix = ip.slice(ip.lastIndexOf('.')) + ' ' + station;
    const destination = station + ' · ' + ip;
    const label = 'Firmware update · ' + destination;
    const other = station === 'Gate' ? 'Car' : 'Gate';
    const root = document.documentElement;
    root.dataset.msbStation = station;

    function decorate() {
        const identity = document.getElementById('identity');
        if (!update && (!identity || !document.getElementById('title'))) return;

        // A short prefix stays visible in crowded tab bars. The full address
        // remains available in the tab hover card and on the control itself.
        const title = prefix + ' | ' + ip + (update ? ' | Firmware update' : ' | Files');
        if (document.title !== title) document.title = title;

        let badge = document.getElementById('msb-counter-destination');
        if (!badge) {
            badge = document.createElement(update ? 'div' : 'a');
            badge.id = 'msb-counter-destination';
            if (update) {
                badge.setAttribute('role', 'status');
                document.body.prepend(badge);
            } else {
                badge.href = '/update';
                identity.after(badge);
            }
        }

        // The label never contains a hardware ID itself, so redrawing it
        // cannot cause the mismatch warning to trigger or clear itself.
        const reported = update ? document.body.innerText : identity.textContent;
        const mismatch = reported.includes('esp' + other + 'Counter');
        const caption = label + (mismatch ? ' — ' + other + ' firmware detected' : '');
        if (badge.textContent !== caption) badge.textContent = caption;
        badge.classList.toggle('msb-mismatch', mismatch);
        if (!update) return;

        // Mark the smallest visible prompt in the branded updater. A CSS
        // caption preserves both the original click target and drag/drop.
        // If a future portal changes the prompt, the top label still works.
        const walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
        let node;
        while ((node = walk.nextNode())) {
            if (!/drag and drop here|click to select|^(?:update firmware|firmware update|upload firmware)$/i.test(node.data.trim())) continue;
            const el = node.parentElement;
            if (!el || el === document.body || el === badge ||
                el.closest('style,script,template,noscript') || !el.getClientRects().length) continue;
            if (el.dataset.msbAddress !== destination) el.dataset.msbAddress = destination;
            break;
        }
    }

    // ElegantOTA fills the UI after loading and can replace the title and
    // picker. Coalesce changes and avoid observing our own CSS attributes.
    let queued = false;
    new MutationObserver(() => {
        if (queued) return;
        queued = true;
        requestAnimationFrame(() => { queued = false; decorate(); });
    }).observe(root, {subtree: true, childList: true, characterData: true});
    decorate();
})();
