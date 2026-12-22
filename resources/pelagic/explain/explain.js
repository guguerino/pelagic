// Pelagic - "Entender esta opção": renders one entry of settings_pt.json as a page with an illustrated diagram.
// Illustration specs: {type, ...params}. Every drawer returns SVG markup for a W x H box (origin 0,0).
(function () {
'use strict';
var C = {abyss:'#04141D', deep:'#0B3B4D', card:'#0A222E', edge:'#143C4B', cyan:'#5BE6D6', ocean:'#0F9BB0', foam:'#F2FFFD', mist:'#9FD9D3',
         tide:'#84B4BA', warn:'#F5B94A', danger:'#FF6B6B', ok:'#6BE59B', blue:'#6CC2F0', part:'#2F7F8F', part2:'#3FA3B3', dark:'#0D2C3A'};
function esc(s){ return String(s == null ? '' : s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;'); }
function num(v, d){ var n = parseFloat(v); return isNaN(n) ? d : n; }
function fmt(n, u){ var s = (Math.round(n * 100) / 100).toString().replace('.', ','); return u ? s + (u.charAt(0) === '°' ? '' : ' ') + u : s; }
function T(x, y, s, o){ o = o || {};
  return '<text x="'+x+'" y="'+y+'" fill="'+(o.c||C.mist)+'" font-size="'+(o.s||13)+'" text-anchor="'+(o.a||'middle')+'"'+(o.b?' font-weight="700"':'')+
         ' font-family="-apple-system,Helvetica,Arial,sans-serif">'+esc(s)+'</text>'; }
function R(x, y, w, h, f, o){ o = o || {};
  return '<rect x="'+x+'" y="'+y+'" width="'+Math.max(w,0)+'" height="'+Math.max(h,0)+'" rx="'+(o.r==null?3:o.r)+'" fill="'+f+'"'+(o.st?' stroke="'+o.st+'" stroke-width="'+(o.sw||1)+'"':'')+(o.op?' opacity="'+o.op+'"':'')+(o.dash?' stroke-dasharray="'+o.dash+'"':'')+'/>'; }
function L(x1, y1, x2, y2, c, w, dash){ return '<line x1="'+x1+'" y1="'+y1+'" x2="'+x2+'" y2="'+y2+'" stroke="'+c+'" stroke-width="'+(w||1.5)+'"'+(dash?' stroke-dasharray="'+dash+'"':'')+' stroke-linecap="round"/>'; }
function Ci(x, y, r, f, o){ o = o || {}; return '<circle cx="'+x+'" cy="'+y+'" r="'+r+'" fill="'+(f||'none')+'"'+(o.st?' stroke="'+o.st+'" stroke-width="'+(o.sw||1.5)+'"':'')+(o.dash?' stroke-dasharray="'+o.dash+'"':'')+'/>'; }
function P(d, f, st, sw){ return '<path d="'+d+'" fill="'+(f||'none')+'"'+(st?' stroke="'+st+'" stroke-width="'+(sw||1.5)+'" stroke-linejoin="round" stroke-linecap="round"':'')+'/>'; }
function arrowHead(x, y, dir, c){ // dir: 'l','r','u','d'
  var d = {r:'M'+(x-8)+' '+(y-5)+' L'+x+' '+y+' L'+(x-8)+' '+(y+5)+' Z', l:'M'+(x+8)+' '+(y-5)+' L'+x+' '+y+' L'+(x+8)+' '+(y+5)+' Z',
           d:'M'+(x-5)+' '+(y-8)+' L'+x+' '+y+' L'+(x+5)+' '+(y-8)+' Z', u:'M'+(x-5)+' '+(y+8)+' L'+x+' '+y+' L'+(x+5)+' '+(y+8)+' Z'}[dir];
  return P(d, c, null); }
function hRuler(x1, x2, y, label, c){ c = c || C.warn;
  return L(x1,y,x2,y,c,1.5)+L(x1,y-6,x1,y+6,c,1.5)+L(x2,y-6,x2,y+6,c,1.5)+(label?T((x1+x2)/2, y-9, label, {c:c,b:1,s:13}):''); }
function vRuler(x, y1, y2, label, c, side){ c = c || C.warn;
  return L(x,y1,x,y2,c,1.5)+L(x-6,y1,x+6,y1,c,1.5)+L(x-6,y2,x+6,y2,c,1.5)+(label?T(x+(side==='l'?-10:10), (y1+y2)/2+4, label, {c:c,b:1,s:13,a:side==='l'?'end':'start'}):''); }
function arrow(x1, y1, x2, y2, c, w){ var dx=x2-x1, dy=y2-y1, a=Math.atan2(dy,dx), s=9;
  return L(x1,y1,x2-Math.cos(a)*s*0.6,y2-Math.sin(a)*s*0.6,c,w||2)+
    P('M'+x2+' '+y2+' L'+(x2-s*Math.cos(a-0.45))+' '+(y2-s*Math.sin(a-0.45))+' L'+(x2-s*Math.cos(a+0.45))+' '+(y2-s*Math.sin(a+0.45))+' Z', c, null); }
function tintOf(k){ return {top:C.cyan, outer:C.ocean, inner:C.part2, infill:C.warn, support:C.ok, bridge:C.blue, first:C.danger}[k] || C.part2; }

var D = {};  // drawers

// ---------------------------------------------------------------- lines seen from above, with the width ruler
D.lines_top = function (p, W, H) {
  var ws = p.compare || [num(p.w, 0.42)], n = ws.length, out = '', col = tintOf(p.kind), k = 60;
  var unit = 'mm';
  ws.forEach(function (w, i) {
    var bw = W / n, bx = i * bw, px = w * k, rows = Math.max(3, Math.floor((H - 90) / (px + 2)));
    rows = Math.min(rows, 6);
    var total = rows * (px + 2), y0 = (H - total) / 2 - 6, x0 = bx + bw * 0.08, len = bw * 0.62;
    out += R(x0 - 10, y0 - 10, len + 20, total + 20, C.dark, {r:10, st:C.edge});
    for (var r = 0; r < rows; r++) out += R(x0, y0 + r * (px + 2), len, px, col, {r:px / 2, op: r === 1 ? 1 : 0.55});
    var ry = y0 + 1 * (px + 2);
    out += vRuler(x0 + len + 24, ry, ry + px, fmt(w, unit), C.warn, 'r');
    if (p.nozzle !== false) out += Ci(x0 + len * 0.4, ry + px / 2, 0.4 * k / 2, null, {st:C.foam, dash:'3 3', sw:1.2});
    if (n > 1 && p.labels) out += T(bx + bw / 2, H - 16, p.labels[i], {c:C.foam, b:1, s:14});
  });
  if (p.nozzle !== false) out += T(W / 2, 22, 'círculo tracejado = bico de 0,4 mm (referência)', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- layers seen from the side
D.layers_side = function (p, W, H) {
  var hs = p.compare || [num(p.h, 0.2)], n = hs.length, out = '', k = 90;
  hs.forEach(function (h, i) {
    var bw = W / n, bx = i * bw, ph = h * k, x0 = bx + bw * 0.22, w = bw * 0.42, base = H - 34, cnt = Math.min(Math.floor((H - 70) / ph), 14);
    for (var j = 0; j < cnt; j++) {
      var first = j === 0 && p.first;
      var ht = first ? ph * 1.25 : ph, y = base - (first ? ht : ph * j + (p.first ? ph * 0.25 : 0)) - (first ? 0 : ph);
      if (!first) y = base - ph * (j + 1) - (p.first ? ph * 0.25 : 0);
      out += R(x0, y, w, ht - 1.2, first ? C.danger : (j % 2 ? C.part : C.part2), {r:2, op:first ? 0.85 : 1});
    }
    out += R(x0 - 8, base, w + 16, 7, C.tide, {r:3});
    var topy = base - ph * 2 - (p.first ? ph * 0.25 : 0);
    out += vRuler(x0 + w + 26, topy, topy + ph, fmt(h, 'mm'), C.warn, 'r');
    if (n > 1 && p.labels) out += T(bx + bw / 2, H - 8, p.labels[i], {c:C.foam, b:1, s:14});
  });
  if (p.first) out += T(W * 0.08, 28, '1ª camada (mais grossa)', {c:C.danger, a:'start', s:13, b:1});
  out += T(W / 2, 22, p.title || 'corte lateral da peça, camada sobre camada', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- walls (perimeters) from above
D.walls = function (p, W, H) {
  var cs = p.compare || [num(p.count, 2)], n = cs.length, out = '';
  cs.forEach(function (c, i) {
    var bw = W / n, bx = i * bw, s = Math.min(bw * 0.62, H - 80), x0 = bx + (bw - s) / 2, y0 = (H - s) / 2 - 8, t = Math.max(6, Math.min(14, 90 / (c + 3)));
    out += R(x0, y0, s, s, C.dark, {r:6});
    for (var j = 0; j < c; j++) out += R(x0 + j * t + 1, y0 + j * t + 1, s - 2 * j * t - 2, s - 2 * j * t - 2, 'none', {r:6, st: j === 0 ? C.ocean : C.part2, sw: t - 2});
    var inner = c * t + 2, ix = x0 + inner, is = s - 2 * inner;
    if (is > 12) { for (var q = 0; q < 7; q++) out += L(ix + 4, iy(q), ix + is - 4, iy(q), C.warn, 1.2, '4 4'); }
    function iy(q) { return y0 + inner + 6 + q * Math.max(1, (is - 12) / 6); }
    if (n >= 1) out += T(bx + bw / 2, H - 16, (p.labels ? p.labels[i] : c + (c === 1 ? ' parede' : ' paredes')), {c:C.foam, b:1, s:14});
  });
  out += T(W / 2, 20, 'vista de cima: paredes (azul) e preenchimento (tracejado)', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- infill patterns
function infillPattern(pat, x, y, w, h, dens) {
  var out = '', sp = Math.max(7, 90 / Math.max(dens, 5) * 4), c = C.warn;
  pat = (pat || 'grid').toLowerCase();
  if (pat === 'concentric') { for (var i = 0; i * sp < Math.min(w, h) / 2; i++) out += R(x + i * sp, y + i * sp, w - 2 * i * sp, h - 2 * i * sp, 'none', {r:4, st:c, sw:1.6}); }
  else if (pat === 'rectilinear' || pat === 'lines' || pat === 'zig-zag') { for (var yy = y + sp / 2; yy < y + h; yy += sp) out += L(x + 4, yy, x + w - 4, yy, c, 1.8); }
  else if (pat === 'honeycomb') { var r = sp * 0.62; for (var row = 0, yy2 = y + r; yy2 < y + h - r * 0.5; yy2 += r * 1.5, row++) for (var xx = x + r + (row % 2) * r * 0.87; xx < x + w - r * 0.5; xx += r * 1.74) out += P(hex(xx, yy2, r * 0.95), null, c, 1.5); }
  else if (pat === 'gyroid' || pat === 'wave') { for (var g = 0; g < Math.ceil(h / sp) + 1; g++) { var d = 'M' + x + ' ' + (y + g * sp); for (var t = 0; t <= w; t += 6) d += ' L' + (x + t) + ' ' + (y + g * sp + Math.sin(t / 14 + g) * sp * 0.45); out += P(d, null, c, 1.6); } }
  else if (pat === 'triangles' || pat === 'cubic' || pat === 'tri') { for (var a = -h; a < w; a += sp * 1.4) { out += L(x + Math.max(a, 0), y + Math.max(-a, 0), x + Math.min(a + h, w), y + Math.min(h, w - a), c, 1.5); out += L(x + Math.min(a + h, w), y + Math.max(0, a + h - w) * 0 + (a + h > w ? a + h - w : 0), x + Math.max(a, 0), y + (a < 0 ? h + a : h) , 'none', 0); }
    for (var b = 0; b < w + h; b += sp * 1.4) out += L(x + Math.min(b, w), y + Math.max(0, b - w), x + Math.max(0, b - h), y + Math.min(b, h), c, 1.5); for (var yy3 = y + sp; yy3 < y + h; yy3 += sp * 1.4) out += L(x + 3, yy3, x + w - 3, yy3, c, 1.5); }
  else if (pat === 'lightning') { for (var l = 0; l < 4; l++) { var lx = x + w * (l + 0.5) / 4; out += P('M' + lx + ' ' + (y + h) + ' L' + (lx + (l % 2 ? 14 : -14)) + ' ' + (y + h * 0.55) + ' L' + (lx + (l % 2 ? -8 : 8)) + ' ' + (y + h * 0.2), null, c, 1.8); } }
  else { for (var gx = x + sp / 2; gx < x + w; gx += sp) out += L(gx, y + 3, gx, y + h - 3, c, 1.5); for (var gy = y + sp / 2; gy < y + h; gy += sp) out += L(x + 3, gy, x + w - 3, gy, c, 1.5); }
  return out;
  function hex(cx, cy, rr) { var d = ''; for (var k2 = 0; k2 < 6; k2++) { var an = Math.PI / 3 * k2 + Math.PI / 6; d += (k2 ? 'L' : 'M') + (cx + rr * Math.cos(an)) + ' ' + (cy + rr * Math.sin(an)); } return d + 'Z'; }
}
D.infill = function (p, W, H) {
  var specs = p.compare || [{pattern:p.pattern, density:p.density}], n = specs.length, out = '';
  specs.forEach(function (s, i) {
    var bw = W / n, bx = i * bw, sz = Math.min(bw * 0.66, H - 80), x0 = bx + (bw - sz) / 2, y0 = (H - sz) / 2 - 8;
    out += R(x0 - 6, y0 - 6, sz + 12, sz + 12, C.dark, {r:10, st:C.ocean, sw:3});
    out += infillPattern(s.pattern || p.pattern, x0, y0, sz, sz, num(s.density == null ? p.density : s.density, 15));
    out += T(bx + bw / 2, H - 16, s.label || ((s.pattern ? s.pattern + ' ' : '') + (s.density != null ? s.density + '%' : '')), {c:C.foam, b:1, s:14});
  });
  out += T(W / 2, 20, 'vista de cima, por dentro da peça (corte)', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- generic scale with markers (also temperatures / speeds)
D.scale = function (p, W, H) {
  var mn = num(p.min, 0), mx = num(p.max, 100), u = p.unit || '', out = '', x0 = 50, x1 = W - 50, y = H * 0.52, hh = 26;
  var grad = p.grad || 'none', id = 'g' + Math.floor(Math.random() * 1e6);
  var stops = grad === 'temp' ? [[0, '#3C8DE0'], [0.5, '#F5B94A'], [1, '#FF6B6B']] : grad === 'speed' ? [[0, C.deep], [1, C.cyan]] : grad === 'cool' ? [[0, '#6CC2F0'], [1, C.deep]] : [[0, C.deep], [1, C.ocean]];
  out += '<defs><linearGradient id="' + id + '" x1="0" x2="1">' + stops.map(function (s) { return '<stop offset="' + s[0] + '" stop-color="' + s[1] + '"/>'; }).join('') + '</linearGradient></defs>';
  out += R(x0, y - hh / 2, x1 - x0, hh, 'url(#' + id + ')', {r:13, st:C.edge});
  function X(v) { return x0 + (x1 - x0) * Math.min(1, Math.max(0, (v - mn) / (mx - mn || 1))); }
  out += T(x0, y + hh / 2 + 22, fmt(mn, u), {c:C.tide, s:12}) + T(x1, y + hh / 2 + 22, fmt(mx, u), {c:C.tide, s:12});
  (p.markers || []).forEach(function (m, i) {
    var xx = X(num(m.v, mn)), up = i % 2 === 0, col = m.c || (m.rec ? C.cyan : C.foam);
    out += L(xx, y - hh / 2 - (up ? 14 : -hh - 2), xx, y + hh / 2 + (up ? 0 : 14), col, 2);
    out += Ci(xx, y, 7, col, {st:C.abyss, sw:2});
    var ty = up ? y - hh / 2 - 44 : y + hh / 2 + 52;
    out += T(xx, ty, fmt(num(m.v, mn), u), {c:col, b:1, s:15});
    if (m.t) out += T(xx, ty + 17, m.t, {c:C.mist, s:12});
  });
  if (p.left) out += T(x0, 34, '◀ ' + p.left, {a:'start', c:C.blue, s:13, b:1});
  if (p.right) out += T(x1, 34, p.right + ' ▶', {a:'end', c:C.ok, s:13, b:1});
  return out;
};

// ---------------------------------------------------------------- two illustrations side by side (off/on, before/after)
D.compare = function (p, W, H) {
  var out = '', hw = W / 2;
  [p.a, p.b].forEach(function (s, i) {
    if (!s) return;
    out += '<svg x="' + (i * hw + 6) + '" y="26" width="' + (hw - 12) + '" height="' + (H - 36) + '" viewBox="0 0 ' + (hw - 12) + ' ' + (H - 36) + '">' + draw(s.illus || s, hw - 12, H - 36) + '</svg>';
    out += T(i * hw + hw / 2, 18, s.title || (i ? 'Ligado' : 'Desligado'), {c: i ? C.cyan : C.tide, b:1, s:14});
  });
  out += L(hw, 8, hw, H - 8, C.edge, 1.5, '4 4');
  return out;
};

// ---------------------------------------------------------------- fan
D.fan = function (p, W, H) {
  var v = num(p.value, 50), out = '', cx = W * 0.26, cy = H / 2, r = Math.min(H * 0.34, 80);
  out += Ci(cx, cy, r + 8, C.dark, {st:C.edge, sw:2});
  for (var i = 0; i < 4; i++) out += P('M' + cx + ' ' + cy + ' Q' + (cx + r * 0.9) + ' ' + (cy - r * 0.3) + ' ' + (cx + r * 0.2) + ' ' + (cy - r * 0.95) + ' Q' + (cx + r * 0.1) + ' ' + (cy - r * 0.3) + ' ' + cx + ' ' + cy, C.cyan, null).replace('<path', '<path transform="rotate(' + (i * 90 + 10) + ' ' + cx + ' ' + cy + ')" opacity="0.85"');
  out += Ci(cx, cy, 9, C.abyss, {st:C.cyan, sw:2});
  var bx = W * 0.5, bw = W * 0.42;
  out += T(bx, H * 0.3, 'Velocidade do ventilador', {a:'start', c:C.mist, s:13}) + R(bx, H * 0.38, bw, 22, C.dark, {r:11, st:C.edge}) + R(bx, H * 0.38, bw * v / 100, 22, C.cyan, {r:11});
  out += T(bx + bw * v / 100, H * 0.38 + 46, v + '%', {c:C.foam, b:1, s:16});
  out += T(bx, H * 0.78, p.note || '0% = parado   ·   100% = força máxima', {a:'start', c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- retraction
D.retraction = function (p, W, H) {
  var d = num(p.dist, 0.8), out = '', hw = W / 2;
  [0, 1].forEach(function (i) {
    var cx = hw * i + hw / 2, ty = 60 + (i ? 0 : 0);
    var up = i ? Math.min(60, 20 + d * 14) : 0;
    out += P('M' + (cx - 26) + ' ' + (ty + 60) + ' L' + (cx + 26) + ' ' + (ty + 60) + ' L' + (cx + 8) + ' ' + (ty + 100) + ' L' + (cx - 8) + ' ' + (ty + 100) + ' Z', C.tide, null);
    out += R(cx - 7, 12, 14, ty + 62 - up, C.warn, {r:3, op:0.9});          // filament
    out += R(cx - 5, ty + 62 - up, 10, up + 30, i ? 'none' : C.warn, {r:3});  // filament in nozzle
    out += R(cx - 60, ty + 118, 120, 14, C.part2, {r:4});
    if (!i) out += P('M' + (cx - 4) + ' ' + (ty + 100) + ' Q' + (cx) + ' ' + (ty + 118) + ' ' + (cx + 4) + ' ' + (ty + 100), C.warn, null);
    out += T(cx, H - 14, i ? 'retração: o filamento recua ' + fmt(d, 'mm') : 'sem retração: escorre um fio', {c:i ? C.cyan : C.danger, b:1, s:13});
    if (i) out += arrow(cx + 40, ty + 20, cx + 40, ty - 14, C.cyan, 2.5);
  });
  out += L(hw, 8, hw, H - 8, C.edge, 1.5, '4 4');
  return out;
};

// ---------------------------------------------------------------- z hop
D.zhop = function (p, W, H) {
  var h = num(p.h, 0.4), out = '', y = H * 0.7, lift = Math.min(70, 16 + h * 40);
  out += R(30, y, W * 0.32, 12, C.part2, {r:3}) + R(W - 30 - W * 0.32, y, W * 0.32, 12, C.part2, {r:3});
  out += P('M' + (30 + W * 0.28) + ' ' + (y - 6) + ' L' + (30 + W * 0.36) + ' ' + (y - 6 - lift) + ' L' + (W - 30 - W * 0.36) + ' ' + (y - 6 - lift) + ' L' + (W - 30 - W * 0.28) + ' ' + (y - 6), null, C.cyan, 2.5).replace('<path', '<path stroke-dasharray="7 5"');
  out += Ci(W / 2, y - 6 - lift - 22, 17, C.tide) + T(W / 2, y - 6 - lift - 18, '▼', {c:C.abyss, s:12});
  out += vRuler(W / 2 + 70, y - 6 - lift, y - 6, fmt(h, 'mm'), C.warn, 'r');
  out += T(W / 2, 22, 'o bico sobe para não arranhar a peça ao viajar', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- seam position (view from above)
D.seam = function (p, W, H) {
  var modes = p.compare || [p.mode || 'aligned'], n = modes.length, out = '';
  modes.forEach(function (m, i) {
    var bw = W / n, bx = i * bw, s = Math.min(bw * 0.52, H - 100), x0 = bx + (bw - s) / 2, y0 = 40;
    out += R(x0, y0, s, s, C.dark, {r:14, st:C.part2, sw:5});
    var pts = [];
    if (m === 'aligned' || m === 'rear') pts = [[x0 + s * 0.5, m === 'rear' ? y0 : y0 + s]];
    else if (m === 'random') pts = [[x0 + s * .2, y0], [x0 + s, y0 + s * .3], [x0 + s * .6, y0 + s], [x0, y0 + s * .7], [x0 + s * .9, y0 + s * .9]];
    else if (m === 'nearest') pts = [[x0 + s * .15, y0], [x0 + s, y0 + s * .12], [x0 + s * .8, y0 + s], [x0, y0 + s * .9]];
    else pts = [[x0 + s * 0.5, y0 + s]];
    pts.forEach(function (q) { out += Ci(q[0], q[1], 7, C.danger, {st:C.abyss, sw:2}); });
    out += T(bx + bw / 2, y0 + s + 40, p.labels ? p.labels[i] : m, {c:C.foam, b:1, s:14});
  });
  if (p.sub !== false) out += T(W / 2, 20, 'pontos vermelhos = onde cada volta começa e termina (a costura)', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- support
D.support = function (p, W, H) {
  var out = '', base = H - 30, tree = p.style === 'tree', x0 = W * 0.2, w = W * 0.6;
  out += R(x0 - 20, base, w + 40, 8, C.tide, {r:3});
  out += R(x0, base - 150, 40, 150, C.part, {r:3});                    // pillar
  out += R(x0, base - 150, w * 0.78, 26, C.part2, {r:4});              // overhang
  var sx = x0 + 40, ex = x0 + w * 0.78;
  if (tree) { out += P('M' + (sx + 60) + ' ' + base + ' L' + (sx + 60) + ' ' + (base - 70) + ' L' + (sx + 20) + ' ' + (base - 120) + ' M' + (sx + 60) + ' ' + (base - 70) + ' L' + (sx + 110) + ' ' + (base - 120) + ' M' + (sx + 60) + ' ' + (base - 70) + ' L' + (sx + 60) + ' ' + (base - 124), null, C.ok, 4); }
  else { for (var x = sx + 8; x < ex - 4; x += 14) out += L(x, base, x, base - 122, C.ok, 3); }
  out += T((sx + ex) / 2, base + 26, 'suporte (parte verde)', {c:C.ok, b:1, s:14});
  out += T(ex - 20, base - 162, 'trecho no ar (balanço)', {a:'end', c:C.part2, s:12});
  if (p.gap) out += vRuler(ex + 24, base - 124, base - 124 + 8, fmt(num(p.gap, .2), 'mm'), C.warn, 'r');
  return out;
};

// ---------------------------------------------------------------- bridge
D.bridge = function (p, W, H) {
  var out = '', base = H - 30;
  out += R(W * 0.12, base - 120, 70, 120, C.part, {r:3}) + R(W * 0.88 - 70, base - 120, 70, 120, C.part, {r:3});
  out += R(W * 0.12 + 70, base - 124, W * 0.76 - 140, 8, C.blue, {r:4});
  out += hRuler(W * 0.12 + 70, W * 0.88 - 70, base - 150, p.span ? fmt(num(p.span, 30), 'mm') : 'vão', C.warn);
  out += T(W / 2, base - 70, 'ponte: linhas esticadas no ar, sem apoio embaixo', {c:C.tide, s:13});
  out += R(W * 0.12 - 20, base, W * 0.76 + 40, 8, C.tide, {r:3});
  return out;
};

// ---------------------------------------------------------------- overhang angle
D.overhang = function (p, W, H) {
  var a = num(p.angle, 45), out = '', bx = W * 0.35, by = H - 40, len = 170, rad = a * Math.PI / 180;
  out += R(W * 0.1, by, W * 0.8, 8, C.tide, {r:3}) + L(bx, by, bx, by - len, C.part2, 10);
  out += L(bx, by - len * 0.15, bx + len * Math.sin(rad), by - len * 0.15 - len * Math.cos(rad), C.cyan, 10);
  out += P('M' + bx + ' ' + (by - len * 0.15 - 50) + ' A50 50 0 0 1 ' + (bx + 50 * Math.sin(rad)) + ' ' + (by - len * 0.15 - 50 * Math.cos(rad)), null, C.warn, 2);
  out += T(bx + 76, by - len * 0.15 - 56, fmt(a, '°'), {c:C.warn, b:1, s:16});
  out += T(W * 0.72, H * 0.4, 'quanto mais inclinada a parede,', {c:C.mist, s:13}) + T(W * 0.72, H * 0.4 + 18, 'mais difícil imprimir sem suporte', {c:C.mist, s:13});
  return out;
};

// ---------------------------------------------------------------- brim / skirt / raft
D.brim = function (p, W, H) {
  var k = p.kind || 'brim', w = num(p.width, 5), out = '', s = Math.min(H * 0.42, 110), x0 = (W - s) / 2, y0 = (H - s) / 2 - 6, bw = Math.min(40, 6 + w * 4);
  if (k === 'brim') { out += R(x0 - bw, y0 - bw, s + 2 * bw, s + 2 * bw, 'none', {r:8, st:C.warn, sw:2.5, op:0.9}); out += R(x0 - bw / 2, y0 - bw / 2, s + bw, s + bw, 'none', {r:6, st:C.warn, sw:2.5, op:0.6}); }
  if (k === 'skirt') { out += R(x0 - 40, y0 - 40, s + 80, s + 80, 'none', {r:14, st:C.ok, sw:2.5, dash:'8 5'}); }
  if (k === 'raft') { out += R(x0 - 26, y0 - 26, s + 52, s + 52, C.edge, {r:8, st:C.warn, sw:2}); }
  out += R(x0, y0, s, s, C.part2, {r:6});
  if (k === 'brim') out += hRuler(x0 - bw, x0, y0 - bw - 14, fmt(w, 'mm'), C.warn);
  out += T(W / 2, H - 14, k === 'brim' ? 'borda colada ao redor da peça: gruda melhor na mesa' : k === 'skirt' ? 'saia: contorno solto, só para preparar o bico' : 'base (raft) sob a peça inteira', {c:C.foam, s:13, b:1});
  return out;
};

// ---------------------------------------------------------------- ironing
D.ironing = function (p, W, H) {
  var out = '', base = H - 40;
  out += R(W * .12, base - 70, W * .76, 70, C.part, {r:3});
  var d = 'M' + W * .12 + ' ' + (base - 70); for (var x = 0; x <= W * .38; x += 8) d += ' L' + (W * .12 + x) + ' ' + (base - 70 - (x % 16 ? 5 : 0)); out += P(d, null, C.danger, 2);
  out += L(W * .5, base - 74, W * .88, base - 74, C.cyan, 3);
  out += P('M' + (W * .5 - 20) + ' ' + (base - 120) + ' L' + (W * .5 + 20) + ' ' + (base - 120) + ' L' + (W * .5 + 7) + ' ' + (base - 78) + ' L' + (W * .5 - 7) + ' ' + (base - 78) + ' Z', C.tide, null);
  out += T(W * .31, base + 22, 'antes: topo com marcas', {c:C.danger, s:13, b:1}) + T(W * .69, base + 22, 'depois: bico alisa o topo', {c:C.cyan, s:13, b:1});
  return out;
};

// ---------------------------------------------------------------- fuzzy skin
D.fuzzy = function (p, W, H) {
  var out = '', d = 'M40 ' + H * .3, d2 = 'M40 ' + H * .72, th = num(p.thickness, .3) * 14 + 3;
  for (var x = 40; x <= W - 40; x += 6) { d += ' L' + x + ' ' + (H * .3 + Math.sin(x * 1.7) * th * Math.cos(x / 9)); d2 += ' L' + x + ' ' + (H * .72); }
  out += P(d, null, C.cyan, 3) + P(d2, null, C.tide, 3);
  out += T(W - 40, H * .3 - 26, 'com pele áspera (fuzzy)', {a:'end', c:C.cyan, b:1, s:13}) + T(W - 40, H * .72 - 14, 'parede lisa', {a:'end', c:C.tide, b:1, s:13});
  return out;
};

// ---------------------------------------------------------------- bed / coordinates
D.bed = function (p, W, H) {
  var out = '', h = H - 90, ratio = num(p.w, 220) / num(p.h, 220), w = Math.min(W * .7, h * Math.max(.6, Math.min(1.6, ratio))), x0 = (W - w) / 2, y0 = 34;
  out += R(x0, y0, w, h, C.dark, {r:8, st:C.tide, sw:2});
  for (var i = 1; i < 8; i++) out += L(x0 + w * i / 8, y0, x0 + w * i / 8, y0 + h, C.edge, 1) + L(x0, y0 + h * i / 8, x0 + w, y0 + h * i / 8, C.edge, 1);
  if (p.kind === 'exclude') out += R(x0 + w * .62, y0 + 8, w * .34, h * .34, C.danger, {r:6, op:.35, st:C.danger});
  out += R(x0 + w * .3, y0 + h * .35, w * .26, h * .3, C.part2, {r:5});
  out += Ci(x0, y0 + h, 7, C.ok) + T(x0 + 10, y0 + h + 18, 'origem (0,0)', {a:'start', c:C.ok, s:12});
  if (p.w) out += hRuler(x0, x0 + w, y0 + h + 24, fmt(num(p.w, 220), 'mm'), C.warn);
  if (p.h) out += vRuler(x0 - 18, y0, y0 + h, fmt(num(p.h, 220), 'mm'), C.warn, 'l');
  if (p.label) out += T(W / 2, 20, p.label, {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- nozzle / filament diameter
D.nozzle = function (p, W, H) {
  var d = num(p.d, .4), out = '', cx = W / 2, k = 90, w = Math.max(16, d * k), top = 40;
  out += P('M' + (cx - 70) + ' ' + top + ' L' + (cx + 70) + ' ' + top + ' L' + (cx + w / 2 + 6) + ' ' + (top + 120) + ' L' + (cx - w / 2 - 6) + ' ' + (top + 120) + ' Z', C.tide, null);
  out += R(cx - w / 2, top + 100, w, 24, C.abyss, {r:2}) + R(cx - w / 2, top + 126, w, 40, C.warn, {r:w / 2});
  out += hRuler(cx - w / 2, cx + w / 2, top + 196, fmt(d, 'mm'), C.warn);
  out += T(W / 2, H - 14, p.note || 'o furo de saída do bico define a largura mínima da linha', {c:C.mist, s:13});
  return out;
};

// ---------------------------------------------------------------- flow cross-section
D.flow = function (p, W, H) {
  var cases = [{t:'pouco (subextrusão)', g:5, r:.78, c:C.danger}, {t:'ideal', g:0, r:1, c:C.ok}, {t:'demais (excesso)', g:-4, r:1.18, c:C.warn}], out = '', bw = W / 3;
  cases.forEach(function (c, i) {
    var x0 = i * bw + bw * .1, y = 58;
    for (var j = 0; j < 4; j++) out += '<ellipse cx="' + (x0 + 30 + j * (50 - c.g * 1.6)) + '" cy="' + (y + 90) + '" rx="' + (24 * c.r) + '" ry="' + (20 * c.r) + '" fill="' + c.c + '" opacity="0.85"/>';
    out += R(x0 - 4, y + 114, bw * .85 + 4, 10, C.tide, {r:3});
    out += T(i * bw + bw / 2, H - 22, c.t, {c:c.c, b:1, s:13});
  });
  out += T(W / 2, 22, 'corte transversal das linhas impressas', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- shell: top / bottom solid layers
D.shell = function (p, W, H) {
  var t = Math.min(10, num(p.top, 5)), b = Math.min(10, num(p.bottom, 3)), out = '', x0 = W * .25, w = W * .4, ph = Math.min(16, (H - 80) / (t + b + 6)), y0 = 36;
  out += R(x0, y0, w, ph * t, C.cyan, {r:2, op:.85}) + R(x0, y0 + ph * t, w, ph * 4, C.dark, {r:0, st:C.warn, dash:'5 4'}) + R(x0, y0 + ph * (t + 4), w, ph * b, C.ocean, {r:2, op:.85});
  out += T(x0 + w / 2, y0 + ph * (t + 2) + 5, 'preenchimento', {c:C.warn, s:12});
  out += vRuler(x0 + w + 24, y0, y0 + ph * t, t + (t === 1 ? ' camada' : ' camadas') + ' de topo', C.cyan, 'r');
  out += vRuler(x0 + w + 24, y0 + ph * (t + 4), y0 + ph * (t + 4 + b), b + (b === 1 ? ' camada' : ' camadas') + ' de base', C.ocean, 'r');
  out += T(x0 - 20, y0 + ph * t / 2, 'topo', {a:'end', c:C.mist, s:12}) + T(x0 - 20, y0 + ph * (t + 4 + b / 2), 'base (junto à mesa)', {a:'end', c:C.mist, s:12});
  return out;
};

// ---------------------------------------------------------------- cooling / layer time
D.cooling = function (p, W, H) {
  var out = '', x0 = 50, base = H - 50, n = 9;
  for (var i = 0; i < n; i++) { var h = 120 - i * 11, c = i > 5 ? C.danger : C.cyan; out += R(x0 + i * 62, base - h, 44, h, c, {r:4, op:.85}); out += T(x0 + i * 62 + 22, base + 16, i + 1, {c:C.tide, s:11}); }
  out += L(x0 - 10, base - 40, W - 30, base - 40, C.warn, 2, '6 4') + T(W - 30, base - 48, num(p.limit, 8) ? 'tempo mínimo por camada' : '', {a:'end', c:C.warn, s:12, b:1});
  out += T(W / 2, 22, 'tempo de cada camada: camadas pequenas esfriam pouco e precisam ir mais devagar / ter mais vento', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- prime tower
D.tower = function (p, W, H) {
  var out = '', base = H - 30, cols = [C.cyan, C.warn, C.ok, C.danger];
  out += R(W * .12, base, W * .76, 8, C.tide, {r:3});
  out += R(W * .18, base - 150, W * .26, 150, C.part2, {r:4});
  for (var i = 0; i < 12; i++) out += R(W * .62, base - 12 * (i + 1), 54, 11, cols[i % 4], {r:2, op:.9});
  out += T(W * .75, base - 175, 'torre de limpeza', {c:C.foam, b:1, s:14}) + T(W * .31, base - 165, 'peça', {c:C.foam, b:1, s:14});
  out += T(W / 2, 22, 'a cada troca de cor o bico limpa o resto da cor anterior na torre', {c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- G-code snippet
D.gcode = function (p, W, H) {
  var lines = p.lines || ['G1 X10 Y10 E0.5 F1800', 'G1 X20 Y10 E0.5'], hl = p.hl == null ? 0 : p.hl, out = R(30, 34, W - 60, 34 + lines.length * 24, C.dark, {r:10, st:C.edge});
  lines.forEach(function (l, i) { out += (i === hl ? R(38, 54 + i * 24, W - 76, 22, '#14424F', {r:5}) : '') + T(54, 70 + i * 24, l, {a:'start', c:i === hl ? C.cyan : C.mist, s:14}); });
  out += T(54, 50, 'o que o Pelagic escreve no arquivo de impressão (G-code):', {a:'start', c:C.tide, s:12});
  return out;
};

// ---------------------------------------------------------------- dimension compensation (xy)
D.xycomp = function (p, W, H) {
  var out = '', cx = W * .3, cy = H / 2, r = Math.min(H * .32, 80);
  out += Ci(cx, cy, r, null, {st:C.cyan, sw:3, dash:'7 5'}) + Ci(cx, cy, r - 10, null, {st:C.danger, sw:3});
  out += T(cx, cy + 5, 'furo', {c:C.mist, s:13});
  out += T(W * .62, cy - 18, 'tracejado = medida do projeto', {a:'start', c:C.cyan, s:13}) + T(W * .62, cy + 6, 'vermelho = o que saiu impresso', {a:'start', c:C.danger, s:13}) + T(W * .62, cy + 34, 'a compensação corrige essa diferença', {a:'start', c:C.mist, s:13});
  return out;
};

// ---------------------------------------------------------------- bed heat
D.bedheat = function (p, W, H) {
  var out = '', base = H - 60, t = num(p.temp, 60);
  out += R(W * .15, base, W * .7, 14, C.danger, {r:4, op:.6 + t / 300}) + R(W * .15, base + 14, W * .7, 10, C.tide, {r:3});
  out += R(W * .35, base - 70, W * .3, 70, C.part2, {r:5});
  for (var i = 0; i < 5; i++) { var x = W * .2 + i * W * .15; out += P('M' + x + ' ' + (base - 6) + ' q8 -10 0 -20 q-8 -10 0 -20', null, C.warn, 2); }
  out += T(W / 2, base + 50, 'mesa aquecida a ' + fmt(t, '°C') + ' mantém a base da peça colada', {c:C.mist, s:13});
  return out;
};

// ---------------------------------------------------------------- generic card with text bullets (when no drawing fits)
D.card = function (p, W, H) {
  var out = R(30, 24, W - 60, H - 48, C.dark, {r:14, st:C.edge}), items = p.items || [];
  out += T(W / 2, 56, p.title || '', {c:C.cyan, b:1, s:16});
  items.slice(0, 5).forEach(function (s, i) { out += T(54, 92 + i * 30, '• ' + s, {a:'start', c:C.foam, s:14}); });
  return out;
};

// ---------------------------------------------------------------- icons used when only a symbol is needed
D.icon = function (p, W, H) {
  var out = '', cx = W / 2, cy = H / 2 - 6, k = p.kind || 'time';
  out += Ci(cx, cy, 70, C.dark, {st:C.edge, sw:2});
  if (k === 'time') out += Ci(cx, cy, 38, null, {st:C.cyan, sw:4}) + L(cx, cy, cx, cy - 26, C.cyan, 4) + L(cx, cy, cx + 20, cy + 8, C.cyan, 4);
  else if (k === 'speed') out += P('M' + (cx - 44) + ' ' + (cy + 20) + ' A44 44 0 0 1 ' + (cx + 44) + ' ' + (cy + 20), null, C.cyan, 5) + L(cx, cy + 20, cx + 26, cy - 14, C.warn, 4);
  else if (k === 'temp') out += R(cx - 8, cy - 44, 16, 66, 'none', {r:8, st:C.warn, sw:3}) + Ci(cx, cy + 28, 15, C.danger) + R(cx - 3, cy - 10, 6, 36, C.danger, {r:3});
  else if (k === 'weight') out += P('M' + (cx - 30) + ' ' + (cy + 28) + ' L' + (cx - 18) + ' ' + (cy - 20) + ' L' + (cx + 18) + ' ' + (cy - 20) + ' L' + (cx + 30) + ' ' + (cy + 28) + ' Z', null, C.cyan, 4);
  else out += Ci(cx, cy, 30, null, {st:C.cyan, sw:4}) + L(cx - 12, cy, cx - 3, cy + 10, C.cyan, 5) + L(cx - 3, cy + 10, cx + 14, cy - 10, C.cyan, 5);
  if (p.caption) out += T(cx, cy + 100, p.caption, {c:C.mist, s:13});
  return out;
};


// ---------------------------------------------------------------- angle dial (0 deg to the right, positive anti-clockwise)
D.dial = function (p, W, H) {
  var out = '', cx = W * .5, cy = H * .5 + 6, r = Math.min(H * .36, 96), mk = p.markers || [], u = '°';
  out += Ci(cx, cy, r, C.dark, {st:C.edge, sw:3});
  [0, 90, 180, 270].forEach(function (a) { var rad = a * Math.PI / 180; out += L(cx + Math.cos(rad) * (r - 8), cy - Math.sin(rad) * (r - 8), cx + Math.cos(rad) * r, cy - Math.sin(rad) * r, C.tide, 2); });
  out += T(cx + r + 26, cy + 4, '0°', {c:C.tide, s:12}) + T(cx, cy - r - 10, '90°', {c:C.tide, s:12}) + T(cx - r - 28, cy + 4, '180°', {c:C.tide, s:12}) + T(cx, cy + r + 20, '270°', {c:C.tide, s:12});
  mk.forEach(function (m, i) {
    var a = num(m.v, 0) * Math.PI / 180, col = m.c || (m.rec ? C.cyan : C.warn), x = cx + Math.cos(a) * r, y = cy - Math.sin(a) * r;
    out += L(cx, cy, x, y, col, 3) + Ci(x, y, 7, col, {st:C.abyss, sw:2});
    var lx = cx + Math.cos(a) * (r + 46), ly = cy - Math.sin(a) * (r + 40);
    out += T(lx, ly + (i % 2 ? 14 : 0), fmt(num(m.v, 0), u) + (m.t ? '  ' + m.t : ''), {c:col, b:1, s:13});
  });
  out += Ci(cx, cy, 6, C.foam);
  return out;
};

function draw(spec, W, H) {
  if (spec && spec.type === 'scale' && spec.unit === '°' && num(spec.min, 0) >= -360 && num(spec.max, 0) <= 360 && (spec.markers || []).length) spec = Object.assign({}, spec, {type:'dial'});
  if (!spec || !D[spec.type]) return D.icon({kind:'ok'}, W, H);
  try { return D[spec.type](spec, W, H); } catch (e) { return T(W / 2, H / 2, 'ilustração indisponível', {c:C.tide}); }
}
window.PelagicExplainDraw = draw;

function paras(s) { return String(s || '').split(/\n+/).map(function (x) { return x.trim() ? '<p>' + esc(x) + '</p>' : ''; }).join(''); }

window.render = function (e, label, key) {
  var h = '<h1>' + esc(label || e.title || key) + '</h1><div class="sub">' + (e.category ? '<span class="pill">' + esc(e.category) + '</span>' : '') + (key ? 'parâmetro: <code>' + esc(key) + '</code>' : '') + '</div>';
  h += '<div class="fig"><svg viewBox="0 0 720 ' + (e.illus && e.illus.h ? e.illus.h : 290) + '" xmlns="http://www.w3.org/2000/svg">' + draw(e.illus, 720, e.illus && e.illus.h ? e.illus.h : 290) + '</svg>' + (e.caption ? '<div class="cap">' + esc(e.caption) + '</div>' : '') + '</div>';
  if (e.what) h += '<h2>O que é</h2>' + paras(e.what);
  if (e.how) h += '<h2>Como funciona</h2>' + paras(e.how);
  if (e.more || e.less) h += '<div class="two">' + (e.more ? '<div class="box more"><b>' + esc(e.more_title || 'Aumentando') + '</b>' + esc(e.more) + '</div>' : '') + (e.less ? '<div class="box less"><b>' + esc(e.less_title || 'Diminuindo') + '</b>' + esc(e.less) + '</div>' : '') + '</div>';
  if (e.values && e.values.length) { h += '<h2>Valores comuns</h2><table><tr><th>Situação</th><th>Valor</th><th>Observação</th></tr>'; e.values.forEach(function (v) { h += '<tr><td>' + esc(v.label) + '</td><td class="v">' + esc(v.value) + '</td><td>' + esc(v.note || '') + '</td></tr>'; }); h += '</table>'; }
  if (e.recommended) h += '<h2>Recomendado</h2><div class="box rec"><b>Para começar</b>' + esc(e.recommended) + '</div>';
  if (e.tip) h += '<div class="box tip" style="margin-top:12px"><b>Dica</b>' + esc(e.tip) + '</div>';
  if (e.warn) h += '<div class="box warn" style="margin-top:12px"><b>Cuidado</b>' + esc(e.warn) + '</div>';
  if (e.meta) h += '<div class="def">' + (e.meta.def ? 'Padrão do perfil: <span>' + esc(e.meta.def) + '</span>' : '') + (e.meta.range ? ' &nbsp;·&nbsp; Intervalo aceito: <span>' + esc(e.meta.range) + '</span>' : '') + '</div>';
  document.getElementById('root').innerHTML = h;
  window.scrollTo(0, 0);
};
window.__explainReady = true;
})();
