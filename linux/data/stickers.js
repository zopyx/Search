// Sticker packs for the blank new tab (the Mac Themes › Stickers side).
//
// Ten packs, drawn in code on a canvas: a sticker is a few layers in a unit
// square around the origin, the die-cut white edge and a soft shadow come
// from the layers themselves. Scattered with a fixed seed, slightly tilted,
// and kept clear of the middle where the address field sits.
//
// Inlined into the search://newtab page (see newtab_page_html in main.c).
// window.SearchStickers is the test surface (paint, paintCanvas, packs).
(function () {
  'use strict';
  if (typeof window === 'undefined' || window.__searchStickersInit) return;
  window.__searchStickersInit = true;

  var TAU = Math.PI * 2;

  // MARK: path helpers (paths are added to the current canvas path)

  function disc(ctx, x, y, r) {
    ctx.moveTo(x + r, y);
    ctx.arc(x, y, r, 0, TAU);
  }
  function oval(ctx, x, y, rx, ry) {
    ctx.moveTo(x + rx, y);
    ctx.ellipse(x, y, rx, ry, 0, 0, TAU);
  }
  function rbox(ctx, x, y, w, h, r) {
    var l = x - w / 2, t = y - h / 2, ri = x + w / 2, b = y + h / 2;
    var rr = r || 0;
    if (rr > w / 2) rr = w / 2;
    if (rr > h / 2) rr = h / 2;
    ctx.moveTo(l + rr, t);
    ctx.lineTo(ri - rr, t);
    ctx.quadraticCurveTo(ri, t, ri, t + rr);
    ctx.lineTo(ri, b - rr);
    ctx.quadraticCurveTo(ri, b, ri - rr, b);
    ctx.lineTo(l + rr, b);
    ctx.quadraticCurveTo(l, b, l, b - rr);
    ctx.lineTo(l, t + rr);
    ctx.quadraticCurveTo(l, t, l + rr, t);
    ctx.closePath();
  }
  function poly(ctx, v, closed) {
    for (var i = 0; i + 1 < v.length; i += 2) {
      if (i === 0) ctx.moveTo(v[i], v[i + 1]);
      else ctx.lineTo(v[i], v[i + 1]);
    }
    if (closed !== false) ctx.closePath();
  }
  function arcP(ctx, x, y, r, a, b, close) {
    var a0 = a * Math.PI / 180, a1 = b * Math.PI / 180;
    ctx.moveTo(x + r * Math.cos(a0), y + r * Math.sin(a0));
    ctx.arc(x, y, r, a0, a1, false);
    if (close) ctx.closePath();
  }
  function star(ctx, n, outer, inner, cx, cy) {
    cx = cx || 0;
    cy = cy || 0;
    for (var k = 0; k < n * 2; k++) {
      var a = -Math.PI / 2 + k * Math.PI / n;
      var r = k % 2 === 0 ? outer : inner;
      var x = cx + r * Math.cos(a), y = cy + r * Math.sin(a);
      if (k === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.closePath();
  }
  function sparkle(ctx, cx, cy, k) {
    var d = 0.13 * k;
    ctx.moveTo(cx, cy - k);
    ctx.quadraticCurveTo(cx + d, cy - d, cx + k, cy);
    ctx.quadraticCurveTo(cx + d, cy + d, cx, cy + k);
    ctx.quadraticCurveTo(cx - d, cy + d, cx - k, cy);
    ctx.quadraticCurveTo(cx - d, cy - d, cx, cy - k);
    ctx.closePath();
  }
  function rays(ctx, n, r0, r1) {
    for (var k = 0; k < n; k++) {
      var a = k * TAU / n;
      ctx.moveTo(r0 * Math.cos(a), r0 * Math.sin(a));
      ctx.lineTo(r1 * Math.cos(a), r1 * Math.sin(a));
    }
  }
  function rectPath(ctx, x, y, w, h) {
    ctx.moveTo(x, y);
    ctx.lineTo(x + w, y);
    ctx.lineTo(x + w, y + h);
    ctx.lineTo(x, y + h);
    ctx.closePath();
  }

  // Path builders: return a function that adds a subpath to ctx.
  function J() {
    var fns = Array.prototype.slice.call(arguments);
    return function (ctx) { for (var i = 0; i < fns.length; i++) fns[i](ctx); };
  }
  function D(x, y, r) { return function (ctx) { disc(ctx, x, y, r); }; }
  function O(x, y, rx, ry) { return function (ctx) { oval(ctx, x, y, rx, ry); }; }
  function B(x, y, w, h, r) { return function (ctx) { rbox(ctx, x, y, w, h, r || 0); }; }
  function P(v, closed) { return function (ctx) { poly(ctx, v, closed); }; }
  function A(x, y, r, a, b, close) { return function (ctx) { arcP(ctx, x, y, r, a, b, close); }; }
  function ST(n, outer, inner, cx, cy) { return function (ctx) { star(ctx, n, outer, inner, cx || 0, cy || 0); }; }
  function SP(cx, cy, k) { return function (ctx) { sparkle(ctx, cx, cy, k); }; }
  function RY(n, r0, r1) { return function (ctx) { rays(ctx, n, r0, r1); }; }
  function RC(x, y, w, h) { return function (ctx) { rectPath(ctx, x, y, w, h); }; }

  // Layers: a path, a colour (palette index; -1 ink, -2 white, -3 pack ground)
  // and a line width (0 fills).
  function F(p, c) { return { c: c, w: 0, p: p }; }
  function S(p, c, w) { return { c: c, w: w === undefined ? 0.1 : w, p: p }; }

  function ringHalf(front) {
    return function (ctx) {
      var a0 = (front ? 0 : 180) * Math.PI / 180;
      var a1 = (front ? 180 : 360) * Math.PI / 180;
      var rx = 1.05, ry = 0.3, rot = -0.4;
      var x = rx * Math.cos(a0), y = ry * Math.sin(a0);
      var px = x * Math.cos(rot) - y * Math.sin(rot);
      var py = x * Math.sin(rot) + y * Math.cos(rot);
      ctx.moveTo(px, py);
      ctx.ellipse(0, 0, rx, ry, rot, a0, a1, false);
    };
  }

  // MARK: packs

  // Ground colour and the colours its stickers are made of.
  function look(ground, palette) { return { ground: ground, palette: palette }; }

  function space() {
    return [
      [S(ringHalf(false), 1, 0.13), F(D(0, 0, 0.62), 0), S(A(0, 0, 0.45, 200, 300), 3, 0.08), S(ringHalf(true), 1, 0.13)],
      [F(P([-0.2, 0.55, 0, 1.1, 0.2, 0.55]), 1), F(P([-0.35, 0.6, -0.35, -0.2, 0, -1, 0.35, -0.2, 0.35, 0.6]), -2),
       F(P([-0.35, 0.15, -0.75, 0.75, -0.35, 0.6]), 4), F(P([0.35, 0.15, 0.75, 0.75, 0.35, 0.6]), 4),
       F(P([-0.35, -0.2, 0, -1, 0.35, -0.2]), 4), F(D(0, 0, 0.2), 2), S(D(0, 0, 0.2), 0, 0.06)],
      [F(D(0, 0, 0.85), -2), S(D(0, 0, 0.85), 0, 0.1), F(B(0, 0.05, 1.1, 0.7, 0.3), 0),
       F(O(-0.3, -0.12, 0.2, 0.1), 2), F(D(-0.95, 0.1, 0.12), 1), F(D(0.95, 0.1, 0.12), 1)],
      [F(ST(5, 1, 0.45), 1), F(D(-0.15, -0.1, 0.07), -1), F(D(0.15, -0.1, 0.07), -1)],
      [F(P([0.05, -0.6, 0.6, -0.05, -0.9, 0.9]), 1), S(P([-0.2, 0.2, 0.3, -0.3], false), 3, 0.08),
       F(D(0.35, -0.35, 0.38), 4)],
      [F(A(0, -0.1, 0.45, 180, 360, true), 2), F(O(0, 0.15, 0.95, 0.3), 0), F(D(-0.5, 0.2, 0.07), 1),
       F(D(0, 0.28, 0.07), 1), F(D(0.5, 0.2, 0.07), 1)]
    ];
  }

  function roadTrip() {
    return [
      [F(B(0, 0.05, 1.8, 0.95, 0.28), 0), F(B(0, 0.32, 1.8, 0.4, 0.14), 1), F(B(-0.4, -0.15, 0.55, 0.38, 0.08), -2),
       F(B(0.35, -0.15, 0.45, 0.38, 0.08), -2), F(D(-0.55, 0.56, 0.22), -1), F(D(0.55, 0.56, 0.22), -1),
       F(D(-0.55, 0.56, 0.08), -2), F(D(0.55, 0.56, 0.08), -2)],
      [F(D(0, -0.25, 0.6), 2), F(P([-0.5, 0.05, 0, 0.95, 0.5, 0.05]), 2), F(D(0, -0.25, 0.22), -2)],
      [F(B(0, 0.7, 0.12, 0.9), 4), F(P([0, -0.95, 0.8, -0.2, 0, 0.55, -0.8, -0.2]), 1),
       S(P([-0.3, -0.05, 0, -0.4, 0.3, -0.05], false), -1, 0.13)],
      [F(D(0, 0, 0.5), 1), S(RY(8, 0.7, 0.97), 1, 0.15)],
      [F(B(0, 0.1, 0.42, 1.6, 0.21), 3), S(P([-0.2, 0.2, -0.6, 0.2, -0.6, -0.25], false), 3, 0.2),
       S(P([0.2, -0.05, 0.6, -0.05, 0.6, -0.5], false), 3, 0.2), F(B(0, 0.88, 0.7, 0.3, 0.06), 2)],
      [F(B(0, 0.1, 1.0, 1.3, 0.12), 2), S(P([-0.35, -0.55, -0.35, -0.85, 0.1, -0.85, 0.1, -0.55], false), 2, 0.12),
       F(P([0.3, -0.5, 0.55, -0.9, 0.75, -0.8, 0.6, -0.5]), 2),
       S(P([-0.3, -0.2, 0.3, 0.5], false), -2, 0.12), S(P([0.3, -0.2, -0.3, 0.5], false), -2, 0.12)]
    ];
  }

  function ocean() {
    var wave = function (ctx) {
      ctx.moveTo(-0.95, 0.65);
      ctx.bezierCurveTo(-0.95, -0.1, -0.4, -0.85, 0.15, -0.85);
      ctx.bezierCurveTo(0.6, -0.9, 0.9, -0.55, 0.7, -0.2);
      ctx.quadraticCurveTo(0.6, -0.5, 0.3, -0.4);
      ctx.quadraticCurveTo(0.1, -0.1, 0.4, 0.2);
      ctx.lineTo(0.95, 0.65);
      ctx.closePath();
    };
    var ribs = function (ctx) {
      for (var k = 1; k <= 5; k++) {
        var a = (180 + k * 30) * Math.PI / 180;
        ctx.moveTo(0, 0.35);
        ctx.lineTo(0.85 * Math.cos(a), 0.35 + 0.85 * Math.sin(a));
      }
    };
    return [
      [F(wave, 0), S(P([-0.75, 0.4, -0.3, 0.25, 0.1, 0.4, 0.55, 0.28, 0.85, 0.42], false), -2, 0.1)],
      [F(A(0, 0.35, 0.9, 180, 360, true), 1), F(B(0, 0.5, 0.45, 0.3, 0.1), 1), S(ribs, -2, 0.07)],
      [F(O(-0.1, 0, 0.7, 0.45), 3), F(P([0.5, 0, 0.95, -0.4, 0.95, 0.4]), 3),
       F(P([-0.1, -0.4, 0.1, -0.78, 0.3, -0.38]), 4), F(D(-0.5, -0.1, 0.09), -2), F(D(-0.5, -0.1, 0.045), -1),
       S(P([0.1, -0.35, 0.1, 0.35], false), -2, 0.08)],
      [S(D(0, -0.72, 0.17), 4, 0.1), S(P([0, -0.55, 0, 0.8], false), 4, 0.14),
       S(P([-0.4, -0.3, 0.4, -0.3], false), 4, 0.14), S(A(0, 0.1, 0.75, 20, 160), 4, 0.14)],
      [F(P([-0.3, 0.9, -0.2, -0.5, 0.2, -0.5, 0.3, 0.9]), -2), F(P([-0.27, 0.35, -0.24, 0, 0.24, 0, 0.27, 0.35]), 1),
       F(B(0, -0.55, 0.6, 0.1), 4), F(B(0, -0.75, 0.3, 0.25), 2), F(P([-0.25, -0.88, 0, -1.08, 0.25, -0.88]), 4),
       F(B(0, 0.93, 0.8, 0.14, 0.05), 4)],
      [F(ST(5, 1, 0.5), 1), F(D(0, 0, 0.1), 2), F(D(0, -0.5, 0.06), 2), F(D(0.45, -0.15, 0.06), 2),
       F(D(0.28, 0.4, 0.06), 2), F(D(-0.28, 0.4, 0.06), 2), F(D(-0.45, -0.15, 0.06), 2)]
    ];
  }

  function jungle() {
    var banana = function (ctx) {
      ctx.moveTo(-0.85, -0.3);
      ctx.quadraticCurveTo(0, 1.2, 0.85, -0.6);
      ctx.quadraticCurveTo(0, 0.45, -0.85, -0.3);
    };
    var beak = function (ctx) {
      ctx.moveTo(-0.1, -0.6);
      ctx.quadraticCurveTo(0.8, -0.7, 0.95, 0.1);
      ctx.quadraticCurveTo(0.5, 0.5, -0.1, 0.25);
      ctx.closePath();
    };
    var petals = function (ctx) {
      for (var k = 0; k < 5; k++) {
        var a = k * TAU / 5 - Math.PI / 2;
        disc(ctx, 0.55 * Math.cos(a), 0.55 * Math.sin(a), 0.4);
      }
    };
    return [
      [S(P([0, 0.2, 0, 1], false), 1, 0.12), F(D(0, -0.05, 0.9), 0),
       F(P([-1, -0.35, -0.35, -0.05, -1, 0.05]), -3), F(P([1, -0.35, 0.35, -0.05, 1, 0.05]), -3),
       F(P([-0.95, 0.35, -0.3, 0.2, -0.75, 0.6]), -3), F(P([0.95, 0.35, 0.3, 0.2, 0.75, 0.6]), -3),
       S(P([0, 0.7, 0, -0.8], false), 1, 0.07)],
      [F(P([-0.2, 0.7, -0.5, 1.1, 0.05, 1.05, 0.2, 0.7]), 2), F(O(0, 0.1, 0.55, 0.8), 3),
       F(O(-0.18, 0.2, 0.3, 0.5), 4), F(D(0.15, -0.65, 0.36), 3),
       F(P([0.45, -0.72, 0.85, -0.55, 0.45, -0.42]), 2), F(D(0.22, -0.72, 0.09), -2), F(D(0.24, -0.72, 0.04), -1)],
      [F(banana, 2), F(D(-0.85, -0.3, 0.07), -1), F(D(0.85, -0.6, 0.07), -1)],
      [F(D(-0.4, 0, 0.6), -1), F(D(-0.35, 0.12, 0.3), -2), F(beak, 2),
       S(P([0, -0.2, 0.9, 0], false), 3, 0.1), F(D(-0.3, -0.2, 0.12), -2), F(D(-0.28, -0.2, 0.06), -1)],
      [F(petals, 3), F(D(0, 0, 0.6), 3), F(D(0, 0, 0.3), 2)],
      [F(P([-0.4, -0.3, -0.3, -0.95, -0.1, -0.45]), 0), F(P([-0.1, -0.4, 0, -1.05, 0.1, -0.4]), 0),
       F(P([0.1, -0.45, 0.3, -0.95, 0.4, -0.3]), 0), F(O(0, 0.3, 0.5, 0.68), 2),
       S(P([-0.35, 0, 0.35, 0.7, -0.4, 0.35, 0.4, 0.05, -0.1, -0.2, 0.1, 0.95], false), 3, 0.06)]
    ];
  }

  function streetFood() {
    var noodles = function (ctx) {
      for (var k = 0; k < 4; k++) {
        var y = -0.35 + k * 0.12;
        ctx.moveTo(-0.7, y);
        ctx.quadraticCurveTo(-0.35, y - 0.25, 0, y);
        ctx.quadraticCurveTo(0.35, y + 0.25, 0.7, y);
      }
    };
    var chilli = function (ctx) {
      ctx.moveTo(-0.7, -0.7);
      ctx.quadraticCurveTo(0.6, -0.8, 0.9, 0.9);
      ctx.quadraticCurveTo(-0.2, 0.5, -0.7, -0.7);
    };
    var steam = function (ctx) {
      ctx.moveTo(-0.15, -0.55);
      ctx.quadraticCurveTo(-0.4, -0.75, -0.15, -0.95);
      ctx.moveTo(0.2, -0.55);
      ctx.quadraticCurveTo(-0.05, -0.75, 0.2, -0.95);
    };
    return [
      [F(D(-0.6, -0.12, 0.22), 3), F(D(-0.2, -0.28, 0.25), 1), F(D(0.25, -0.25, 0.25), 3),
       F(D(0.65, -0.12, 0.2), 1), F(A(0, -0.1, 0.95, 0, 180, true), 2), S(A(0, -0.1, 0.7, 30, 150), 0, 0.07)],
      [F(O(0, -0.1, 0.8, 0.45), 2), S(noodles, 0, 0.05), S(P([0.2, -0.2, 0.8, -0.95], false), 4, 0.07),
       S(P([0.35, -0.2, 0.95, -0.8], false), 4, 0.07), F(A(0, 0, 0.9, 0, 180, true), 1)],
      [F(P([-0.55, -0.4, 0.55, -0.4, 0.4, 0.8, -0.4, 0.8]), 0), S(A(0.55, 0.15, 0.3, 270, 450), 0, 0.1),
       F(O(0, -0.4, 0.55, 0.12), 4), S(steam, 4, 0.07)],
      [F(A(0, 0.35, 0.9, 180, 360, true), 2), F(B(0, 0.4, 1.8, 0.1, 0.05), 2),
       S(P([-0.4, -0.3, -0.3, -0.05, -0.1, -0.5, -0.05, -0.05, 0.15, -0.55, 0.2, -0.05, 0.4, -0.4, 0.45, -0.05], false), 4, 0.05)],
      [F(chilli, 1), F(P([-0.7, -0.7, -0.95, -0.95, -0.5, -0.85]), 3)],
      [F(B(0, 0.8, 0.18, 0.5), 4), F(B(0, -0.15, 0.8, 1.3, 0.4), 1), S(P([-0.2, -0.5, -0.2, -0.1], false), -2, 0.1)]
    ];
  }

  function retroTech() {
    var heart = ['-XX-XX-', 'XXXXXXX', 'XXXXXXX', '-XXXXX-', '--XXX--', '---X---'];
    var pixels = function (ctx) {
      for (var row = 0; row < heart.length; row++) {
        for (var col = 0; col < heart[row].length; col++) {
          if (heart[row].charAt(col) === 'X')
            rectPath(ctx, -0.98 + col * 0.28, -0.84 + row * 0.28, 0.28, 0.28);
        }
      }
    };
    return [
      [F(B(0, 0, 1.7, 1.7, 0.1), 0), F(B(0.15, -0.65, 0.9, 0.5, 0.04), 4), F(B(0.35, -0.65, 0.16, 0.3), -2),
       F(B(0, 0.5, 1.2, 0.7, 0.05), -2), S(P([-0.4, 0.35, 0.4, 0.35], false), 4, 0.06),
       S(P([-0.4, 0.6, 0.2, 0.6], false), 4, 0.06)],
      [F(B(0, 0, 1.9, 1.2, 0.12), 1), F(B(0, -0.15, 1.5, 0.6, 0.06), -2), F(D(-0.4, -0.15, 0.18), 4),
       F(D(0.4, -0.15, 0.18), 4), F(B(0, 0.5, 0.9, 0.3, 0.1), 4)],
      [F(B(0, 0.65, 1.5, 0.5, 0.15), 3), S(P([0, 0.5, 0, -0.3], false), 4, 0.16), F(D(0, -0.5, 0.38), 1),
       F(D(-0.5, 0.62, 0.1), 2), F(D(0.5, 0.62, 0.1), 2)],
      [F(B(0, 0.8, 1.0, 0.2, 0.06), 0), F(B(0, -0.05, 1.8, 1.4, 0.25), 0), F(B(-0.1, -0.05, 1.3, 1.0, 0.2), -1),
       S(P([-0.6, -0.25, -0.35, -0.05, -0.6, 0.15], false), 2, 0.07),
       S(P([-0.25, 0.2, 0.05, 0.2], false), 2, 0.07), F(D(0.75, -0.3, 0.1), 2), F(D(0.75, 0, 0.1), 2)],
      [F(pixels, 1), F(RC(-0.7, -0.7, 0.28, 0.28), -2)],
      [F(B(0, 0, 1.8, 0.9, 0.4), 3), S(P([-0.6, 0, -0.2, 0], false), 4, 0.12),
       S(P([-0.4, -0.2, -0.4, 0.2], false), 4, 0.12), F(D(0.3, 0.1, 0.12), 1), F(D(0.6, -0.1, 0.12), 2)]
    ];
  }

  function weather() {
    var flake = function (ctx) {
      for (var k = 0; k < 6; k++) {
        var a = k * Math.PI / 3;
        var c = Math.cos(a), sn = Math.sin(a);
        ctx.moveTo(0, 0);
        ctx.lineTo(0.95 * c, 0.95 * sn);
        var sides = [-1, 1];
        for (var j = 0; j < sides.length; j++) {
          var b = a + sides[j] * Math.PI / 5;
          ctx.moveTo(0.6 * c, 0.6 * sn);
          ctx.lineTo(0.6 * c + 0.3 * Math.cos(b), 0.6 * sn + 0.3 * Math.sin(b));
        }
      }
    };
    var cloud = function (ctx) {
      disc(ctx, -0.5, 0.1, 0.42);
      disc(ctx, 0, -0.2, 0.55);
      disc(ctx, 0.5, 0.1, 0.42);
      rbox(ctx, 0, 0.36, 1.84, 0.52, 0.26);
    };
    return [
      [F(cloud, 0)],
      [F(P([0.15, -1, -0.6, 0.15, -0.1, 0.15, -0.3, 1, 0.6, -0.2, 0.05, -0.2]), 1)],
      [S(A(0, 0.5, 0.9, 180, 360), 3, 0.2), S(A(0, 0.5, 0.7, 180, 360), 1, 0.2),
       S(A(0, 0.5, 0.5, 180, 360), 0, 0.2), F(O(-0.8, 0.5, 0.2, 0.14), -2), F(O(0.8, 0.5, 0.2, 0.14), -2)],
      [F(A(0, 0, 0.95, 180, 360, true), 3), S(P([0, -0.95, -0.35, 0], false), -2, 0.06),
       S(P([0, -0.95, 0.35, 0], false), -2, 0.06), S(P([0, 0, 0, 0.7], false), 4, 0.1),
       S(A(-0.2, 0.7, 0.2, 0, 180), 4, 0.1)],
      [S(flake, 0, 0.12)],
      [F(D(0, 0, 0.5), 1), S(RY(8, 0.7, 0.97), 1, 0.15)]
    ];
  }

  function music() {
    var mic = function (ctx) { disc(ctx, 0, -0.4, 0.4); };
    var grid = function (ctx) {
      ctx.moveTo(-0.35, -0.4);
      ctx.lineTo(0.35, -0.4);
      ctx.moveTo(0, -0.78);
      ctx.lineTo(0, -0.02);
    };
    var pick = function (ctx) {
      ctx.moveTo(0, 0.95);
      ctx.bezierCurveTo(-0.5, 0.55, -0.9, 0, -0.85, -0.55);
      ctx.quadraticCurveTo(0, -1, 0.85, -0.55);
      ctx.bezierCurveTo(0.9, 0, 0.5, 0.55, 0, 0.95);
      ctx.closePath();
    };
    return [
      [F(D(0, 0, 0.95), 4), S(D(0, 0, 0.72), 1, 0.04), S(D(0, 0, 0.58), 1, 0.04),
       F(D(0, 0, 0.35), 0), F(D(0, 0, 0.06), -3)],
      [S(A(0, 0.05, 0.75, 180, 360), 1, 0.14), F(B(-0.78, 0.25, 0.4, 0.65, 0.15), 0),
       F(B(0.78, 0.25, 0.4, 0.65, 0.15), 0)],
      [S(P([-0.22, 0.6, -0.22, -0.6], false), 1, 0.1), S(P([0.68, 0.4, 0.68, -0.8], false), 1, 0.1),
       F(P([-0.22, -0.6, 0.68, -0.8, 0.68, -0.55, -0.22, -0.35]), 1), F(D(-0.45, 0.6, 0.25), 1),
       F(D(0.45, 0.4, 0.25), 1)],
      [F(B(0, 0, 1.2, 1.8, 0.15), 4), F(D(0, 0.35, 0.42), 0), F(D(0, 0.35, 0.15), 2),
       F(D(0, -0.5, 0.2), 0)],
      [F(pick, 2), S(A(0, -0.1, 0.5, 200, 280), -2, 0.08)],
      [F(P([-0.18, -0.1, 0.18, -0.1, 0.1, 0.95, -0.1, 0.95]), 4), F(mic, 1), S(grid, -2, 0.06)]
    ];
  }

  function wonders() {
    var dome = function (ctx) {
      ctx.moveTo(-0.45, 0.2);
      ctx.bezierCurveTo(-0.95, -0.2, -0.2, -0.55, 0, -0.85);
      ctx.bezierCurveTo(0.2, -0.55, 0.95, -0.2, 0.45, 0.2);
      ctx.closePath();
    };
    var tiers = [];
    for (var k = 0; k < 3; k++) {
      var yb = 0.8 - k * 0.55, sh = 0.2 * k;
      tiers.push(F(B(0, yb - 0.1, 0.8 - 0.2 * k, 0.3), 5));
      tiers.push(F(P([-(0.95 - sh), yb - 0.18, 0.95 - sh, yb - 0.18, 0.7 - sh, yb - 0.42, -(0.7 - sh), yb - 0.42]), 1));
    }
    tiers.push(S(P([0, -0.75, 0, -1.02], false), 4, 0.08));
    var arch = function (ctx) {
      ctx.moveTo(-0.95, 0.9);
      ctx.lineTo(-0.95, -0.1);
      ctx.arc(0, -0.1, 0.95, Math.PI, TAU, false);
      ctx.lineTo(0.95, 0.9);
      ctx.closePath();
    };
    var opening = function (ctx) {
      ctx.moveTo(-0.45, 0.9);
      ctx.lineTo(-0.45, 0);
      ctx.arc(0, 0, 0.45, Math.PI, TAU, false);
      ctx.lineTo(0.45, 0.9);
      ctx.closePath();
    };
    var blades = function (ctx) {
      for (var i = 0; i < 4; i++) {
        var a = i * Math.PI / 2 + 0.5;
        ctx.moveTo(0, -0.25);
        ctx.lineTo(0.9 * Math.cos(a), -0.25 + 0.9 * Math.sin(a));
      }
    };
    return [
      [F(P([-0.95, 0.7, 0, -0.8, 0.95, 0.7]), 0), F(P([0, -0.8, 0.95, 0.7, 0.2, 0.7]), 5)],
      [F(B(-0.55, 0.15, 0.16, 1.4), 1), F(B(0.55, 0.15, 0.16, 1.4), 1),
       F(P([-1, -0.6, 1, -0.6, 0.8, -0.38, -0.8, -0.38]), 1), F(B(0, -0.15, 1.4, 0.14), 1),
       F(B(0, -0.64, 2, 0.1), -1)],
      [F(B(0, 0.55, 0.6, 0.8), 0), F(dome, 2), S(P([0, -0.85, 0, -1.08], false), 1, 0.08),
       F(A(0, 0.9, 0.16, 180, 360, true), 4)],
      [F(arch, 3), F(opening, -3), F(P([-0.12, -1.04, 0.12, -1.04, 0.1, -0.6, -0.1, -0.6]), 0)],
      tiers,
      [F(P([-0.3, 0.9, -0.2, -0.1, 0.2, -0.1, 0.3, 0.9]), 3), F(P([-0.25, -0.1, 0, -0.38, 0.25, -0.1]), 1),
       S(blades, 1, 0.2), F(D(0, -0.25, 0.1), 4)]
    ];
  }

  function search() {
    return [
      [F(D(-0.15, -0.15, 0.55), -2), S(D(-0.15, -0.15, 0.55), 0, 0.2), S(P([0.25, 0.25, 0.9, 0.9], false), 1, 0.26),
       S(A(-0.15, -0.15, 0.35, 200, 260), -2, 0.07)],
      [F(B(0.3, -0.3, 1.2, 1.0, 0.12), 2), F(B(-0.2, 0.15, 1.3, 1.1, 0.12), 0),
       F(B(-0.65, -0.55, 0.6, 0.25, 0.1), 0), S(P([-0.7, 0, 0.1, 0], false), -2, 0.09),
       S(P([-0.7, 0.3, -0.1, 0.3], false), -2, 0.09)],
      [F(P([-0.5, -0.9, -0.5, 0.7, -0.15, 0.35, 0.15, 0.95, 0.4, 0.85, 0.1, 0.25, 0.6, 0.25]), -1)],
      [F(B(0, 0.1, 1.7, 1.6, 0.3), 5), F(B(0, -0.05, 1.7, 1.5, 0.3), -2), S(P([0.25, -0.5, -0.25, 0.4], false), -1, 0.2)],
      [F(P([-0.55, -0.95, 0.55, -0.95, 0.55, 0.95, 0, 0.5, -0.55, 0.95]), 4), F(ST(5, 0.25, 0.11, 0, -0.35), -2)],
      [F(SP(-0.1, -0.1, 0.9), 1), F(SP(0.65, 0.6, 0.35), 2)]
    ];
  }

  // The pack list: ids and labels match the table in src/settings.c.
  var packs = {
    space: {
      ground: [0.88, 0.86, 0.97],
      palette: [[0.42, 0.40, 0.85], [0.98, 0.80, 0.32], [0.35, 0.66, 0.88], [0.90, 0.50, 0.72], [0.98, 0.58, 0.40]],
      art: space()
    },
    roadTrip: {
      ground: [0.98, 0.93, 0.82],
      palette: [[0.30, 0.62, 0.62], [0.97, 0.78, 0.30], [0.90, 0.40, 0.35], [0.45, 0.70, 0.45], [0.30, 0.35, 0.55]],
      art: roadTrip()
    },
    ocean: {
      ground: [0.84, 0.93, 0.96],
      palette: [[0.30, 0.60, 0.85], [0.98, 0.55, 0.50], [0.98, 0.82, 0.45], [0.35, 0.75, 0.70], [0.25, 0.35, 0.60]],
      art: ocean()
    },
    jungle: {
      ground: [0.88, 0.95, 0.84],
      palette: [[0.35, 0.65, 0.40], [0.20, 0.45, 0.35], [0.98, 0.82, 0.35], [0.95, 0.45, 0.35], [0.30, 0.60, 0.85]],
      art: jungle()
    },
    streetFood: {
      ground: [0.99, 0.91, 0.80],
      palette: [[0.97, 0.65, 0.30], [0.90, 0.35, 0.30], [0.98, 0.84, 0.50], [0.50, 0.75, 0.45], [0.60, 0.40, 0.30]],
      art: streetFood()
    },
    retroTech: {
      ground: [0.92, 0.90, 0.84],
      palette: [[0.35, 0.65, 0.70], [0.90, 0.40, 0.60], [0.98, 0.80, 0.35], [0.55, 0.45, 0.80], [0.25, 0.28, 0.45]],
      art: retroTech()
    },
    weather: {
      ground: [0.88, 0.94, 0.98],
      palette: [[0.50, 0.74, 0.95], [0.99, 0.80, 0.30], [0.62, 0.70, 0.82], [0.96, 0.50, 0.45], [0.40, 0.38, 0.72]],
      art: weather()
    },
    music: {
      ground: [0.96, 0.90, 0.93],
      palette: [[0.92, 0.42, 0.45], [0.60, 0.45, 0.85], [0.98, 0.80, 0.35], [0.35, 0.72, 0.70], [0.25, 0.22, 0.38]],
      art: music()
    },
    wonders: {
      ground: [0.97, 0.92, 0.84],
      palette: [[0.93, 0.75, 0.45], [0.85, 0.35, 0.30], [0.30, 0.65, 0.65], [0.62, 0.60, 0.76], [0.50, 0.34, 0.26], [0.80, 0.60, 0.32]],
      art: wonders()
    },
    search: {
      ground: [0.90, 0.92, 0.98],
      palette: [[0.35, 0.55, 0.95], [0.98, 0.60, 0.30], [0.40, 0.80, 0.65], [0.65, 0.50, 0.90], [0.95, 0.50, 0.60], [0.80, 0.80, 0.88]],
      art: search()
    }
  };

  // MARK: scattering

  function clamp(v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

  // FNV-1a, so a pack is always the same pack.
  function seed(name) {
    var h = 0x811c9dc5;
    for (var i = 0; i < name.length; i++) {
      h ^= name.charCodeAt(i);
      h = Math.imul(h, 0x01000193);
    }
    return h >>> 0;
  }

  // mulberry32: small seeded PRNG.
  function rng(seedValue) {
    var a = seedValue | 0;
    return function () {
      a = (a + 0x6D2B79F5) | 0;
      var t = Math.imul(a ^ (a >>> 15), 1 | a);
      t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }

  function cssColor(c, k) {
    var r = Math.round(c[0] * k * 255), g = Math.round(c[1] * k * 255), b = Math.round(c[2] * k * 255);
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return 'rgb(' + r + ',' + g + ',' + b + ')';
  }

  function penColor(code, look, k) {
    if (code === -1) return cssColor([0.20, 0.18, 0.24], k);
    if (code === -2) return cssColor([1, 1, 1], k);
    if (code === -3) return cssColor(look.ground, k);
    var pal = look.palette[Math.min(code, look.palette.length - 1)];
    return cssColor(pal, k);
  }

  // The number of stickers and their spots; exported for the Node tests.
  function layout(packId, width, height, density, scale) {
    var pack = packs[packId] || packs.space;
    var rand = rng(seed('stickers.' + (packs[packId] ? packId : 'space')));
    var art = pack.art;
    var m = Math.min(width, height);
    var area = (width * height) / (1200 * 800);
    var count = Math.max(8, Math.min(60, Math.round((6 + density * 26) * Math.max(0.5, area))));
    var base = m * (0.04 + 0.075 * scale);
    var placed = [];
    var first = Math.floor(rand() * art.length);
    for (var i = 0; i < count; i++) {
      var r = base * (0.85 + rand() * 0.35);
      var spot = null;
      for (var tries = 0; tries < 60; tries++) {
        var c = { x: (0.04 + rand() * 0.92) * width, y: (0.05 + rand() * 0.90) * height };
        // Out of the middle, where the address field is.
        var dx = (c.x - width / 2) / (width * 0.3), dy = (c.y - height / 2) / (height * 0.25);
        if (dx * dx + dy * dy < 1) continue;
        var clash = false;
        for (var j = 0; j < placed.length; j++) {
          var q = placed[j];
          var ddx = q.x - c.x, ddy = q.y - c.y;
          if (Math.sqrt(ddx * ddx + ddy * ddy) < (0.1 + r) * 1.35) { clash = true; break; }
        }
        if (clash) continue;
        spot = c;
        break;
      }
      if (!spot) continue;
      placed.push({ x: spot.x, y: spot.y, r: r });
      var tilt = -22 + rand() * 44;
      placed[placed.length - 1].tilt = tilt;
      placed[placed.length - 1].art = (i + first) % art.length;
    }
    return { pack: packs[packId] ? packId : 'space', ground: pack.ground, palette: pack.palette,
             placed: placed, count: count };
  }

  function drawSticker(ctx, layers, cx, cy, r, tilt, look, k, dark) {
    ctx.save();
    ctx.translate(cx, cy);
    ctx.rotate(tilt * Math.PI / 180);
    ctx.scale(r, r);
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    var i, l;

    // Shadow under the die-cut edge.
    ctx.save();
    ctx.translate(0, 0.05);
    ctx.strokeStyle = dark ? 'rgba(0,0,0,0.35)' : 'rgba(0,0,0,0.14)';
    for (i = 0; i < layers.length; i++) {
      l = layers[i];
      ctx.beginPath();
      l.p(ctx);
      ctx.lineWidth = 0.34 + l.w + 0.10;
      ctx.stroke();
    }
    ctx.restore();

    // White die-cut edge behind the coloured layers.
    ctx.strokeStyle = penColor(-2, look, k);
    ctx.fillStyle = penColor(-2, look, k);
    for (i = 0; i < layers.length; i++) {
      l = layers[i];
      ctx.beginPath();
      l.p(ctx);
      ctx.lineWidth = 0.34 + l.w;
      ctx.stroke();
      if (l.w === 0) ctx.fill();
    }

    // The sticker itself.
    for (i = 0; i < layers.length; i++) {
      l = layers[i];
      ctx.beginPath();
      l.p(ctx);
      if (l.w === 0) {
        ctx.fillStyle = penColor(l.c, look, k);
        ctx.fill();
      } else {
        ctx.strokeStyle = penColor(l.c, look, k);
        ctx.lineWidth = l.w;
        ctx.stroke();
      }
    }
    ctx.restore();
  }

  // Paints one pack into ctx (logical width x height pixels). Deterministic:
  // the same pack, size and options always give the same picture.
  function paint(ctx, width, height, opts) {
    opts = opts || {};
    var id = opts.pack !== undefined && packs[opts.pack] ? opts.pack : 'space';
    var density = clamp(opts.density === undefined ? 0.5 : Number(opts.density) || 0);
    var scale = clamp(opts.scale === undefined ? 0.5 : Number(opts.scale) || 0);
    var dark = !!opts.dark;
    var pack = packs[id];
    var k = dark ? 0.42 : 1;
    if (!(width > 0) || !(height > 0)) return;

    ctx.fillStyle = cssColor(pack.ground, k);
    ctx.fillRect(0, 0, width, height);

    var plan = layout(id, width, height, density, scale);
    for (var i = 0; i < plan.placed.length; i++) {
      var s = plan.placed[i];
      drawSticker(ctx, pack.art[s.art], s.x, s.y, s.r, s.tilt, pack, k, dark);
    }
  }

  // Fits the canvas to the window (HiDPI aware) and repaints on resize.
  function paintCanvas(canvas, opts) {
    if (!canvas || typeof canvas.getContext !== 'function') return;
    var ctx = canvas.getContext('2d');
    if (!ctx) return;
    var timer = 0;
    function draw() {
      var w = canvas.clientWidth || (typeof window.innerWidth === 'number' ? window.innerWidth : 0) || 1200;
      var h = canvas.clientHeight || (typeof window.innerHeight === 'number' ? window.innerHeight : 0) || 800;
      var dpr = (typeof window.devicePixelRatio === 'number' && window.devicePixelRatio > 0)
        ? window.devicePixelRatio : 1;
      canvas.width = Math.max(1, Math.round(w * dpr));
      canvas.height = Math.max(1, Math.round(h * dpr));
      if (ctx.setTransform) ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      paint(ctx, w, h, opts);
    }
    draw();
    if (typeof window.addEventListener === 'function') {
      window.addEventListener('resize', function () {
        if (timer) clearTimeout(timer);
        timer = setTimeout(draw, 120);
      });
    }
  }

  window.SearchStickers = {
    packs: packs,
    packIds: Object.keys(packs),
    layout: layout,
    paint: paint,
    paintCanvas: paintCanvas,
    seed: seed
  };
})();
