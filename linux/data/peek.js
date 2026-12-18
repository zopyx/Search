// Link peek: hold the configured modifier over a link and a small badge
// shows where it goes. main.c prepends window.__searchPeekModifier with the
// choice from Settings › Keyboard & Mouse ("shift", "alt", "ctrl", "super"
// or "none").
(function () {
    "use strict";
    if (window.__searchPeek) return;
    var modifier = window.__searchPeekModifier || "none";
    var click = window.__searchPeekClick || "off";
    var altShift = window.__searchPeekAltShift === true;
    var altCtrl = window.__searchPeekAltCtrl === true;
    if (modifier === "none" && click === "off" && !altShift && !altCtrl) return;
    window.__searchPeek = true;

    var box = null;

    function held(e) {
        var ok = modifier === "shift" ? e.shiftKey
            : modifier === "alt" ? e.altKey
            : modifier === "ctrl" ? e.ctrlKey
            : modifier === "super" ? e.metaKey : false;
        if (!ok) return false;
        // Only that one modifier, as the Mac's peek click wants it.
        var others = (modifier !== "shift" && e.shiftKey) || (modifier !== "alt" && e.altKey) ||
            (modifier !== "ctrl" && e.ctrlKey) || (modifier !== "super" && e.metaKey);
        return !others;
    }

    function hide() {
        if (box && box.parentNode) box.parentNode.removeChild(box);
    }

    function linkAt(target) {
        var el = target;
        while (el && el.nodeType === 1 && !(el.tagName === "A" && el.href)) el = el.parentElement;
        return el && el.tagName === "A" ? el : null;
    }

    function show(link, e) {
        if (!box) {
            box = document.createElement("div");
            box.setAttribute("data-search-peek", "");
            box.style.cssText = "position:fixed;z-index:2147483647;pointer-events:none;max-width:420px;" +
                "padding:5px 9px;border-radius:7px;font:12px/1.35 sans-serif;" +
                "overflow:hidden;text-overflow:ellipsis;white-space:nowrap;" +
                "box-shadow:0 2px 10px rgba(0,0,0,.28);background:#1c1c1c;color:#ededed;" +
                "border:1px solid #333333;";
            (document.body || document.documentElement).appendChild(box);
        }
        if (box.textContent !== link.href) box.textContent = link.href;
        var width = window.innerWidth || 0;
        var height = window.innerHeight || 0;
        var x = Math.min(e.clientX + 14, width - 440);
        var y = e.clientY + 18;
        if (x < 6) x = 6;
        if (height > 0 && y > height - 36) y = Math.max(6, e.clientY - 32);
        box.style.left = x + "px";
        box.style.top = y + "px";
    }

    document.addEventListener("mousemove", function (e) {
        if (!held(e)) {
            hide();
            return;
        }
        var link = linkAt(e.target);
        if (!link) {
            hide();
            return;
        }
        show(link, e);
    }, true);

    document.addEventListener("keyup", function (e) {
        if (!held(e)) hide();
    }, true);

    // Peek at a link: the chosen modified click (or middle click) asks the
    // app to open the target in a panel over the page instead of navigating.
    // Alt is the Linux Option: Alt+Shift-click and Alt+Ctrl-click (Option+
    // Command) work as independent, additional triggers when enabled.
    function clickMatch(e) {
        if (e.button !== 0) return false;
        if (click === "shift" && e.shiftKey && !e.altKey && !e.ctrlKey && !e.metaKey) return true;
        if (click === "alt" && e.altKey && !e.shiftKey && !e.ctrlKey && !e.metaKey) return true;
        if (click === "ctrl" && e.ctrlKey && !e.shiftKey && !e.altKey && !e.metaKey) return true;
        if (click === "super" && e.metaKey && !e.shiftKey && !e.altKey && !e.ctrlKey) return true;
        if (altShift && e.altKey && e.shiftKey && !e.ctrlKey && !e.metaKey) return true;
        if (altCtrl && e.altKey && e.ctrlKey && !e.shiftKey && !e.metaKey) return true;
        return false;
    }

    function requestPeek(link) {
        try {
            if (window.webkit && window.webkit.messageHandlers &&
                window.webkit.messageHandlers.searchpeek) {
                window.webkit.messageHandlers.searchpeek.postMessage(link.href);
            }
        } catch (err) {}
    }

    document.addEventListener("click", function (e) {
        if (!clickMatch(e)) return;
        var link = linkAt(e.target);
        if (!link) return;
        e.preventDefault();
        e.stopPropagation();
        requestPeek(link);
    }, true);

    document.addEventListener("auxclick", function (e) {
        if (click !== "middle" || e.button !== 1) return;
        var link = linkAt(e.target);
        if (!link) return;
        e.preventDefault();
        e.stopPropagation();
        requestPeek(link);
    }, true);

    document.addEventListener("mousedown", function (e) {
        if (click !== "middle" || e.button !== 1) return;
        if (linkAt(e.target)) e.preventDefault();
    }, true);

    window.addEventListener("blur", hide);
})();
