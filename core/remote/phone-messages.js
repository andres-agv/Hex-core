"use strict";
// Cómo se pinta la conversación en la página del móvil: cada mensaje, la
// respuesta que va saliendo y lo que la acompaña (herramientas, archivos,
// imágenes). Solo funciones: usan lo de phone.js (`state`, `messages`, `key`,
// `pace`, `$`, `flash`…), que se carga después y es quien las llama.

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

// Lo que tarda una vuelta del rosco de la actividad (`spin` en phone.css).
const SPIN_MS = 800;
function activityLine(text) {
  const a = el("div", "activity");
  // El mensaje se vuelve a pintar entero con cada cambio, y un rosco nuevo
  // empezaría su vuelta de cero cada vez (se quedaba dando el primer
  // cuarto): se le pone la fase del reloj, y sigue por donde iba.
  const spinner = el("span", "spinner");
  spinner.style.animationDelay = -(performance.now() % SPIN_MS) + "ms";
  a.append(spinner, el("span", "", text));
  return a;
}

// La respuesta sigue llegando: Hex responde y hay conexión con él. Sin ella no se
// deja la última frase a medias, esperando una palabra que no viene.
function streaming() { return state.state === "generating" && connected; }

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
    // Lo que avisa un observador no lo escribió la persona: sin burbuja.
    if (m.note === "watcher") { fresh.className = "msg model"; fresh.appendChild(el("div", "watch-says", m.text)); }
    else if (m.text) fresh.appendChild(el("div", "bubble", m.text));
  } else {
    const last = i === messages.length - 1 && state.state === "generating";
    const text = m.text || "";
    const layout = layoutOf(m);
    const below = WORKING_BELOW.includes(m.activityKind);
    if (m.thinking) {
      const d = el("details", "thinking");
      const old = node && node.querySelector("details.thinking");
      if (old && old.open) d.open = true;
      d.appendChild(el("summary", "", t("thinking")));
      d.appendChild(el("div", "", m.thinking));
      fresh.appendChild(d);
    }
    // Aún no ha salido nada: está leyendo la conversación.
    if (last && !m.activity && !m.thinking && !text && !m.generating) fresh.appendChild(activityLine(t("reading")));
    // Lo dicho antes de pedir la imagen (o de ofrecer un archivo) va encima, y el resto debajo.
    fresh.appendChild(el("div", "answer lead"));
    // Lo que usó, al acabar.
    if (!last && !m.activity && m.tools && m.tools.length) {
      const used = toolsText(m.tools);
      if (used) fresh.appendChild(el("div", "sources", used));
    }
    if (layout.steps.length) fresh.appendChild(stepsBox(m, i, layout, node && node.querySelector(".steps")));
    if (m.activity && !below) fresh.appendChild(activityLine(m.activity));
    if (m.sources && m.sources.length) {
      const s = el("div", "sources", t("sources") + ": ");
      m.sources.forEach((src, k) => {
        if (k) s.appendChild(document.createTextNode(" · "));
        const a = el("a", "", src.host || src.title || src.url);
        if (/^https?:\/\//i.test(src.url)) a.href = src.url;
        a.target = "_blank"; a.rel = "noopener noreferrer";
        s.appendChild(a);
      });
      fresh.appendChild(s);
    }
    // Las tarjetas (el tiempo), encima de lo que contesta.
    const cards = cardsBox(m.cards);
    if (cards) fresh.appendChild(cards);
    if (m.generated > 0) {
      const pics = el("div", "answer-pics");
      for (let k = 0; k < m.generated; ++k) pics.appendChild(remoteImage("row=" + i + "&gen=" + k));
      fresh.appendChild(pics);
    }
    if (m.generating) fresh.appendChild(el("div", "meta", t("generatingImage")));
    const files = layout.steps.length || !m.files || !m.files.length ? null
      : filesBox(m.files.map((file, k) => ({ file, i: k })), i);
    if (files && layout.filesInline) fresh.appendChild(files);
    // `writing`: la respuesta ya se está escribiendo (no mientras razona ni con una herramienta).
    const answer = el("div", "answer main" + (last && connected && !m.activity && text.length > layout.from ? " writing" : ""));
    fresh.appendChild(answer);
    // Al acabar, lo que faltaba por enseñar también sale seguido.
    if (last || (pace.row === i && pace.shown < text.length)) {
      if (pace.row !== i) { pace.row = i; pace.shown = 0; pace.painted = -1; }
      // Lo de los tramos ya está puesto entero: se sigue detrás.
      if (layout.steps.length) pace.shown = Math.max(pace.shown, layout.from);
      fillAnswer(fresh, m, paced(text));
      if (pace.shown < text.length) startPace();
    } else {
      if (pace.row === i) pace.row = -1;
      fillAnswer(fresh, m, text);
    }
    if (files && !layout.filesInline) fresh.appendChild(files);
    // Lo que cambió en la mesa de trabajo, debajo, como en la ventana.
    const changes = deskChangesBox(m.cards, i);
    if (changes) fresh.appendChild(changes);
    if (m.activity && below) fresh.appendChild(activityLine(m.activity));
    const plan = last ? planBox(m.cards) : null;
    if (plan) fresh.appendChild(plan);
    const note = noteText(m.note);
    if (note) fresh.appendChild(el("div", m.note === "cancelled" ? "meta" : "note", note));
  }
  // Tras este mensaje se compactó la conversación, como en la ventana.
  if (m.compacted) fresh.appendChild(el("div", "compacted", t("compacted")));
  if (node) list.replaceChild(fresh, node); else list.appendChild(fresh);
}

