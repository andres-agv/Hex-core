"use strict";
// Las tarjetas que una herramienta deja con la respuesta. Llegan como datos
// (`kind` dice cuál es) y aquí se les ponen las palabras, en el idioma de Hex:
// el tiempo, encima, y lo que cambió en la mesa de trabajo, debajo
// (`deskCard`, en phone-desk.js). Usa `el` (phone-messages.js) y `t`.

// El cielo, a color: cada dibujo son capas [trazo, relleno, color de línea]
// sobre una rejilla de 24, las mismas que la ventana (app/SkyIcon.qml).
const SKY = {
  clear: [["M7.4 12a4.6 4.6 0 1 0 9.2 0a4.6 4.6 0 1 0 -9.2 0Z", "#F4B740", ""], ["M12 2.2v2 M12 19.8v2 M5.07 5.07l1.41 1.41 M17.52 17.52l1.41 1.41 M2.2 12h2 M19.8 12h2 M5.07 18.93l1.41-1.41 M17.52 6.48l1.41-1.41", "", "#F4B740"]],
  night: [["M20 14.5A8.5 8.5 0 1 1 9.5 4a6.6 6.6 0 0 0 10.5 10.5Z", "#C5CCF2", ""]],
  partly: [["M5.5 8.5a4 4 0 1 0 8 0a4 4 0 1 0 -8 0Z", "#F4B740", ""], ["M9.5 1.3v1.6 M2.3 8.5h1.6 M4.4 3.4l1.13 1.13 M14.6 3.4l-1.13 1.13", "", "#F4B740"], ["M8.5 20.5h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 8.6 11.6A4.5 4.5 0 0 0 8.5 20.5Z", "#CBD5E1", ""]],
  cloudy: [["M11 14h8a3 3 0 0 0 .4-5.97A4.2 4.2 0 0 0 11.1 7.3A3.4 3.4 0 0 0 11 14Z", "#94A3B8", ""], ["M5.5 19.5h9.5a3.7 3.7 0 0 0 .5-7.36A5 5 0 0 0 5.6 11.3A4.1 4.1 0 0 0 5.5 19.5Z", "#CBD5E1", ""]],
  fog: [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M5 17.5h14 M8 21h8", "", "#AAB4C0"]],
  drizzle: [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M9 17.5v1.5 M12 19v1.5 M15 17.5v1.5", "", "#5AA9E6"]],
  rain: [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M9.2 17l-1.2 4 M13 17l-1.2 4 M16.8 17l-1.2 4", "", "#5AA9E6"]],
  snow: [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M8.5 18h.01 M12 20.5h.01 M15.5 18h.01 M10.2 22h.01 M13.8 22h.01", "", "#A9D8F2"]],
  storm: [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#94A3B8", ""], ["M13 14.5l-3.5 4.5h2.6l-1.3 3.5 4.2-5h-2.7l1.7-3Z", "#F4B740", ""]],
};
// Los datos de debajo, a línea y del color del texto.
const FACT = {
  up: "M12 19V5 M5 12l7-7 7 7",
  down: "M12 5v14 M19 12l-7 7-7-7",
  drop: "M12 3s6 6.2 6 10.5a6 6 0 0 1-12 0C6 9.2 12 3 12 3Z",
  wind: "M3 9h10.5a2.5 2.5 0 1 0-2.5-2.5 M3 13h15a2.5 2.5 0 1 1-2.5 2.5 M3 17h7",
};

function skyIcon(name, cls) {
  const ns = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("class", cls);
  const layers = FACT[name] ? [[FACT[name], "", "currentColor"]] : SKY[name] || SKY.cloudy;
  layers.forEach(layer => {
    const path = document.createElementNS(ns, "path");
    path.setAttribute("d", layer[0]);
    path.setAttribute("fill", layer[1] || "none");
    path.setAttribute("stroke", layer[2] || "none");
    svg.appendChild(path);
  });
  return svg;
}

// Una fecha "2026-12-16" como día de aquí, y cuántos días faltan para ella.
function dayOf(iso) {
  const p = String(iso || "").split("-").map(Number);
  return new Date(p[0] || 1970, (p[1] || 1) - 1, p[2] || 1);
}
function daysAway(date) {
  const now = new Date();
  return Math.round((date - new Date(now.getFullYear(), now.getMonth(), now.getDate())) / 86400000);
}
function capital(s) { return s.charAt(0).toUpperCase() + s.slice(1); }

// «Hoy, martes 15», «Mañana, miércoles 16» o, si ya no lo es, la fecha.
function dayTitle(iso) {
  const date = dayOf(iso), away = daysAway(date);
  if (away === 0 || away === 1)
    return t(away ? "wxTomorrow" : "wxToday") + ", " + date.toLocaleDateString(lang, { weekday: "long", day: "numeric" });
  return capital(date.toLocaleDateString(lang, { weekday: "long", day: "numeric", month: "long" }));
}

function weatherCard(c) {
  const card = el("div", "wx");
  const top = el("div", "wx-top"), info = el("div", "wx-info");
  info.appendChild(el("div", "wx-day", dayTitle(c.date)));
  // Lo de ahora solo viene con el día de hoy; de otro día, la máxima.
  const now = typeof c.temp === "number";
  info.appendChild(el("div", "wx-temp", (now ? c.temp : c.max) + "°"));
  info.appendChild(el("div", "wx-sky", t("wx_" + c.sky)));
  info.appendChild(el("div", "wx-place", c.region ? c.place + " · " + c.region : c.place));
  top.appendChild(info);
  top.appendChild(skyIcon(c.night && c.sky === "clear" ? "night" : c.sky, "wx-icon"));
  card.appendChild(top);

  const facts = el("div", "wx-facts");
  const fact = (icon, text) => {
    const f = el("span", "");
    f.appendChild(skyIcon(icon, "wx-mini"));
    f.appendChild(document.createTextNode(text));
    facts.appendChild(f);
  };
  if (now) fact("up", c.max + "°");
  fact("down", c.min + "°");
  if (typeof c.rain === "number") fact("drop", c.rain + " %");
  if (typeof c.wind === "number") fact("wind", c.wind + " km/h");
  card.appendChild(facts);

  if (c.days && c.days.length) {
    const days = el("div", "wx-days");
    c.days.forEach(d => {
      const day = el("div", "");
      day.appendChild(el("div", "wx-dim", capital(dayOf(d.date).toLocaleDateString(lang, { weekday: "short" }).replace(".", ""))));
      day.appendChild(skyIcon(d.sky, "wx-small"));
      const temps = el("div", "", d.max + "° ");
      temps.appendChild(el("span", "wx-dim", d.min + "°"));
      day.appendChild(temps);
      days.appendChild(day);
    });
    card.appendChild(days);
  }

  // De dónde sale y de cuándo es: una conversación de hace días no engaña.
  const asked = String(c.asked || "").split("T"), when = dayOf(asked[0]);
  const hour = asked[1] || "";
  const told = daysAway(when) === 0 ? t("wxAskedToday").replace("%1", hour)
    : t("wxAskedOn").replace("%1", when.toLocaleDateString(lang, { day: "numeric", month: "short" })).replace("%2", hour);
  card.appendChild(el("div", "wx-from", (c.source || "") + " · " + told));
  return card;
}

// Las tarjetas de encima de una respuesta; las de un tipo que no se conoce
// no salen.
function cardsBox(cards) {
  const box = el("div", "cards");
  (cards || []).forEach(c => { if (c.kind === "weather") box.appendChild(weatherCard(c)); });
  return box.childNodes.length ? box : null;
}

// Las de la mesa, de la respuesta de la fila `row`. `index` es la posición de
// cada una entre todas las del mensaje: es lo que se le dice a Hex al deshacer.
function deskChangesBox(cards, row) {
  if (typeof deskCard !== "function") return null;
  const box = el("div", "cards desk-changes");
  (cards || []).forEach((c, index) => { if (c.kind === "desk") box.appendChild(deskCard(c, row, index)); });
  return box.childNodes.length ? box : null;
}
