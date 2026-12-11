"use strict";
// La página de Hex para el móvil (phone.html): emparejar, la conversación y
// sus eventos. El Markdown está en phone-markdown.js.
const TEXT = {
  en: {
    pairTitle: "Hex on your phone",
    pairHow: "Open Hex on your computer, go to Settings › External access, turn on Local network or Tailscale and scan the QR code with this phone.",
    pairBusy: "Pairing…",
    handoff: "Code for the home screen app",
    handoffHow: "Copy this code, open Hex from the home screen and paste it there. It works once, for 10 minutes.",
    pairPaste: "Or paste the pairing link here", pairGo: "Pair",
    pairPasteHow: "Added to the home screen, Hex is paired separately from the browser: it needs its own code.",
    pairExpired: "That QR code has expired or was already used. Make a new one in Hex and scan it again.",
    pairWrong: "That QR code is not valid. Make a new one in Hex and scan it again.",
    pairLost: "This phone is no longer paired with Hex. Scan the QR code again to use it.",
    pairNet: "Hex did not answer. Check that the computer and the phone are on the same network.",
    newChat: "New conversation", placeholder: "Write to Hex…", hello: "What shall we work on today?",
    ready: "Ready", asleep: "Resting · wakes up when you write", loading: "Loading the model…",
    generating: "Answering…", failed: "The engine failed", idle: "No model loaded", image: "Creating an image…",
    offline: "No connection with Hex. Retrying…", pinned: "Pinned", today: "Today", yesterday: "Yesterday",
    week: "Previous 7 days", month: "Previous 30 days", older: "Older",
    thinking: "Reasoning", sources: "Pages visited", cancelled: "Stopped.", maxTokens: "The answer was cut short.",
    contextFull: "The conversation no longer fits.", onPc: "%1 created image(s): see them on the computer.",
    fileOnPc: "On the computer", fileByModel: "Written by the model", fileView: "View", fileSave: "Download", fileSaving: "Downloading…", fileFailed: "Could not download the file.", sendFailed: "Could not send: Hex is busy.",
    tooBig: "The photo is too large.", generatingImage: "Creating the image…",
    tool_web_search: "Web search", tool_web_read: "Page read", tool_web_download: "File offered",
    tool_create_document: "Document created", tool_create_image: "Image created", toolFailed: "failed", unsecured: ""
  },
  es: {
    pairTitle: "Hex en tu móvil",
    pairHow: "Abre Hex en el ordenador, ve a Configuración › Acceso externo, enciende Red local o Tailscale y escanea el código QR con este móvil.",
    pairBusy: "Emparejando…",
    handoff: "Código para la app de la pantalla de inicio",
    handoffHow: "Copia este código, abre Hex desde la pantalla de inicio y pégalo allí. Vale una vez, durante 10 minutos.",
    pairPaste: "O pega aquí el enlace de emparejar", pairGo: "Emparejar",
    pairPasteHow: "Añadido a la pantalla de inicio, Hex se empareja aparte del navegador: necesita su propio código.",
    pairExpired: "Ese código QR ha caducado o ya se usó. Genera otro en Hex y vuelve a escanearlo.",
    pairWrong: "Ese código QR no vale. Genera otro en Hex y vuelve a escanearlo.",
    pairLost: "Este móvil ya no está emparejado con Hex. Vuelve a escanear el código QR para usarlo.",
    pairNet: "Hex no contesta. Comprueba que el ordenador y el móvil están en la misma red.",
    newChat: "Nueva conversación", placeholder: "Escribe a Hex…", hello: "¿En qué trabajamos hoy?",
    ready: "Listo", asleep: "En reposo · despierta al escribir", loading: "Cargando el modelo…",
    generating: "Respondiendo…", failed: "El motor falló", idle: "Sin modelo cargado", image: "Creando una imagen…",
    offline: "Sin conexión con Hex. Reintentando…", pinned: "Ancladas", today: "Hoy", yesterday: "Ayer",
    week: "Últimos 7 días", month: "Últimos 30 días", older: "Anteriores",
    thinking: "Razonamiento", sources: "Páginas visitadas", cancelled: "Parada.", maxTokens: "La respuesta se cortó.",
    contextFull: "La conversación ya no cabe.", onPc: "%1 imagen(es) creada(s): míralas en el ordenador.",
    fileOnPc: "En el ordenador", fileByModel: "Escrito por el modelo", fileView: "Ver", fileSave: "Descargar", fileSaving: "Descargando…", fileFailed: "No se pudo descargar el archivo.", sendFailed: "No se pudo enviar: Hex está ocupado.",
    tooBig: "La foto es demasiado grande.", generatingImage: "Creando la imagen…",
    tool_web_search: "Búsqueda web", tool_web_read: "Página leída", tool_web_download: "Archivo ofrecido",
    tool_create_document: "Documento creado", tool_create_image: "Imagen creada", toolFailed: "falló", unsecured: ""
  }
};
let lang = (navigator.language || "en").slice(0, 2) === "es" ? "es" : "en";
const t = k => (TEXT[lang] || TEXT.en)[k] || TEXT.en[k] || k;
const $ = id => document.getElementById(id);