// Pone lo que se enseña de la respuesta: lo de antes de la imagen encima de
// ella y lo que queda tras los comandos debajo (`layoutOf`).
function fillAnswer(node, m, shown) {
  const layout = layoutOf(m);
  const lead = node.querySelector(".answer.lead"), main = node.querySelector(".answer.main");
  const before = shown.slice(0, layout.lead), after = shown.slice(layout.from).replace(/^\s+/, "");
  lead.innerHTML = before ? markdown(before) : "";
  lead.hidden = !before;
  main.innerHTML = after ? markdown(after) : "";
  main.hidden = !after && !main.classList.contains("writing");
  // Solo una respuesta sale a la vez: la que no escribe ya no desvanece nada.
  if (main.classList.contains("writing")) fadeTail(main);
  else if (Number(node.dataset.row) === messages.length - 1) clearFade();
}

// Las últimas letras de la respuesta que está saliendo se desvanecen, como en
// la ventana: cada grupo algo más claro que el anterior. El código se deja.
//
// Se pintan con resaltados (`CSS.highlights`), que no tocan el texto. Antes
// cada letra iba en su `<span>`, y eso cambiaba lo que medía la línea (entre
// dos etiquetas no se ajusta el espacio entre letras): la palabra del final
// bajaba de línea mientras se desvanecía y volvía a subir al dejar de hacerlo,
// y la página entera daba un salto con cada línea. Sin resaltados en el
// navegador, el texto sale sin desvanecer, que es mejor que a saltos.
const FADE_STEPS = 7, FADE_PER_STEP = 4;
let fadeColour = "", fadeRules = 0;
function fadeTail(root) {
  if (!window.CSS || !CSS.highlights || !window.Highlight) return;
  // El color del texto con cada transparencia: las reglas se rehacen si cambia el tema.
  const colour = getComputedStyle(root).color;
  const sheet = document.styleSheets[0];
  const rgb = colour.match(/[\d.]+/g);
  if (colour !== fadeColour && sheet && rgb && rgb.length >= 3) {
    try {
      for (; fadeRules > 0; --fadeRules) sheet.deleteRule(sheet.cssRules.length - 1);
      for (let step = 0; step < FADE_STEPS; ++step) {
        sheet.insertRule("::highlight(hex-fade-" + step + ") { color: rgba(" + rgb[0] + "," + rgb[1] + "," + rgb[2] + "," +
                         ((step + 1) / (FADE_STEPS + 1)).toFixed(3) + "); }", sheet.cssRules.length);
        ++fadeRules;
      }
      fadeColour = colour;
    } catch (e) { return; }
  }
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
  const nodes = [];
  while (walker.nextNode())
    if (walker.currentNode.nodeValue && !walker.currentNode.parentElement.closest("pre")) nodes.push(walker.currentNode);
  // Desde el final: el último grupo, casi invisible; el primero, casi entero.
  const ranges = Array.from({ length: FADE_STEPS }, () => []);
  let done = 0;
  for (let n = nodes.length - 1; n >= 0 && done < FADE_STEPS * FADE_PER_STEP; --n) {
    const node = nodes[n];
    let end = node.nodeValue.length;
    while (end > 0 && done < FADE_STEPS * FADE_PER_STEP) {
      const step = Math.floor(done / FADE_PER_STEP);
      const take = Math.min(end, FADE_PER_STEP - done % FADE_PER_STEP);
      let start = end - take;
      // Sin partir un emoji: la mitad que quedaría suelta va con la otra.
      const c = node.nodeValue.charCodeAt(start);
      if (start > 0 && c >= 0xDC00 && c <= 0xDFFF) --start;
      const range = new Range();
      range.setStart(node, start);
      range.setEnd(node, end);
      ranges[step].push(range);
      done += take;
      end = start;
    }
  }
  for (let step = 0; step < FADE_STEPS; ++step) CSS.highlights.set("hex-fade-" + step, new Highlight(...ranges[step]));
}
function clearFade() {
  if (!window.CSS || !CSS.highlights) return;
  for (let step = 0; step < FADE_STEPS; ++step) CSS.highlights.delete("hex-fade-" + step);
}

