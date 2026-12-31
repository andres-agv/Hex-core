"use strict";
// La página del móvil: el modo (HexChat / HexAgent), las herramientas del
// agente, el permiso que pide una de ellas y los ajustes del día a día. Va
// detrás de phone.js y usa lo suyo (`state`, `post`, `t`, `el`, `$`); phone.js
// la llama con cada estado nuevo (`applyAgent`).

// Los mismos temas y acentos que la ventana (Theme.qml).
const PALETTES = {
  graphite: { light: false, sidebar: "#191a1e", window: "#111215", surface: "#282b31", hover: "#32353d", hairline: "#33363e",
    code: "#1a1b1f", card: "#202226", text: "#ededea", soft: "#bbbcb8", muted: "#9a9b96", dim: "#80817c", danger: "#e58a7a" },
  black: { light: false, sidebar: "#0f0f10", window: "#000000", surface: "#1d1d1f", hover: "#29292b", hairline: "#2c2c2f",
    code: "#101011", card: "#171718", text: "#f1f1f1", soft: "#b9b9b9", muted: "#989898", dim: "#7b7b7b", danger: "#e58a7a" },
  light: { light: true, sidebar: "#f8f8f9", window: "#ffffff", surface: "#ececee", hover: "#e2e2e5", hairline: "#dddde0",
    code: "#f5f5f6", card: "#ffffff", text: "#1d1e21", soft: "#404146", muted: "#5b5c62", dim: "#707178", danger: "#c2513f" }
};
const ACCENTS = {
  mint: { dark: ["#7fd1b9", "#0f2b24"], light: ["#1f8f72", "#ffffff"] },
  blue: { dark: ["#8ab4f0", "#0f1f38"], light: ["#2f6fd0", "#ffffff"] },
  violet: { dark: ["#b9a3ec", "#241a3d"], light: ["#7350c8", "#ffffff"] },
  amber: { dark: ["#e6b86a", "#33240a"], light: ["#a86a0a", "#ffffff"] },
  rose: { dark: ["#ec9ab4", "#3a1522"], light: ["#c03a68", "#ffffff"] },
  neutral: { dark: ["#d4d4d0", "#1a1a1a"], light: ["#3d3e41", "#ffffff"] }
};

let sheet = "";        // la hoja abierta: "", "tools", "settings", "watchers" o "desk"
let lastLook = "";

// Safari 26 saca el color de arriba (bajo la hora) de lo fijo que hay arriba,
// pero no lo vuelve a mirar cuando ese color cambia: se quedaba con el tema
// de antes hasta cerrar el menú (que quita su sombra, un elemento fijo) o
// girar el móvil. Lo mismo a propósito: una franja fija del color nuevo que
// sale un momento y se va.
function refreshBar() {
  const strip = document.createElement("div");
  strip.style.cssText = "position:fixed;top:0;left:0;right:0;height:12px;z-index:100;pointer-events:none;background:"
    + getComputedStyle(document.documentElement).getPropertyValue("--window").trim();
  document.body.appendChild(strip);
  setTimeout(() => strip.remove(), 150);
}

function applyLook(theme, accent) {
  const look = theme + "/" + accent;
  if (look === lastLook) return;
  if (lastLook) setTimeout(refreshBar, 0);
  lastLook = look;
  const p = PALETTES[theme] || PALETTES.graphite;
  const a = (ACCENTS[accent] || ACCENTS.mint)[p.light ? "light" : "dark"];
  // Uno a uno en el estilo de la página: un <style> escrito aquí lo bloquea
  // la política de seguridad de la página (`style-src 'self'`).
  const root = document.documentElement.style;
  for (const k of ["sidebar", "window", "surface", "hover", "hairline", "code", "card", "text", "soft", "muted", "dim", "danger"])
    root.setProperty("--" + k, p[k]);
  const code = CODE_COLORS[p.light ? "light" : "dark"];
  for (const kind in code) root.setProperty("--code-" + kind, code[kind]);
  root.setProperty("--accent", a[0]);
  root.setProperty("--accent-text", a[1]);
  document.documentElement.style.colorScheme = p.light ? "light" : "dark";
  // La barra del sistema del móvil, del color de arriba; y para la próxima
  // vez que se abra, que no salga un momento con el tema de siempre.
  const bar = document.querySelector('meta[name="theme-color"]');
  if (bar) bar.setAttribute("content", p.window);
  localStorage.setItem("hexLook", look);
}
{
  const saved = (localStorage.getItem("hexLook") || "").split("/");
  if (saved.length === 2) applyLook(saved[0], saved[1]);
}

