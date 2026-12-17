// Link peek: hold the configured modifier over a link and a small badge
// shows where it goes. main.c prepends window.__searchPeekModifier with the
// choice from Settings › Keyboard & Mouse ("shift", "alt", "ctrl", "super"
// or "none").
(function () {
    "use strict";
    if (window.__searchPeek) return;
    var modifier = window.__searchPeekModifier || "none";
    if (modifier === "none") return;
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

    window.addEventListener("blur", hide);
})();
