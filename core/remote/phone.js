"use strict";
// La página de Hex para el móvil (phone.html): emparejar, la conversación y
// sus eventos. El Markdown está en phone-markdown.js, los textos en
// phone-text.js y cómo se pinta cada mensaje en phone-messages.js.
const $ = id => document.getElementById(id);

let key = localStorage.getItem("hexKey") || "";
let state = {}, messages = [], conversations = { current: 0, list: [] };
let pending = [];          // fotos elegidas: {data (base64), url}
let pendingDocs = [];      // ficheros elegidos: {name, data (base64)}
const MAX_DOCS = 4, MAX_DOC_BYTES = 8 * 1024 * 1024;
let imageCache = new Map();
// Una sola conexión viva y un solo reintento pendiente: la que se corta porque
// otra la sustituye no reintenta (si no, las dos se cortaban la una a la otra
// sin fin tras reiniciar Hex).
let streamAbort = null, retry = 0, retryTimer = 0;
// Si se está oyendo a Hex, y cuándo se le oyó por última vez.
let connected = false, heard = 0;
// La respuesta en curso sale letra a letra entre un evento y el siguiente,
// en vez de a saltos: `shown` es cuánto se enseña de la fila `row`.
let pace = { row: -1, shown: 0, frame: 0, last: 0, painted: -1 };

function applyText() {
  document.documentElement.lang = lang;
  document.querySelectorAll("[data-t]").forEach(e => e.textContent = t(e.dataset.t));
  $("input").placeholder = t("placeholder");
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

// Se entra con la cuenta de este Hex. Sin cuenta todavía, la página ofrece
// crearla. `creating` dice cuál de las dos se enseña.
let creating = false;

// Sin formulario: «Conectando…», o un error con Reintentar.
function showPair(message, error) {
  $("app").classList.add("hidden");
  $("pair").classList.remove("hidden");
  $("login").classList.add("hidden");
  $("pairText").textContent = message || "";
  $("pairError").textContent = error || "";
  $("pairGo").classList.toggle("hidden", !error);
  applyText();
}

function showLogin(error) {
  showPair(t(creating ? "setupHow" : "loginHow"), error);
  $("pairGo").classList.add("hidden");
  $("login").classList.remove("hidden");
  $("loginUser").placeholder = t("loginUser");
  $("loginPassword").placeholder = t("loginPassword");
  $("loginPassword").autocomplete = creating ? "new-password" : "current-password";
  $("loginConfirm").placeholder = t("loginConfirm");
  $("loginConfirm").classList.toggle("hidden", !creating);
  $("loginConfirm").required = creating;
  $("loginGo").textContent = t(creating ? "setupGo" : "loginGo");
  if (!$("loginUser").value) $("loginUser").focus(); else $("loginPassword").focus();
}

// Pregunta a Hex si ya tiene cuenta y enseña el formulario que toca.
async function join() {
  showPair(t("pairBusy"));
  try {
    const r = await fetch("/api/account");
    const j = await r.json();
    creating = !j.exists;
    showLogin();
  } catch (e) {
    showPair("", t("pairNet"));
  }
}

const LOGIN_ERRORS = { setup: "setupNeeded", setup_home: "setupHome", user: "badUser", password: "badPassword", wrong: "wrongLogin" };

async function login() {
  const user = $("loginUser").value.trim(), password = $("loginPassword").value;
  if (creating && password !== $("loginConfirm").value) { showLogin(t("mismatch")); return; }
  $("loginGo").disabled = true;
  try {
    const r = await fetch("/api/pair", { method: "POST", headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ name: deviceName(), user, password, create: creating }) });
    const j = await r.json().catch(() => ({}));
    if (r.ok && j.key) {
      key = j.key;
      localStorage.setItem("hexKey", key);
      $("loginPassword").value = ""; $("loginConfirm").value = "";
      start();
      return;
    }
    // Otro creó la cuenta mientras tanto: ahora toca entrar.
    if (j.error === "setup" || (creating && r.status === 403 && j.error === "wrong")) creating = false;
    if (j.error === "wait") { showLogin(t("waitLogin").replace("%1", j.seconds || 5)); return; }
    showLogin(t(LOGIN_ERRORS[j.error] || "pairNet"));
  } catch (e) {
    showPair("", t("pairNet"));
  } finally {
    $("loginGo").disabled = false;
  }
}