// Con cada estado: el modo, el permiso, el aspecto y la hoja abierta.
function applyAgent(s) {
  const agent = s.mode === "agent";
  document.querySelectorAll("#modeBar button").forEach(b => {
    b.classList.toggle("on", b.dataset.mode === s.mode);
    b.disabled = working(s) && b.dataset.mode !== s.mode;
  });
  $("toolsBtn").classList.toggle("hidden", !agent);
  if (s.options) applyLook(s.options.theme, s.options.accent);
  showPermission(s.permission || {});
  updatePlus(s);
  updateRing(s);
  if (typeof applyDesk === "function") applyDesk();
  if (typeof applyWatchers === "function") applyWatchers();
  if (sheet === "tools" && !agent) closeSheet();
  else if (sheet) renderSheet();
}

// ---- El permiso ----
function showPermission(p) {
  const box = $("permission");
  if (!p.tool) { box.classList.add("hidden"); return; }
  box.classList.remove("hidden");
  $("permTitle").textContent = p.title || "";
  $("permText").textContent = p.text || "";
  // Un comando: entero, y en rojo si es delicado; si pide administrador, la ventana sale en el PC.
  $("permCommand").textContent = p.command || "";
  $("permCommand").classList.toggle("hidden", !p.command);
  $("permCommand").classList.toggle("danger", !!p.danger);
  const warn = [p.danger ? p.danger : "", p.elevated ? t("permAdminPc") : ""].filter(Boolean).join(" ");
  $("permDanger").textContent = warn;
  $("permDanger").classList.toggle("hidden", !warn);
  const items = $("permItems");
  items.innerHTML = "";
  for (const it of p.items || []) {
    // `size` ya viene escrito («12.3 GB», «≥ 4 GB» si no dio tiempo a medirlo entero).
    const li = el("li", "", it.path + (it.size ? " · " + it.size : ""));
    items.appendChild(li);
  }
  if (p.total && (p.items || []).length > 1) items.appendChild(el("li", "total", t("permTotal") + " " + p.total));
  $("permAccept").textContent = p.accept || t("allow");
  $("permDecline").textContent = p.decline || t("deny");
  $("permAccept").onclick = () => answer(p.tool, p.serial, true);
  $("permDecline").onclick = () => answer(p.tool, p.serial, false);
}

// `serial`: a qué pregunta se contesta, para que un toque tardío no valga para otra.
async function answer(tool, serial, allow) {
  $("permAccept").disabled = $("permDecline").disabled = true;
  await post("/api/permission", { tool, serial, allow });
  $("permAccept").disabled = $("permDecline").disabled = false;
}

// ---- Las hojas ----
function openSheet(which) {
  sheet = which;
  closeDrawer();
  $("sheet").classList.remove("hidden");
  renderSheet();
}
function closeSheet() {
  sheet = "";
  $("sheet").classList.add("hidden");
  refreshBar();
}

function renderSheet() {
  if (sheet === "desk") { renderDeskFile(); return; }   // phone-desk.js
  if (sheet === "watchers") {                          // phone-watchers.js
    if (watchersShown === watchersStamp()) return;
    watchersShown = watchersStamp();
  }
  const body = $("sheetBody");
  const top = body.scrollTop;
  body.innerHTML = "";
  $("sheetTitle").textContent = t(sheet);
  if (sheet === "tools") renderTools(body);
  else if (sheet === "watchers") renderWatchers(body);
  else renderSettings(body);
  body.scrollTop = top;
}

function switchButton(on, onClick, disabled) {
  const b = el("button", "switch" + (on ? " on" : ""));
  b.disabled = !!disabled;
  b.onclick = onClick;
  return b;
}