let key = localStorage.getItem("hexKey") || "";
let state = {}, messages = [], conversations = { current: 0, list: [] };
let pending = [];          // fotos elegidas: {data (base64), url}
let imageCache = new Map();
let streamAbort = null, retry = 0;
// La respuesta en curso sale letra a letra entre un evento y el siguiente,
// en vez de a saltos: `shown` es cuánto se enseña de la fila `row`.
let pace = { row: -1, shown: 0, frame: 0, last: 0 };

function applyText() {
  document.documentElement.lang = lang;
  document.querySelectorAll("[data-t]").forEach(e => e.textContent = t(e.dataset.t));
  $("input").placeholder = t("placeholder");
  $("pairLink").placeholder = t("pairPaste");
}

// ---- Emparejar ----
function deviceName() {
  const ua = navigator.userAgent;
  if (/iPhone/.test(ua)) return "iPhone";
  if (/iPad/.test(ua)) return "iPad";
  const m = ua.match(/Android[^;]*;\s*([^;)]+?)(?:\s+Build|\))/);
  if (m && m[1] && !/^(K|wv)$/.test(m[1].trim())) return m[1].trim();
  if (/Android/.test(ua)) return "Android";
  return "Navegador";
}

function showPair(message, error) {
  $("app").classList.add("hidden");
  $("pair").classList.remove("hidden");
  $("pairText").textContent = message || t("pairHow");
  $("pairError").textContent = error || "";
  applyText();
}

async function pairWith(code) {
  showPair(t("pairBusy"));
  try {
    const r = await fetch("/api/pair", { method: "POST", headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ code, name: deviceName() }) });
    const j = await r.json().catch(() => ({}));
    if (!r.ok || !j.key) {
      showPair(t("pairHow"), j.error === "wrong" ? t("pairWrong") : t("pairExpired"));
      return;
    }
    key = j.key;
    localStorage.setItem("hexKey", key);
    start();
  } catch (e) {
    showPair(t("pairHow"), t("pairNet"));
  }
}

// ---- Conexión con Hex: eventos de la conversación ----
function start() {
  $("pair").classList.add("hidden");
  $("app").classList.remove("hidden");
  applyText();
  connect();
}

async function connect() {
  if (streamAbort) streamAbort.abort();
  streamAbort = new AbortController();
  let response;
  try {
    response = await fetch("/api/events", { headers: { Authorization: "Bearer " + key }, signal: streamAbort.signal });
  } catch (e) { return reconnect(); }
  if (response.status === 401) {
    key = ""; localStorage.removeItem("hexKey");
    showPair(t("pairHow"), t("pairLost"));
    return;
  }
  if (!response.ok || !response.body) return reconnect();
  const reader = response.body.getReader();
  const decoder = new TextDecoder();
  let buffer = "";
  try {
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      buffer += decoder.decode(value, { stream: true });
      let cut;
      while ((cut = buffer.indexOf("\n\n")) >= 0) {
        const block = buffer.slice(0, cut);
        buffer = buffer.slice(cut + 2);
        let name = "message", data = "";
        for (const line of block.split("\n")) {
          if (line.startsWith("event: ")) name = line.slice(7);
          else if (line.startsWith("data: ")) data += (data ? "\n" : "") + line.slice(6);
        }
        if (data) handle(name, JSON.parse(data));
      }
    }
  } catch (e) { /* cortada */ }
  reconnect();
}

