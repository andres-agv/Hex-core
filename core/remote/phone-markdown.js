"use strict";
// El Markdown de las respuestas en la página del móvil (phone.html): lo usa
// phone.js, que se carga después. Los colores del código, en phone-code.js.

// ---- Markdown, sin HTML: todo se escapa antes de dar formato ----
function esc(s) { return String(s ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c])); }
function inline(s) {
  const codes = [];
  s = s.replace(/`([^`]+)`/g, (_, c) => { codes.push(c); return "\u0000" + (codes.length - 1) + "\u0000"; });
  s = esc(s);
  s = s.replace(/\[([^\]]+)\]\((https?:\/\/[^\s)]+)\)/g, (_, txt, url) =>
    '<a href="' + url + '" target="_blank" rel="noopener noreferrer">' + txt + "</a>");
  s = s.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>").replace(/__([^_]+)__/g, "<strong>$1</strong>");
  s = s.replace(/(^|[^*])\*([^*\s][^*]*)\*/g, "$1<em>$2</em>");
  s = s.replace(/~~([^~]+)~~/g, "<del>$1</del>");
  return s.replace(/\u0000(\d+)\u0000/g, (_, n) => "<code>" + esc(codes[+n]) + "</code>");
}
// Lo que no se sepa pintar sale como texto llano: un fallo aquí dejaría la
// página reconectando sin fin, porque el mismo mensaje vuelve a llegar.
function markdown(src) {
  // El carácter nulo es la marca interna del código en línea (`inline`).
  const clean = String(src ?? "").replace(/\u0000/g, "");
  try { return markdownAt(clean, 0); } catch (e) { return "<p>" + esc(clean).replace(/\n/g, "<br>") + "</p>"; }
}
// Citas dentro de citas, hasta aquí; más adentro, texto llano.
const MAX_QUOTES = 16;
function markdownAt(src, depth) {
  const lines = src.replace(/\r/g, "").split("\n");
  let out = "", i = 0, para = [];
  const flush = () => { if (para.length) { out += "<p>" + para.map(inline).join("<br>") + "</p>"; para = []; } };
  while (i < lines.length) {
    const line = lines[i];
    const fence = line.match(/^\s*(```|~~~)[`~]*\s*([^\s`]*)/);
    if (fence) {
      flush();
      const body = [];
      for (++i; i < lines.length && !lines[i].trim().startsWith(fence[1]); ++i) body.push(lines[i]);
      ++i;
      out += "<pre><code>" + codeHtml(body.join("\n"), fence[2]) + "</code></pre>";
      continue;
    }
    const h = line.match(/^(#{1,6})\s+(.*)$/);
    if (h) { flush(); const n = Math.min(4, h[1].length); out += "<h" + n + ">" + inline(h[2]) + "</h" + n + ">"; ++i; continue; }
    if (/^\s*([-*_])\s*\1\s*\1[\s\1]*$/.test(line)) { flush(); out += "<hr>"; ++i; continue; }
    if (/^\s*>/.test(line)) {
      flush();
      const body = [];
      for (; i < lines.length && /^\s*>/.test(lines[i]); ++i) body.push(lines[i].replace(/^\s*>\s?/, ""));
      out += "<blockquote>" + (depth < MAX_QUOTES ? markdownAt(body.join("\n"), depth + 1)
                                                   : "<p>" + esc(body.join("\n")).replace(/\n/g, "<br>") + "</p>") + "</blockquote>";
      continue;
    }
    const item = line.match(/^\s*([-*+]|\d+[.)])\s+(.*)$/);
    if (item) {
      flush();
      const ordered = /\d/.test(item[1]);
      // La lista empieza en el número que trae, y una línea en blanco entre
      // dos puntos no la parte: si no, cada punto saldría como «1.».
      out += ordered ? '<ol start="' + parseInt(item[1], 10) + '">' : "<ul>";
      for (; i < lines.length; ++i) {
        const it = lines[i].match(/^\s*([-*+]|\d+[.)])\s+(.*)$/);
        if (it && /\d/.test(it[1]) !== ordered) break;
        if (it) out += "<li>" + inline(it[2]) + "</li>";
        else if (/^\s{2,}\S/.test(lines[i])) out = out.replace(/<\/li>$/, "<br>" + inline(lines[i].trim()) + "</li>");
        else if (!lines[i].trim()) {
          let k = i + 1;
          while (k < lines.length && !lines[k].trim()) ++k;
          const next = k < lines.length && lines[k].match(/^\s*([-*+]|\d+[.)])\s+/);
          if (!next || /\d/.test(next[1]) !== ordered) break;
          i = k - 1;
        }
        else break;
      }
      out += ordered ? "</ol>" : "</ul>";
      continue;
    }
    if (/^\s*\|.*\|\s*$/.test(line) && i + 1 < lines.length && /^\s*\|?\s*:?-{3,}/.test(lines[i + 1])) {
      flush();
      const cells = l => l.trim().replace(/^\||\|$/g, "").split("|").map(c => inline(c.trim()));
      out += "<table><tr>" + cells(line).map(c => "<th>" + c + "</th>").join("") + "</tr>";
      for (i += 2; i < lines.length && /^\s*\|.*\|\s*$/.test(lines[i]); ++i)
        out += "<tr>" + cells(lines[i]).map(c => "<td>" + c + "</td>").join("") + "</tr>";
      out += "</table>";
      continue;
    }
    if (line.trim() === "") { flush(); ++i; continue; }
    para.push(line);
    ++i;
  }
  flush();
  return out;
}
