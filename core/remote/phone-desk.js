"use strict";
// La mesa de trabajo del chat en el móvil (ver hexcore::Desk). La hoja de la
// cabecera abre un cajón por la derecha con los ficheros; pulsar uno lo abre a
// pantalla completa, y «atrás» vuelve al cajón. Desde el cajón se suben
// ficheros del móvil: quedan en el PC, junto a los demás de la mesa. Las
// fichas de lo que cambió el modelo, con «Ver» y «Deshacer», salen de
// `deskCard` (phone-cards.js). Va detrás de phone-agent.js y usa lo suyo y lo
// de phone.js (`state`, `t`, `el`, `$`, `post`, `markdown`, `readFile`, `sheet`).

let deskFile = "";                    // la ruta del fichero abierto a pantalla completa
let deskRead = { key: "", text: "" }; // lo último leído, y de qué fichero y cuándo
let deskListShown = "", deskFileShown = "";
const deskUndone = new Set();         // "ruta|versión" de los cambios deshechos
const deskOpened = new Set();         // las fichas con «Qué cambió» desplegado

// Los ficheros del cajón. En el agente no hay mesa (trabaja con los del ordenador, donde
// estén): son los que ha creado o enseñado en esta conversación, el último primero.
function deskFiles() {
  if (state.mode === "chat") return state.desk || [];
  const found = new Map();
  messages.forEach((m, row) => (m.files || []).forEach((f, k) => {
    if (!f.local) return;
    found.delete(f.id);
    found.set(f.id, { path: f.id, name: f.name, extension: (f.name.split(".").pop() || "").toLowerCase(),
                      language: f.language, editable: f.text, about: sizeText(f.size), changed: row + "." + k,
                      from: "/api/file?row=" + row + "&i=" + k });
  }));
  return [...found.values()].reverse();
}
function deskFrom(f, i) { return f.from || "/api/desk?i=" + i; }
function deskWords(n) { return n === 1 ? t("deskOneWord") : t("deskWords").replace("%1", n.toLocaleString(lang)); }
function deskWhen(iso) {
  const d = new Date(iso);
  return isNaN(d) ? "" : d.toLocaleString(lang, { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" });
}

// ---- El cajón ----
function openDeskDrawer() {
  closeDrawer();
  deskListShown = "";
  renderDeskList();
  $("deskDrawer").classList.add("open");
  $("shade").classList.remove("hidden");
  barColor("sidebar");
}
function closeDeskDrawer() {
  if (!$("deskDrawer").classList.contains("open")) return;
  $("deskProblem").classList.add("hidden");
  $("deskDrawer").classList.remove("open");
  $("shade").classList.add("hidden");
  barColor("window");
}

function renderDeskList() {
  const files = deskFiles();
  const shown = JSON.stringify([files, lang]);
  if (shown === deskListShown) return;
  deskListShown = shown;
  const box = $("deskList");
  box.innerHTML = "";
  files.forEach(f => {
    const b = el("button", "desk-file");
    b.appendChild(deskIcon());
    const text = el("div", "desk-file-text");
    text.appendChild(el("div", "desk-file-name", f.name));
    text.appendChild(el("div", "desk-file-about", f.from ? f.about :
      [deskWords(f.words), f.editable ? "" : t("deskReadOnly"), deskWhen(f.changed)].filter(Boolean).join(" · ")));
    b.appendChild(text);
    b.onclick = () => openDeskFile(f.path);
    box.appendChild(b);
  });
  if (!files.length && state.mode !== "chat") box.appendChild(el("p", "sheet-note", t("agentNoFiles")));
}

function deskIcon() {
  const ns = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("class", "desk-icon");
  const path = document.createElementNS(ns, "path");
  path.setAttribute("d", "M14 3H7a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8z M14 3v5h5 M9 13h6 M9 17h6");
  svg.appendChild(path);
  return svg;
}

// ---- Un fichero, a pantalla completa ----
function openDeskFile(path) {
  const i = deskFiles().findIndex(f => f.path === path);
  if (i < 0) { flash(t("deskGone")); return; }
  const f = deskFiles()[i];
  // Un PDF no se pinta aquí: lo abre el navegador del móvil.
  if (!f.editable) { download("", f.name, true, deskFrom(f, i)); return; }
  deskFile = path;
  deskFileShown = "";
  // De los del agente no se sabe si han cambiado: se leen cada vez que se abren.
  if (f.from) deskRead = { key: "", text: "" };
  sheet = "desk";
  $("sheet").classList.remove("hidden");
  $("sheetBody").scrollTop = 0;
  renderDeskFile();
}

// Se repinta solo si el fichero cambió (lo cambió el modelo o se deshizo).
function renderDeskFile() {
  const i = deskFiles().findIndex(f => f.path === deskFile);
  if (i < 0) { closeSheet(); return; }
  const f = deskFiles()[i];
  // (`key` es la clave del aparato: este se llama de otra forma.)
  const stamp = f.path + "|" + f.changed;
  $("sheetTitle").textContent = f.name;
  if (stamp === deskFileShown) return;
  deskFileShown = stamp;
  if (deskRead.key === stamp) { paintDeskFile(f); return; }
  const body = $("sheetBody");
  if (!body.querySelector(".desk-doc")) {
    body.innerHTML = "";
    body.appendChild(el("p", "sheet-note", t("deskLoading")));
  }
  fetch(deskFrom(f, i), { headers: { Authorization: "Bearer " + key } })
    .then(r => r.ok ? r.text() : Promise.reject())
    .then(text => {
      deskRead = { key: stamp, text };
      if (sheet === "desk" && deskFile === f.path) paintDeskFile(f);
    })
    .catch(() => {
      deskFileShown = "";
      if (sheet === "desk" && deskFile === f.path) {
        body.innerHTML = "";
        body.appendChild(el("p", "sheet-note", t("deskFailed")));
      }
    });
}

function paintDeskFile(f) {
  const body = $("sheetBody");
  const top = body.scrollTop;
  body.innerHTML = "";
  const doc = el("div", "answer desk-doc");
  if (/^(md|markdown)$/.test(f.extension)) doc.innerHTML = markdown(deskRead.text);
  else if (f.language) {
    doc.classList.add("code");
    doc.innerHTML = "<pre><code>" + codeHtml(deskRead.text, f.language) + "</code></pre>";
  } else { doc.classList.add("plain"); doc.textContent = deskRead.text; }
  body.appendChild(doc);
  body.scrollTop = top;
}

// ---- Con cada estado ----
// La mesa vacía también sale, para llenarla desde el móvil. En el agente, el mismo
// cajón enseña sus archivos, y no se añade nada: se le adjuntan con el mensaje.
function applyDesk() {
  const chat = state.mode === "chat";
  $("deskBtn").classList.toggle("hidden", !state.mode);
  $("deskTitle").textContent = t(chat ? "desk" : "agentFiles");
  $("deskHow").textContent = t(chat ? "deskHow" : "agentFilesHow");
  $("deskAdd").classList.toggle("hidden", !chat);
  $("deskUnseen").textContent = t("deskUnseen");
  $("deskUnseen").classList.toggle("hidden", !chat || !state.deskUnseen);
  if ($("deskDrawer").classList.contains("open")) renderDeskList();
}

// ---- Subir ficheros del móvil ----
async function addDeskFiles(e) {
  const files = [...e.target.files];
  e.target.value = "";
  const button = $("deskAdd");
  button.disabled = true;
  $("deskAddText").textContent = t("deskAdding");
  const problems = [];
  for (const f of files) {
    if (f.size > MAX_DOC_BYTES) { problems.push(f.name + ": " + t("fileTooBig")); continue; }
    let why = "";
    try {
      const r = await post("/api/desk/add", await readFile(f));
      const answer = r ? await r.json().catch(() => ({})) : {};
      if (!r || !r.ok)
        why = answer.error === "size" ? t("fileTooBig")
          : answer.error && answer.error !== "mode" ? answer.error : t("deskAddFailed").replace("%1", f.name);
    } catch (err) { why = t("deskAddFailed").replace("%1", f.name); }
    if (why) problems.push(why);
  }
  // Por qué no entró, en el cajón: los avisos de la página quedan detrás.
  $("deskProblem").textContent = problems.join("\n");
  $("deskProblem").classList.toggle("hidden", !problems.length);
  button.disabled = false;
  $("deskAddText").textContent = t("deskAdd");
}

// ---- Las fichas de la conversación ----
// `row` y `index`: el mensaje y la posición de la ficha en él, que es lo que
// se le dice al PC para deshacer (no la ruta ni la versión).
function deskCard(c, row, index) {
  const edited = c.action === "edit";
  const id = c.path + "|" + (c.version || "");
  const box = el("div", "desk-change");
  const head = el("div", "desk-change-head");
  head.appendChild(deskIcon());
  head.appendChild(el("span", "desk-change-title", edited
    ? t("deskChanged").replace("%1", c.name).replace("%2", c.line)
    : t("deskCreated").replace("%1", c.name)));
  box.appendChild(head);
  const buttons = el("div", "desk-change-buttons");
  const show = el("button", "", t("deskShow"));
  show.onclick = () => openDeskFile(c.path);
  buttons.appendChild(show);
  if (edited && deskUndone.has(id)) {
    buttons.appendChild(el("span", "desk-undone", t("deskUndone")));
  } else if (edited) {
    const undo = el("button", "", t("deskUndo"));
    undo.onclick = async () => {
      undo.disabled = true;
      const r = await post("/api/desk/undo", { row, card: index });
      if (r && r.ok) { deskUndone.add(id); renderMessage(row); }
      else { undo.disabled = false; flash(t("deskUndoFailed")); }
    };
    buttons.appendChild(undo);
  }
  box.appendChild(buttons);
  if (edited) {
    const d = el("details", "desk-diff");
    d.open = deskOpened.has(id);
    d.ontoggle = () => { if (d.open) deskOpened.add(id); else deskOpened.delete(id); };
    d.appendChild(el("summary", "", t("deskWhat")));
    if (c.removed) d.appendChild(el("div", "desk-removed", c.removed));
    if (c.added) d.appendChild(el("div", "desk-added", c.added));
    box.appendChild(d);
  }
  return box;
}

// ---- Botones y gestos ----
$("deskBtn").onclick = openDeskDrawer;
$("deskAdd").onclick = () => $("deskInput").click();
$("deskInput").onchange = addDeskFiles;
$("closeDeskDrawer").onclick = closeDeskDrawer;
$("shade").onclick = () => { closeDrawer(); closeDeskDrawer(); };
// El cajón se cierra también deslizándolo hacia la derecha.
{
  let x0 = null, y0 = 0;
  const drawer = $("deskDrawer");
  drawer.addEventListener("touchstart", e => { x0 = e.touches[0].clientX; y0 = e.touches[0].clientY; }, { passive: true });
  drawer.addEventListener("touchmove", e => {
    if (x0 === null) return;
    const dx = e.touches[0].clientX - x0, dy = Math.abs(e.touches[0].clientY - y0);
    if (dy > 30) x0 = null;           // va hacia arriba o abajo: se está desplazando la lista
    else if (dx > 70) { x0 = null; closeDeskDrawer(); }
  }, { passive: true });
  drawer.addEventListener("touchend", () => { x0 = null; }, { passive: true });
}
if (state && state.state) applyDesk();