function reconnect() {
  if (!key) return;
  $("banner").textContent = t("offline");
  $("banner").classList.remove("hidden");
  const wait = Math.min(10000, 1000 * Math.pow(1.6, retry++));
  setTimeout(connect, wait);
}

function handle(name, data) {
  if (name === "snapshot") {
    retry = 0;
    $("banner").classList.add("hidden");
    setState(data);
    conversations = data.conversations;
    renderConversations();
    setMessages(data.messages);
  } else if (name === "state") {
    setState(data);
  } else if (name === "message") {
    const stick = nearBottom();
    messages[data.index] = data.message;
    renderMessage(data.index);
    updateHello();
    if (stick) scrollDown();
  } else if (name === "messages") {
    setMessages(data.messages);
  } else if (name === "conversations") {
    const changed = conversations.current !== data.current;
    conversations = data;
    renderConversations();
    if (changed) imageCache.clear();
  }
}

// ---- Estado ----
function setState(s) {
  const was = state.state;
  state = s;
  if (s.lang && TEXT[s.lang] && s.lang !== lang) { lang = s.lang; applyText(); renderConversations(); }
  const dot = $("dot");
  dot.className = "dot " + ({ ready: "ready", generating: "busy", loading: "busy", failed: "failed" }[s.state] || "");
  let text = s.state === "ready" ? (s.asleep ? t("asleep") : t("ready")) : t(s.state);
  if (s.imageWorking) text = t("image");
  if (s.state === "failed" && s.error) text = s.error;
  $("stateText").textContent = (s.model && s.state === "ready" ? s.model + " · " : "") + text;
  $("photoBtn").classList.toggle("hidden", !s.vision);
  updateComposer();
  // La última respuesta se pinta distinto mientras se genera (va saliendo
  // poco a poco): si el aviso de que ha terminado llega después de su último
  // texto, se pinta otra vez, ya entera. Al empezar a generar no: el último
  // mensaje aún es la respuesta anterior, y se quedaría a medio salir.
  if (was === "generating" && s.state !== "generating" && messages.length)
    renderMessage(messages.length - 1);
}

function updateComposer() {
  const generating = state.state === "generating";
  const btn = $("sendBtn");
  btn.classList.toggle("stop", generating);
  $("sendIcon").innerHTML = generating ? '<rect x="5" y="5" width="14" height="14" rx="2"/>'
                                       : '<path d="M12 19V5M5 12l7-7 7 7"/>';
  const hasContent = $("input").value.trim() !== "" || pending.length > 0;
  btn.disabled = !generating && (state.state !== "ready" || !hasContent);
}

// ---- Mensajes ----
const list = $("list");
function nearBottom() { return list.scrollHeight - list.scrollTop - list.clientHeight < 120; }
function scrollDown() { list.scrollTop = list.scrollHeight; }

function setMessages(all) {
  messages = all.slice();
  imageCache.forEach(url => URL.revokeObjectURL(url));
  imageCache.clear();
  list.innerHTML = "";
  for (let i = 0; i < messages.length; ++i) renderMessage(i);
  updateHello();
  scrollDown();
}