// ---- Conexión con Hex: eventos de la conversación ----
function start() {
  // Se suelta el campo de la contraseña antes de esconderlo: si no, sigue
  // siendo el activo e iOS no baja la página que subió para el teclado.
  if (document.activeElement) document.activeElement.blur();
  $("pair").classList.add("hidden");
  $("app").classList.remove("hidden");
  applyText();
  connect();
}

async function connect() {
  clearTimeout(retryTimer);
  retryTimer = 0;
  if (streamAbort) streamAbort.abort();
  const mine = streamAbort = new AbortController();
  heard = Date.now();
  const lost = () => { if (streamAbort === mine) reconnect(); };
  let response;
  try {
    response = await fetch("/api/events?patches=1", { headers: { Authorization: "Bearer " + key }, signal: mine.signal });
  } catch (e) { return lost(); }
  if (streamAbort !== mine) return;
  if (response.status === 401) {
    key = ""; localStorage.removeItem("hexKey");
    return join();
  }
  if (!response.ok || !response.body) return lost();
  const reader = response.body.getReader();
  const decoder = new TextDecoder();
  let buffer = "";
  try {
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      heard = Date.now();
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
        // Un fallo al pintar no es un corte: se apunta y el canal sigue abierto
        // (si no, la página se quedaba en "Sin conexión", reintentando sin fin).
        if (streamAbort !== mine) return;   // ya hay otra
        if (data) {
          try { handle(name, JSON.parse(data)); } catch (e) { console.error("Hex:", name, e); }
        }
      }
    }
  } catch (e) { /* cortada */ }
  lost();
}

function reconnect() {
  if (!key) return;
  // Lo que ya llegó se enseña entero: no queda una frase a medio salir.
  if (connected) { connected = false; if (messages.length) renderMessage(messages.length - 1); }
  $("banner").textContent = t("offline");
  $("banner").classList.remove("hidden");
  const wait = Math.min(10000, 1000 * Math.pow(1.6, retry++));
  clearTimeout(retryTimer);
  retryTimer = setTimeout(connect, wait);
}

// Una conexión que se muere sin avisar (el móvil cambia de red) no da error: Hex
// manda algo al menos cada 15 s, así que tanto silencio es un corte.
setInterval(() => {
  if (!key || !streamAbort || retryTimer || Date.now() - heard < 40000) return;
  const dead = streamAbort;
  streamAbort = null;
  dead.abort();
  reconnect();
}, 5000);

function handle(name, data) {
  if (name === "snapshot") {
    retry = 0;
    connected = true;
    // Al volver de un corte, la persona sigue donde estaba leyendo.
    const place = messages.length && conversations.current === data.conversations.current && !nearBottom() ? list.scrollTop : -1;
    $("banner").classList.add("hidden");
    setState(data);
    conversations = data.conversations;
    renderConversations();
    setMessages(data.messages);
    if (place >= 0) list.scrollTop = place;
  } else if (name === "state") {
    setState(data);
  } else if (name === "message" || name === "patch") {
    const stick = nearBottom();
    const next = name === "message" ? data.message : patched(messages[data.index], data);
    if (!next) { connect(); return; }   // no cuadra: se pide todo otra vez
    messages[data.index] = next;
    renderMessage(data.index);
    updateHello();
    // La respuesta que va saliendo se sigue con suavidad; lo demás, de una vez.
    if (stick) { if (data.index === pace.row && state.state === "generating") easeDown(); else scrollDown(); }
  } else if (name === "messages") {
    setMessages(data.messages);
  } else if (name === "notice") {
    showNotice(data);
  } else if (name === "conversations") {
    const changed = conversations.current !== data.current;
    conversations = data;
    renderConversations();
    if (changed) imageCache.clear();
  }
  // Los archivos del agente salen de los mensajes.
  if (state.mode === "agent" && $("deskDrawer").classList.contains("open")) renderDeskList();
}

// Un mensaje con lo que ha cambiado: `set`, campos enteros; `grow`, un texto del que
// se conserva hasta `from` y sigue con `add`. Lo demás queda igual, el mismo objeto.
function patched(m, change) {
  if (!m) return null;
  const next = Object.assign({}, m, change.set);
  for (const k of Object.keys(change.grow || {})) {
    const { from, add } = change.grow[k], had = m[k] || "";
    if (had.length < from) return null;
    next[k] = had.slice(0, from) + add;
  }
  return next;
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
  if (s.aside) text = t("aside");
  if (s.state === "failed" && s.error) text = s.error;
  $("stateText").textContent = text;
  updateComposer();
  // La última respuesta se pinta distinto mientras se genera (va saliendo
  // poco a poco): si el aviso de que ha terminado llega después de su último
  // texto, se pinta otra vez, ya entera. Al empezar a generar no: el último
  // mensaje aún es la respuesta anterior, y se quedaría a medio salir.
  if (was === "generating" && s.state !== "generating" && messages.length)
    renderMessage(messages.length - 1);
  // El modo, el permiso y los ajustes (phone-agent.js).
  if (typeof applyAgent === "function") applyAgent(s);
}