function row(name, about, control, cls) {
  const r = el("div", "row" + (cls ? " " + cls : ""));
  const text = el("div", "row-text");
  text.appendChild(el("div", "row-name", name));
  if (about) text.appendChild(el("div", "row-about", about));
  r.appendChild(text);
  if (control) r.appendChild(control);
  return r;
}

function card(title, parent) {
  if (title) parent.appendChild(el("div", "card-title", title));
  const c = el("div", "card");
  parent.appendChild(c);
  return c;
}

// Como en la ventana: al apagar un tema, lo que cuelga de él deja de servir.
function toggleTool(id) {
  const tools = (state.agentTools || []).filter(other => other !== id);
  if (!(state.agentTools || []).includes(id)) tools.push(id);
  post("/api/tools", { tools });
}

function renderTools(body) {
  body.appendChild(el("p", "sheet-note", t("toolsHow")));
  const catalog = state.catalog || [];
  const on = id => (state.agentTools || []).includes(id);
  for (const topic of catalog.filter(c => !c.within)) {
    const c = card("", body);
    c.appendChild(row(topic.title, topic.offered === false ? t("notOffered") : topic.summary,
                      switchButton(on(topic.id), () => toggleTool(topic.id)), topic.offered === false ? "off" : ""));
    for (const tool of catalog.filter(x => x.within === topic.id)) {
      const about = tool.summary;
      c.appendChild(row(tool.title, about, switchButton(on(tool.id), () => toggleTool(tool.id), !on(topic.id)),
                        "sub" + (on(topic.id) ? "" : " off")));
    }
  }
}

function setOption(key, value) { post("/api/option", { key, value }); }

// El tema o el acento se ven al momento, con su marca; Hex lo confirma
// después con su estado.
function pickLook(key, value) {
  if (!state.options) return;
  state.options[key] = value;
  applyLook(state.options.theme, state.options.accent);
  renderSheet();
  setOption(key, value);
}

function choiceList(parent, items, current, onPick, disabled) {
  for (const it of items) {
    const b = el("button", "choice" + (it.file === current ? " on" : ""), it.label);
    b.disabled = !!disabled;
    b.onclick = () => { if (it.file !== current) onPick(it.file); };
    parent.appendChild(b);
  }
}

function renderSettings(body) {
  const o = state.options || {};
  const busy = working();
  // Los modelos: los de este equipo, o los del otro si el motor es prestado.
  const models = card(t("chatModel"), body);
  if (!(o.textModels || []).length) models.appendChild(row(t("noModels")));
  choiceList(models, o.textModels || [], o.chatModel, f => setOption("chatModel", f), busy);
  if ((o.imageModels || []).length || o.imageModel) {
    const images = card(t("imageModel"), body);
    choiceList(images, [{ file: "", label: t("none") }].concat(o.imageModels || []), o.imageModel || "",
               f => setOption("imageModel", f), state.imageWorking);
  }
  if (busy) body.appendChild(el("p", "sheet-note", t("modelBusy")));

  const answer = card(t("answers"), body);
  // El razonamiento no va aquí: se elige en el + de la caja, junto al mensaje.
  answer.appendChild(row(t("useWeb"), o.webAvailable === false ? t("webUnavailable") : t("useWebHow"),
                         switchButton(!!o.web, () => setOption("web", !o.web))));

  const look = card(t("look"), body);
  const themes = el("div", "swatches");
  for (const id of Object.keys(PALETTES)) {
    const p = PALETTES[id];
    // Su nombre: «themeGraphite», «themeBlack»… en phone-text.js.
    const b = el("button", "theme-chip" + (o.theme === id ? " on" : ""), t("theme" + id[0].toUpperCase() + id.slice(1)));
    b.style.background = p.window; b.style.color = p.text;
    b.onclick = () => pickLook("theme", id);
    themes.appendChild(b);
  }
  look.appendChild(themes);
  const accents = el("div", "swatches");
  const light = (PALETTES[o.theme] || PALETTES.graphite).light;
  for (const id of Object.keys(ACCENTS)) {
    const b = el("button", "swatch" + (o.accent === id ? " on" : ""));
    b.style.background = ACCENTS[id][light ? "light" : "dark"][0];
    b.setAttribute("aria-label", id);
    b.onclick = () => pickLook("accent", id);
    accents.appendChild(b);
  }
  look.appendChild(accents);
  body.appendChild(el("p", "sheet-note", t("onPcToo")));
}

