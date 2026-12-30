"use strict";
// Los observadores en el móvil (ver hexcore::Watchers): lo que el agente dejó
// vigilando y los comandos que siguen en marcha, con «Parar», «Reactivar» y
// «Borrar» y el final de lo que escriben. Va detrás de phone-agent.js y usa lo
// suyo y lo de phone.js (`state`, `t`, `el`, `$`, `post`, `card`, `row`, `sheet`).

let watchersShown = "";
const watcherOpen = new Set();      // de cuáles se está viendo la salida
const watcherOutput = new Map();    // lo último leído de cada uno

function watcherLists() {
  const w = state.watchers || {};
  return { active: w.active || [], inactive: w.inactive || [] };
}

function watcherTime(iso) {
  const d = new Date(iso);
  if (isNaN(d)) return "";
  const today = d.toDateString() === new Date().toDateString();
  return d.toLocaleString(lang, today ? { hour: "2-digit", minute: "2-digit" }
                                      : { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" });
}

// Cómo está, en pocas palabras, como en la ventana.
function watcherState(w) {
  if (w.stopping) return t("watchStopping");
  if (w.state === "active")
    return w.mode === "always" ? t("watchAlways")
      : w.mode === "for" ? t("watchUntil").replace("%1", watcherTime(w.expires))
      : t("watchSince").replace("%1", watcherTime(w.started));
  const what = w.state === "done" ? "watchDone" : w.state === "failed" ? "watchFailed"
    : w.state === "expired" ? "watchExpired" : "watchStopped";
  return t(what) + " · " + watcherTime(w.ended);
}

// Con cada estado: el botón del menú, con cuántos hay activos.
function applyWatchers() {
  const { active, inactive } = watcherLists();
  $("watchersBtn").classList.toggle("hidden", !active.length && !inactive.length);
  $("watchersCount").textContent = active.length || "";
}

function renderWatchers(body) {
  const { active, inactive } = watcherLists();
  body.appendChild(el("p", "sheet-note", t("watchHow")));
  if (!active.length) body.appendChild(el("p", "sheet-note", t("watchNone")));
  else {
    const c = card(t("watchActive"), body);
    active.forEach(w => watcherRow(c, w));
  }
  if (inactive.length) {
    const c = card(t("watchInactive"), body);
    inactive.forEach(w => watcherRow(c, w));
  }
}

function watcherRow(parent, w) {
  const buttons = el("div", "watch-buttons");
  const act = (action, text) => {
    const b = el("button", "watch-act", text);
    b.onclick = async () => {
      b.disabled = true;
      const r = await post("/api/watcher", { id: w.id, action });
      if (!r || !r.ok) { b.disabled = false; flash(t("watchNot")); }
    };
    buttons.appendChild(b);
  };
  if (w.state === "active") { if (!w.stopping) act("stop", t("watchStop")); }
  else { act("resume", t("watchResume")); act("delete", t("watchDelete")); }
  parent.appendChild(row(w.name, [w.purpose !== w.name ? w.purpose : "", watcherState(w),
                                  w.lastEvent ? t("watchLast").replace("%1", w.lastEvent) : "",
                                  w.wake ? t("watchThen").replace("%1", w.wake) : ""].filter(Boolean).join("\n"),
                         buttons, "watch"));
  const out = el("details", "watch-output");
  out.appendChild(el("summary", "", t("watchOutput")));
  const text = el("pre", "", watcherOutput.get(w.id) || "");
  out.appendChild(text);
  out.open = watcherOpen.has(w.id);
  const read = () => fetch("/api/watcher?id=" + w.id, { headers: { Authorization: "Bearer " + key } })
    .then(r => r.ok ? r.text() : Promise.reject())
    .then(said => { watcherOutput.set(w.id, said || t("cmdNothing")); text.textContent = watcherOutput.get(w.id); })
    .catch(() => {});
  out.ontoggle = () => {
    if (!out.open) { watcherOpen.delete(w.id); return; }
    watcherOpen.add(w.id);
    read();
  };
  parent.appendChild(out);
}

// Un aviso de Hex (ver hexcore::Notices). Lo de esta conversación ya se está
// viendo; de lo demás, un cartel que al pulsarlo lleva a ella. Con la página
// detrás, en el título de la pestaña. Con el móvil bloqueado no llega nada: el
// navegador corta la página, y los avisos de verdad piden HTTPS.
const plainTitle = document.title;
function showNotice(n) {
  if (navigator.vibrate) navigator.vibrate(120);
  if (document.hidden) document.title = "● " + n.title;
  const seen = !document.hidden && (n.kind === "answer" || n.kind === "permission");
  if (seen && n.conversation === conversations.current) return;
  flash(n.title + (n.text ? " · " + n.text : ""), 8000,
        n.conversation ? () => post("/api/open", { id: n.conversation }) : null);
}
document.addEventListener("visibilitychange", () => { if (!document.hidden) document.title = plainTitle; });

// La hoja solo se rehace si algo cambió: si no, cada estado cerraría la salida
// que se está leyendo.
function watchersStamp() { return JSON.stringify([state.watchers, lang]); }

$("watchersBtn").onclick = () => { watchersShown = ""; openSheet("watchers"); };
if (state && state.state) applyWatchers();