// Hay un turno en marcha que se puede parar: responde, o el mensaje espera a
// que el motor vuelva a cargarse (`waiting`, con el estado en "loading").
function working(s) {
  s = s || state;
  return s.state === "generating" || !!s.waiting;
}

function updateComposer() {
  const generating = working();
  const btn = $("sendBtn");
  btn.classList.toggle("stop", generating);
  $("sendIcon").innerHTML = generating ? '<rect x="5" y="5" width="14" height="14" rx="2"/>'
                                       : '<path d="M12 19V5M5 12l7-7 7 7"/>';
  const hasContent = $("input").value.trim() !== "" || pending.length > 0 || pendingDocs.length > 0;
  btn.disabled = !generating && (state.state !== "ready" || state.aside || !hasContent);
}

// ---- Mensajes ----
const list = $("list");
function nearBottom() { return list.scrollHeight - list.scrollTop - list.clientHeight < 120; }
function scrollDown() { list.scrollTop = list.scrollHeight; }
// Si la persona mueve la lista, no se le lleva abajo (ver `easeDown`).
list.addEventListener("touchstart", () => stopEasing(), { passive: true });
list.addEventListener("wheel", () => stopEasing(), { passive: true });
// Lejos del final, la flecha para volver.
const toEnd = $("toEndBtn");
toEnd.setAttribute("aria-label", t("toEnd"));
function showToEnd() { toEnd.classList.toggle("hidden", messages.length === 0 || nearBottom()); }
list.addEventListener("scroll", showToEnd, { passive: true });
toEnd.onclick = () => { stopEasing(); list.scrollTo({ top: list.scrollHeight, behavior: "smooth" }); };