// Lo que se enseña de la respuesta en curso: por palabras enteras. Letra a
// letra, la palabra del final de una línea empezaba a salir en ella y, al no
// caber, saltaba a la siguiente a medio escribir. Una «palabra» larguísima
// (una dirección) sí sale a trozos, y sin partir un emoji.
const LONG_WORD = 24;
function paced(text) {
  let n = Math.min(Math.floor(pace.shown), text.length);
  if (n <= 0) return "";
  // Con todo lo llegado ya enseñado, la última palabra espera a estar entera
  // mientras el modelo sigue escribiendo; al acabar sale todo.
  // Con una herramienta en marcha no llega más texto: tampoco espera.
  const writing = streaming() && pace.row === messages.length - 1 && !messages[pace.row].activity;
  if (n >= text.length && !writing) return text;
  let cut = Math.min(n, text.length - 1);
  while (cut > 0 && n - cut < LONG_WORD && !/\s/.test(text[cut])) --cut;
  if (n - cut < LONG_WORD) n = cut;
  if (n > 0) {
    const c = text.charCodeAt(n - 1);
    if (c >= 0xD800 && c <= 0xDBFF) --n;
  }
  return text.slice(0, n);
}

// Baja hasta el final poco a poco: cuando el texto gana una línea, la página
// la sigue en unos cuantos fotogramas en vez de dar el salto de golpe. Si la
// persona toca la pantalla para subir, se deja.
let easing = 0;
function easeDown() {
  if (easing) return;
  const step = () => {
    easing = 0;
    const left = list.scrollHeight - list.clientHeight - list.scrollTop;
    if (left <= 0.5 || left > 400) return;
    list.scrollTop += Math.max(1, Math.ceil(left * 0.2));
    easing = requestAnimationFrame(step);
  };
  easing = requestAnimationFrame(step);
}
function stopEasing() {
  if (easing) cancelAnimationFrame(easing);
  easing = 0;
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
    // Solo se pinta si sale una palabra más: entre medias no cambia nada.
    const show = paced(text);
    if (show.length !== pace.painted) {
      pace.painted = show.length;
      const stick = nearBottom();
      fillAnswer(node, m, show);
      if (stick) easeDown();
    }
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
  return { cancelled: t("cancelled"), interrupted: t("interrupted"), max_tokens: t("maxTokens"), context_full: t("contextFull"), kept_failing: t("keptFailing") }[note] || note;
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

// `from`: otra dirección que la de los archivos de los mensajes (la mesa).
async function download(query, name, view, from) {
  // La pestaña se abre ya, con el toque: después de esperar al archivo el
  // navegador no dejaría abrirla.
  const tab = view ? window.open("", "_blank") : null;
  try {
    const r = await fetch(from || "/api/file?" + query, { headers: { Authorization: "Bearer " + key } });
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