function updateHello() {
  let hello = $("hello");
  if (messages.length === 0 && !hello) {
    hello = document.createElement("div");
    hello.id = "hello"; hello.className = "empty";
    hello.innerHTML = '<img src="/icon.png" alt=""><h1></h1>';
    hello.querySelector("h1").textContent = t("hello");
    list.appendChild(hello);
  } else if (messages.length > 0 && hello) {
    hello.remove();
  }
}

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function renderMessage(i) {
  const m = messages[i];
  let node = list.querySelector('[data-row="' + i + '"]');
  const fresh = el("div", "msg " + (m.role === "user" ? "user" : "model"));
  fresh.dataset.row = i;
  if (m.role === "user") {
    if (m.images > 0) {
      const pics = el("div", "pics");
      for (let k = 0; k < m.images; ++k) pics.appendChild(remoteImage("row=" + i + "&i=" + k));
      fresh.appendChild(pics);
    }
    if (m.documents && m.documents.length) {
      const chips = el("div", "chips");
      m.documents.forEach(d => chips.appendChild(el("span", "chip", d)));
      fresh.appendChild(chips);
    }
    if (m.text) fresh.appendChild(el("div", "bubble", m.text));
  } else {
    const last = i === messages.length - 1 && state.state === "generating";
    if (m.activity) {
      const a = el("div", "activity");
      a.appendChild(el("span", "spinner"));
      a.appendChild(el("span", "", m.activity));
      fresh.appendChild(a);
    } else if (m.tools && m.tools.length) {
      fresh.appendChild(el("div", "sources", toolsText(m.tools)));
    }
    if (m.thinking) {
      const d = el("details", "thinking");
      const old = node && node.querySelector("details.thinking");
      if (old && old.open) d.open = true;
      d.appendChild(el("summary", "", t("thinking")));
      d.appendChild(el("div", "", m.thinking));
      fresh.appendChild(d);
    }
    if (m.sources && m.sources.length) {
      const s = el("div", "sources", t("sources") + ": ");
      m.sources.forEach((src, k) => {
        if (k) s.appendChild(document.createTextNode(" · "));
        const a = el("a", "", src.host || src.title || src.url);
        a.href = src.url; a.target = "_blank"; a.rel = "noopener noreferrer";
        s.appendChild(a);
      });
      fresh.appendChild(s);
    }
    const text = m.text || "";
    // Lo dicho antes de pedir la imagen va encima de ella, y el resto debajo.
    const lead = el("div", "answer lead");
    fresh.appendChild(lead);
    if (m.generated > 0) {
      const pics = el("div", "answer-pics");
      for (let k = 0; k < m.generated; ++k) pics.appendChild(remoteImage("row=" + i + "&gen=" + k));
      fresh.appendChild(pics);
    }
    if (m.generating) fresh.appendChild(el("div", "meta", t("generatingImage")));
    // `writing`: la respuesta ya se está escribiendo (no mientras razona).
    const answer = el("div", "answer main" + (last && !m.activity && text ? " writing" : ""));
    fresh.appendChild(answer);
    // Al acabar, lo que faltaba por enseñar también sale seguido.
    if (last || (pace.row === i && pace.shown < text.length)) {
      if (pace.row !== i) { pace.row = i; pace.shown = 0; }
      fillAnswer(fresh, m, paced(text));
      if (pace.shown < text.length) startPace();
    } else {
      if (pace.row === i) pace.row = -1;
      fillAnswer(fresh, m, text);
    }
    // Los archivos ofrecidos: el de la red lo baja el móvil de su página; el
    // documento creado por el modelo se le pide a Hex.
    if (m.files && m.files.length) {
      const box = el("div", "files");
      m.files.forEach((f, k) => {
        // Como la tarjeta de la ventana: qué es, su nombre en una línea, de
        // dónde viene, y los botones de ver y de descargar.
        const card = el("div", "file");
        const dot = f.name.lastIndexOf(".");
        card.appendChild(el("span", "file-kind", dot > 0 && f.name.length - dot <= 6 ? f.name.slice(dot + 1).toUpperCase() : "·"));
        const info = el("div", "file-info");
        info.appendChild(el("span", "file-name", shortName(f.name)));
        info.appendChild(el("span", "file-from", f.document ? t("fileByModel")
          : f.url ? [sizeText(f.size), f.host].filter(x => x).join(" · ") : t("fileOnPc")));
        card.appendChild(info);
        if (f.url || f.document) {
          const acts = el("div", "file-acts");
          const view = el("a", "file-btn", t("fileView")), save = el("a", "file-btn", t("fileSave"));
          if (f.url) {
            // El de la red se ve en su página; para descargarlo lo baja Hex en
            // el ordenador y se lo pasa al móvil (un enlace a otro sitio no
            // se puede forzar a descargar).
            view.href = f.url; view.target = "_blank"; view.rel = "noopener noreferrer";
            save.href = "#";
            save.onclick = e => {
              e.preventDefault();
              if (save.classList.contains("busy")) return;
              save.classList.add("busy");
              save.textContent = t("fileSaving");
              download("row=" + i + "&i=" + k, f.name, false).then(() => {
                save.classList.remove("busy");
                save.textContent = t("fileSave");
              });
            };
          } else {
            view.href = save.href = "#";
            view.onclick = e => { e.preventDefault(); download("row=" + i + "&i=" + k, f.name, true); };
            save.onclick = e => { e.preventDefault(); download("row=" + i + "&i=" + k, f.name, false); };
          }
          acts.appendChild(view); acts.appendChild(save);
          card.appendChild(acts);
        }
        box.appendChild(card);
      });
      fresh.appendChild(box);
    }
    const note = noteText(m.note);
    if (note) fresh.appendChild(el("div", m.note === "cancelled" ? "meta" : "note", note));
  }
  if (node) list.replaceChild(fresh, node); else list.appendChild(fresh);
}