function setMessages(all) {
  messages = all.slice();
  imageCache.forEach(url => URL.revokeObjectURL(url));
  imageCache.clear();
  list.innerHTML = "";
  for (let i = 0; i < messages.length; ++i) renderMessage(i);
  updateHello();
  scrollDown();
  showToEnd();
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

// La barra del sistema, del color de lo que hay debajo: con el menú abierto, el
// suyo; cerrado, el de la conversación. Si no, el móvil se queda con el
// oscuro del menú al cerrarlo.
function barColor(name) {
  const bar = document.querySelector('meta[name="theme-color"]');
  if (bar) bar.setAttribute("content", getComputedStyle(document.documentElement).getPropertyValue("--" + name).trim());
}
function openDrawer() { $("drawer").classList.add("open"); $("shade").classList.remove("hidden"); barColor("sidebar"); }
function closeDrawer() { $("drawer").classList.remove("open"); $("shade").classList.add("hidden"); barColor("window"); }

// ---- Enviar ----
async function post(path, body) {
  try {
    const r = await fetch(path, { method: "POST", headers: { Authorization: "Bearer " + key, "Content-Type": "application/json" },
      body: JSON.stringify(body || {}) });
    if (r.status === 401) { key = ""; localStorage.removeItem("hexKey"); join(); }
    return r;
  } catch (e) { return null; }
}

async function send() {
  if (working()) { post("/api/stop"); return; }
  const text = $("input").value;
  if (!text.trim() && !pending.length && !pendingDocs.length) return;
  const images = pending.map(p => p.data);
  $("sendBtn").disabled = true;
  const r = await post("/api/send", { text, images, documents: pendingDocs });
  if (r && r.ok) {
    $("input").value = "";
    pending = [];
    pendingDocs = [];
    renderAttachments();
    autosize();
    scrollDown();
  } else if (r && r.status === 413) {
    flash(t(pendingDocs.length ? "fileTooBig" : "tooBig"));
  } else if (r && r.status === 400) {
    // Un fichero que Hex no sabe leer: dice cuál y por qué.
    const why = await r.json().catch(() => ({}));
    flash(why.error === "document" ? t("fileUnreadable") + (why.why ? " " + why.why : "") : t("sendFailed"));
  } else if (r) {
    flash(t("sendFailed"));
  }
  updateComposer();
}

function flash(text, ms, open) {
  const b = $("banner");
  b.textContent = text;
  b.classList.remove("hidden");
  b.onclick = open ? () => { b.classList.add("hidden"); b.onclick = null; open(); } : null;
  setTimeout(() => { if (b.textContent === text) { b.classList.add("hidden"); b.onclick = null; } }, ms || 4000);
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
  row.classList.toggle("hidden", pending.length === 0 && pendingDocs.length === 0);
  pending.forEach((p, k) => {
    const th = el("div", "thumb");
    const img = el("img"); img.src = p.url; th.appendChild(img);
    const x = el("button", "", "×");
    x.onclick = () => { pending.splice(k, 1); renderAttachments(); updateComposer(); };
    th.appendChild(x);
    row.appendChild(th);
  });
  pendingDocs.forEach((d, k) => {
    const chip = el("div", "doc-chip");
    chip.appendChild(el("span", "", d.name));
    const x = el("button", "", "×");
    x.onclick = () => { pendingDocs.splice(k, 1); renderAttachments(); updateComposer(); };
    chip.appendChild(x);
    row.appendChild(chip);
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
$("drawerNew").onclick = () => { post("/api/new"); closeDrawer(); };
$("sendBtn").onclick = send;
async function addPhotos(e) {
  for (const f of e.target.files) {
    if (pending.length >= 6) break;
    try { pending.push(await shrink(f)); } catch (err) {}
  }
  e.target.value = "";
  renderAttachments();
  updateComposer();
}
// Un fichero (PDF o texto) va tal cual: Hex le saca el texto en el ordenador.
function readFile(file) {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve({ name: file.name, data: String(reader.result).split(",")[1] || "" });
    reader.onerror = reject;
    reader.readAsDataURL(file);
  });
}
async function addDocs(e) {
  for (const f of e.target.files) {
    if (pendingDocs.length >= MAX_DOCS) { flash(t("fileTooMany")); break; }
    if (f.size > MAX_DOC_BYTES) { flash(t("fileTooBig")); continue; }
    try { pendingDocs.push(await readFile(f)); } catch (err) {}
  }
  e.target.value = "";
  renderAttachments();
  updateComposer();
}
$("docInput").onchange = addDocs;
$("fileInput").onchange = addPhotos;
$("cameraInput").onchange = addPhotos;
$("input").addEventListener("input", () => { autosize(); updateComposer(); });
document.addEventListener("visibilitychange", () => {
  // Al volver a la página tras un rato en segundo plano, se reconecta en el acto.
  if (document.visibilityState === "visible" && key && streamAbort &&
      (!$("banner").classList.contains("hidden") || Date.now() - heard > 20000)) { retry = 0; connect(); }
});

// La página entera no se desplaza nunca (solo la lista). iOS la sube para
// enseñar la caja con el teclado y a veces no la baja al cerrarlo: se quedaba
// subida, con la caja alta y un hueco debajo, y el difuminado de iOS 26 en el
// borde de arriba tapaba la cabecera. Fuera de un campo de texto, a su sitio.
function unscroll() {
  // Solo cuenta un campo que se ve: uno escondido con el foco no tiene teclado.
  const field = document.activeElement;
  const typing = !!field && /^(INPUT|TEXTAREA)$/.test(field.tagName) && field.getClientRects().length > 0;
  if (!typing && (window.scrollY || document.documentElement.scrollTop)) window.scrollTo(0, 0);
}
// Al volver a la página (otra app, el móvil bloqueado), también a su sitio.
document.addEventListener("visibilitychange", () => { if (!document.hidden) setTimeout(unscroll, 100); });
window.addEventListener("scroll", unscroll, { passive: true });
document.addEventListener("focusout", () => setTimeout(unscroll, 100));
if (window.visualViewport) visualViewport.addEventListener("resize", () => setTimeout(unscroll, 100));

$("pairGo").onclick = () => join();
$("login").onsubmit = e => { e.preventDefault(); login(); };

// La cabecera va fija: la lista y el aviso empiezan donde acaba ella
// (`--head-h` en phone.css), que cambia con la isla y el título.
const head = document.querySelector("#app > header");
new ResizeObserver(() => document.documentElement.style.setProperty("--head-h", head.offsetHeight + "px")).observe(head);

// ---- Arranque ----
applyText();
// Un enlace de antes podía traer `#pair=<código>`: ya no hace falta.
if (location.hash) history.replaceState(null, "", location.pathname);
if (key) start();
else join();