// ---- El + de la caja: hacer o subir una foto y el razonamiento ----
function updatePlus(s) {
  $("cameraBtn").classList.toggle("hidden", !s.vision);
  $("libraryBtn").classList.toggle("hidden", !s.vision);
  $("thinkRow").classList.toggle("hidden", !s.canThink);
  // Con razonamiento puesto, el + lleva el acento, como el cerebro del PC.
  $("plusBtn").classList.toggle("thinking", !!s.canThink && s.thinking > 0);
  const bar = $("thinkBar");
  bar.innerHTML = "";
  ["thinkNo", "thinkLight", "thinkMedium", "thinkHigh"].forEach((k, i) => {
    const b = el("button", s.thinking === i ? "on" : "", t(k));
    b.onclick = () => { setOption("thinking", i); closePlus(); };
    bar.appendChild(b);
  });
}
function closePlus() { $("plusMenu").classList.add("hidden"); }
$("plusBtn").onclick = e => { e.stopPropagation(); $("plusMenu").classList.toggle("hidden"); };
$("cameraBtn").onclick = () => { closePlus(); $("cameraInput").click(); };
$("libraryBtn").onclick = () => { closePlus(); $("fileInput").click(); };
$("docBtn").onclick = () => { closePlus(); $("docInput").click(); };
document.addEventListener("click", e => {
  if (!$("plusMenu").contains(e.target)) closePlus();
});

// ---- El rosco del contexto ----
const RING = 2 * Math.PI * 8;
function ringText(s) {
  const n = x => Number(x).toLocaleString(lang);
  const used = s.contextLength > 0 ? Math.round(100 * Math.min(1, s.contextUsed / s.contextLength)) : 0;
  let text = t("contextTip").replace("%1", n(s.contextUsed)).replace("%2", n(s.contextLength)).replace("%3", used);
  if (s.compactions > 0) text += "\n" + t("trimmedTip").replace("%1", s.compactions);
  return text;
}
function updateRing(s) {
  const used = s.contextLength > 0 ? Math.min(1, s.contextUsed / s.contextLength) : 0;
  const fg = $("ringFg");
  fg.style.strokeDasharray = RING;
  fg.style.strokeDashoffset = RING * (1 - used);
  $("ringBtn").classList.toggle("empty", !(s.contextLength > 0));
  $("ringBtn").classList.toggle("full", used > 0.9);
  // La velocidad de la última respuesta, como en la tarjeta del motor del PC.
  const speed = s.tokensPerSecond > 0 && s.state === "ready" && !s.asleep;
  $("speed").textContent = speed ? s.tokensPerSecond.toLocaleString(lang, { maximumFractionDigits: 1 }) + " tok/s" : "";
  $("speed").classList.toggle("hidden", !speed);
  $("ringBtn").style.paddingRight = speed ? "" : "6px";
  if (!$("ringTip").classList.contains("hidden")) $("ringTip").textContent = ringText(s);
}
$("ringBtn").onclick = e => {
  e.stopPropagation();
  $("ringTip").textContent = ringText(state);
  $("ringTip").classList.toggle("hidden");
};
document.addEventListener("click", () => $("ringTip").classList.add("hidden"));

// ---- Botones ----
document.querySelectorAll("#modeBar button").forEach(b => {
  b.onclick = async () => {
    if (b.dataset.mode === state.mode) return;
    const r = await post("/api/mode", { mode: b.dataset.mode });
    if (r && r.ok) closeDrawer();
  };
});
$("toolsBtn").onclick = () => openSheet("tools");
$("settingsBtn").onclick = () => openSheet("settings");
$("sheetBack").onclick = closeSheet;

// Si el primer estado llegó antes que este fichero (se cargan por separado),
// phone.js no pudo llamar a `applyAgent`: sin esto, un permiso que ya esperaba
// al abrir la página no salía hasta el siguiente cambio de estado.
if (state && state.state) applyAgent(state);