// Pone lo que se enseña de la respuesta: lo de antes de la imagen encima de
// ella (`said`, como en la ventana) y lo demás debajo.
function fillAnswer(node, m, shown) {
  const text = m.text || "";
  const said = m.said > 0 && m.said <= text.length ? m.said : 0;
  const lead = node.querySelector(".answer.lead"), main = node.querySelector(".answer.main");
  const before = shown.slice(0, said), after = shown.slice(said);
  lead.innerHTML = before ? markdown(before) : "";
  lead.hidden = !before;
  main.innerHTML = after ? markdown(after) : "";
  main.hidden = !after && !main.classList.contains("writing");
  if (main.classList.contains("writing")) fadeTail(main);
}

// Las últimas letras de la respuesta que está saliendo se desvanecen, como en
// la ventana: cada una algo más clara que la anterior. El código se deja.
const FADE_LETTERS = 28;
function fadeTail(root) {
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
  const nodes = [];
  while (walker.nextNode())
    if (walker.currentNode.nodeValue && !walker.currentNode.parentElement.closest("pre")) nodes.push(walker.currentNode);
  let left = FADE_LETTERS;
  for (let n = nodes.length - 1; n >= 0 && left > 0; --n) {
    const node = nodes[n];
    const letters = Array.from(node.nodeValue);   // sin partir un emoji
    const take = Math.min(left, letters.length);
    const tail = document.createDocumentFragment();
    for (let k = letters.length - take; k < letters.length; ++k) {
      const span = document.createElement("span");
      // La última, casi invisible; la más antigua de las que se desvanecen, casi entera.
      span.style.opacity = String((FADE_LETTERS - left + letters.length - k) / (FADE_LETTERS + 1));
      span.textContent = letters[k];
      tail.appendChild(span);
    }
    node.nodeValue = letters.slice(0, letters.length - take).join("");
    node.parentNode.insertBefore(tail, node.nextSibling);
    left -= take;
  }
}

// Lo que se enseña de la respuesta en curso, sin partir un emoji.
function paced(text) {
  let n = Math.min(Math.floor(pace.shown), text.length);
  if (n > 0 && n < text.length) {
    const c = text.charCodeAt(n - 1);
    if (c >= 0xD800 && c <= 0xDBFF) --n;
  }
  return text.slice(0, n);
}

// Lo pendiente sale en unos 120 ms (lo que tarda en llegar el siguiente
// trozo), y nunca a menos de 60 letras por segundo: así no se queda atrás.
function startPace() {
  if (pace.frame) return;
  pace.last = performance.now();
  pace.frame = requestAnimationFrame(stepPace);
}
function stepPace(now) {
  pace.frame = 0;
  const m = messages[pace.row];
  const node = m && list.querySelector('[data-row="' + pace.row + '"]');
  if (!node) return;
  const text = m.text || "";
  const dt = Math.min((now - pace.last) / 1000, 0.1);
  pace.last = now;
  const left = text.length - pace.shown;
  if (left <= 0) { pace.shown = text.length; return; }
  const before = Math.floor(pace.shown);
  pace.shown = Math.min(text.length, pace.shown + Math.max(left / 0.12, 60) * dt);
  if (Math.floor(pace.shown) !== before) {
    const stick = nearBottom();
    fillAnswer(node, m, paced(text));
    if (stick) scrollDown();
  }
  pace.frame = requestAnimationFrame(stepPace);
}

// «Búsqueda web ×2 · Página leída · 14 s», como en la ventana.
function toolsText(tools) {
  const parts = [];
  let ms = 0;
  for (const tool of tools) {
    let part = t("tool_" + tool.name);
    if (part === "tool_" + tool.name) part = tool.name;
    if (tool.count > 1) part += " ×" + tool.count;
    if (tool.failed > 0) part += " (" + (tool.failed === tool.count ? t("toolFailed") : tool.failed + " " + t("toolFailed")) + ")";
    parts.push(part);
    ms += tool.ms || 0;
  }
  if (ms >= 100) parts.push(ms < 10000 ? (ms / 1000).toFixed(1) + " s" : Math.round(ms / 1000) + " s");
  return parts.join(" · ");
}

function noteText(note) {
  if (!note) return "";
  return { cancelled: t("cancelled"), max_tokens: t("maxTokens"), context_full: t("contextFull") }[note] || note;
}

// Baja un documento de Hex (con la clave, que un enlace no puede llevar) y
// se lo entrega al móvil como una descarga.
function shortName(name) {
  return name.length > 30 ? name.slice(0, 17) + "…" + name.slice(-11) : name;
}
function sizeText(bytes) {
  if (!(bytes >= 0)) return "";
  if (bytes < 1024) return bytes + " B";
  if (bytes < 1048576) return Math.round(bytes / 1024) + " KB";
  return (bytes / 1048576).toFixed(1) + " MB";
}

async function download(query, name, view) {
  // La pestaña se abre ya, con el toque: después de esperar al archivo el
  // navegador no dejaría abrirla.
  const tab = view ? window.open("", "_blank") : null;
  try {
    const r = await fetch("/api/file?" + query, { headers: { Authorization: "Bearer " + key } });
    if (!r.ok) throw 0;
    const url = URL.createObjectURL(await r.blob());
    if (tab) { tab.location = url; return; }
    if (view) { location.href = url; return; }
    const a = el("a");
    a.href = url; a.download = name;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
  } catch (e) { if (tab) tab.close(); flash(t("fileFailed")); }
}

function remoteImage(query) {
  const img = el("img");
  img.alt = "";
  const cached = imageCache.get(query);
  if (cached) { img.src = cached; return img; }
  fetch("/api/image?" + query, { headers: { Authorization: "Bearer " + key } })
    .then(r => r.ok ? r.blob() : null)
    .then(b => {
      if (!b) return;
      const url = URL.createObjectURL(b);
      imageCache.set(query, url);
      img.src = url;
    }).catch(() => {});
  return img;
}

// ---- Conversaciones ----
function periodOf(iso) {
  const d = new Date(iso), now = new Date();
  const day = x => new Date(x.getFullYear(), x.getMonth(), x.getDate()).getTime();
  const days = Math.round((day(now) - day(d)) / 86400000);
  return days <= 0 ? "today" : days === 1 ? "yesterday" : days <= 7 ? "week" : days <= 30 ? "month" : "older";
}

function renderConversations() {
  const box = $("convList");
  box.innerHTML = "";
  let group = null, title = "Hex";
  for (const c of conversations.list) {
    const g = c.pinned ? "pinned" : periodOf(c.updated);
    if (g !== group) { box.appendChild(el("div", "group", t(g))); group = g; }
    const b = el("button", "conv" + (c.id === conversations.current ? " current" : ""), c.title);
    b.onclick = () => { post("/api/open", { id: c.id }); closeDrawer(); };
    box.appendChild(b);
    if (c.id === conversations.current) title = c.title;
  }
  $("title").textContent = title;
}

function openDrawer() { $("drawer").classList.add("open"); $("shade").classList.remove("hidden"); }
function closeDrawer() { $("drawer").classList.remove("open"); $("shade").classList.add("hidden"); }

// ---- Enviar ----
async function post(path, body) {
  try {
    const r = await fetch(path, { method: "POST", headers: { Authorization: "Bearer " + key, "Content-Type": "application/json" },
      body: JSON.stringify(body || {}) });
    if (r.status === 401) { key = ""; localStorage.removeItem("hexKey"); showPair(t("pairHow"), t("pairLost")); }
    return r;
  } catch (e) { return null; }
}

async function send() {
  if (state.state === "generating") { post("/api/stop"); return; }
  const text = $("input").value;
  if (!text.trim() && !pending.length) return;
  const images = pending.map(p => p.data);
  $("sendBtn").disabled = true;
  const r = await post("/api/send", { text, images });
  if (r && r.ok) {
    $("input").value = "";
    pending = [];
    renderAttachments();
    autosize();
    scrollDown();
  } else if (r && r.status === 413) {
    flash(t("tooBig"));
  } else if (r) {
    flash(t("sendFailed"));
  }
  updateComposer();
}

function flash(text) {
  const b = $("banner");
  b.textContent = text;
  b.classList.remove("hidden");
  setTimeout(() => { if (b.textContent === text) b.classList.add("hidden"); }, 4000);
}

// Las fotos se reducen en el móvil (lado mayor 1600 px, JPEG): el modelo no
// necesita más y así viajan rápido.
function shrink(file) {
  return new Promise((resolve, reject) => {
    const url = URL.createObjectURL(file);
    const img = new Image();
    img.onload = () => {
      const scale = Math.min(1, 1600 / Math.max(img.width, img.height));
      const c = document.createElement("canvas");
      c.width = Math.round(img.width * scale); c.height = Math.round(img.height * scale);
      const g = c.getContext("2d");
      g.fillStyle = "#fff"; g.fillRect(0, 0, c.width, c.height);
      g.drawImage(img, 0, 0, c.width, c.height);
      URL.revokeObjectURL(url);
      const dataUrl = c.toDataURL("image/jpeg", 0.86);
      resolve({ data: dataUrl.split(",")[1], url: dataUrl });
    };
    img.onerror = () => { URL.revokeObjectURL(url); reject(); };
    img.src = url;
  });
}

function renderAttachments() {
  const row = $("attachRow");
  row.innerHTML = "";
  row.classList.toggle("hidden", pending.length === 0);
  pending.forEach((p, k) => {
    const th = el("div", "thumb");
    const img = el("img"); img.src = p.url; th.appendChild(img);
    const x = el("button", "", "×");
    x.onclick = () => { pending.splice(k, 1); renderAttachments(); updateComposer(); };
    th.appendChild(x);
    row.appendChild(th);
  });
}

function autosize() {
  const a = $("input");
  a.style.height = "auto";
  a.style.height = Math.min(a.scrollHeight, window.innerHeight * 0.4) + "px";
}

$("menuBtn").onclick = openDrawer;
$("closeDrawer").onclick = closeDrawer;
$("shade").onclick = closeDrawer;
$("newBtn").onclick = () => post("/api/new");
$("drawerNew").onclick = () => { post("/api/new"); closeDrawer(); };
$("sendBtn").onclick = send;
$("photoBtn").onclick = () => $("fileInput").click();
$("fileInput").onchange = async e => {
  for (const f of e.target.files) {
    if (pending.length >= 6) break;
    try { pending.push(await shrink(f)); } catch (err) {}
  }
  e.target.value = "";
  renderAttachments();
  updateComposer();
};
$("input").addEventListener("input", () => { autosize(); updateComposer(); });
document.addEventListener("visibilitychange", () => {
  // Al volver a la página tras un rato en segundo plano, se reconecta en el acto.
  if (document.visibilityState === "visible" && key && !$("banner").classList.contains("hidden")) { retry = 0; connect(); }
});

// Un código nuevo para emparejar otro sitio de este mismo móvil.
$("handoffBtn").onclick = async () => {
  const r = await post("/api/paircode");
  const j = r && r.ok ? await r.json().catch(() => ({})) : {};
  if (!j.code) return;
  $("handoffCode").value = j.code;
  $("handoffBox").classList.remove("hidden");
  $("handoffCode").focus();
  $("handoffCode").select();
  try { document.execCommand("copy"); } catch (e) {}
};

// El enlace pegado a mano (entero, o solo su clave).
$("pairGo").onclick = () => {
  const pasted = $("pairLink").value.trim();
  const code = (pasted.match(/pair=([A-Za-z0-9_-]+)/) || pasted.match(/^([A-Za-z0-9_-]{8,})$/) || [])[1];
  if (!code) { showPair(t("pairHow"), t("pairWrong")); return; }
  $("pairLink").value = "";
  pairWith(code);
};

// ---- Arranque ----
applyText();
const code = (location.hash.match(/pair=([A-Za-z0-9_-]+)/) || [])[1];
if (code) history.replaceState(null, "", location.pathname);
// Ya emparejado, un código en la dirección no hace falta (y puede estar gastado).
if (key) start();
else if (code) pairWith(code);
else showPair();
