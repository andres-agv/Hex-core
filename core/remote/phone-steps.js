"use strict";
// El orden de una respuesta en el móvil, el mismo que en la ventana
// (app/MessageItem.qml): lo que el modelo fue diciendo y, debajo de cada trozo,
// los comandos que ejecutó entonces y los archivos que ofreció. También el plan de
// una tarea larga. Solo funciones: usan `el` y `markdown`, y las llama phone-messages.js.

// Lo que hace en el equipo se dice abajo, tras lo último que dijo; lo de la web, arriba.
const WORKING_BELOW = ["command", "programs", "computer", "plan", "disk"];

// Por dónde se parte el texto. `lead`: hasta dónde va encima de la imagen o de los
// archivos; `steps`: cada tramo, con sus comandos y archivos (`i`, su posición en el
// mensaje); `from`: dónde empieza lo que queda por decir.
function layoutOf(m) {
  const text = m.text || "", commands = m.commands || [], files = m.files || [];
  const within = n => n > 0 && n <= text.length ? n : 0;
  const imageLead = within(m.said);
  const fileLead = commands.length || !files.length ? 0 : within(files[0].said);
  const lead = imageLead || fileLead;
  const filesInline = fileLead > 0 && fileLead === lead;
  if (!commands.length) return { lead, filesInline, steps: [], from: lead };
  const items = commands.map((c, i) => ({ at: c.at, seq: c.seq, command: c, i }))
    .concat(files.map((f, i) => ({ at: f.said, seq: f.seq, file: f, i })));
  // Por dónde iba el texto y, tras el mismo texto, en el orden en que pasaron.
  items.sort((a, b) => {
    const byText = (a.at || 0) - (b.at || 0);
    return byText || a.seq === undefined || b.seq === undefined ? byText : a.seq - b.seq;
  });
  const steps = [];
  let from = lead;
  for (const item of items) {
    const at = item.at !== undefined && item.at >= from && item.at <= text.length ? item.at : from;
    let step = steps[steps.length - 1];
    // Cada comando abre su tramo; un archivo va con lo de antes.
    if (!step || step.at !== at || item.command) {
      step = { text: text.slice(from, at).trim(), at, commands: [], files: [] };
      steps.push(step);
      from = at;
    }
    (item.command ? step.commands : step.files).push(item);
  }
  return { lead, filesInline: false, steps, from };
}

// Los tramos. Mientras el modelo escribe, el mensaje se repinta con cada trozo: si
// aquí no ha cambiado nada, se deja lo que había, con lo que la persona tenga abierto.
function stepsBox(m, row, layout, old) {
  const said = (m.text || "").slice(0, layout.from);
  const was = old && old.made;
  if (was && was.commands === m.commands && was.files === m.files && was.said === said && was.lang === lang) return old;
  const open = new Set();
  if (old) old.querySelectorAll("details.command[open]").forEach(d => open.add(d.dataset.command));
  const box = el("div", "steps");
  box.made = { commands: m.commands, files: m.files, said, lang };
  for (const step of layout.steps) {
    // Si no dijo nada antes, el motivo que dio de cada comando.
    const text = step.text || step.commands.map(c => c.command.why || "").filter(Boolean).join("\n\n");
    if (text) {
      const words = el("div", "answer");
      words.innerHTML = markdown(text);
      box.appendChild(words);
    }
    for (const c of step.commands) {
      const d = commandBox(c.command);
      d.dataset.command = c.i;
      d.open = open.has(String(c.i));
      box.appendChild(d);
    }
    if (step.files.length) box.appendChild(filesBox(step.files, row));
  }
  return box;
}

// Un comando: una línea que se despliega con lo que escribió.
function commandBox(c) {
  const d = el("details", "command" + (c.failed ? " failed" : ""));
  const status = c.ended === "refused" ? t("cmdRefused") : c.ended === "stopped" ? t("cmdStopped")
    : c.ended === "timeout" ? t("cmdTimeout") : c.ended === "error" ? t("cmdError")
    : c.failed ? t("cmdFailed").replace("%1", c.exit) : "";
  const sum = el("summary", "", (c.command || "").split("\n")[0]);
  if (status) sum.appendChild(el("span", "cmd-status", status));
  d.appendChild(sum);
  d.appendChild(el("pre", "", "> " + c.command + "\n\n" + (c.output || t("cmdNothing"))));
  return d;
}

// El plan de una tarea de muchos pasos, debajo de todo y solo mientras trabaja: es lo
// que va quedando por hacer (app/PlanCard.qml).
function planBox(cards) {
  const plan = (cards || []).filter(c => c.kind === "plan").pop();
  const steps = plan && plan.steps || [];
  if (!steps.length) return null;
  const box = el("div", "plan");
  box.appendChild(el("div", "plan-title", t("planTitle").replace("%1", steps.filter(s => s.status === "done").length)
                                                        .replace("%2", steps.length)));
  for (const s of steps) {
    const line = el("div", "plan-step " + s.status);
    line.appendChild(el("span", "plan-mark", s.status === "done" ? "✓" : s.status === "blocked" ? "✕" : ""));
    const text = el("div", "", s.text);
    if (s.result && (s.status === "done" || s.status === "blocked")) text.appendChild(el("div", "plan-result", s.result));
    line.appendChild(text);
    box.appendChild(line);
  }
  return box;
}

// Los archivos ofrecidos: el de la red lo baja el móvil de su página; el
// documento creado por el modelo se le pide a Hex, por su posición en el mensaje.
function filesBox(files, row) {
  const box = el("div", "files");
  files.forEach(({ file: f, i: k }) => {
    // Como la tarjeta de la ventana: qué es, su nombre en una línea, de
    // dónde viene, y los botones de ver y de descargar.
    const card = el("div", "file");
    const dot = f.name.lastIndexOf(".");
    card.appendChild(el("span", "file-kind", dot > 0 && f.name.length - dot <= 6 ? f.name.slice(dot + 1).toUpperCase() : "·"));
    const info = el("div", "file-info");
    info.appendChild(el("span", "file-name", shortName(f.name)));
    info.appendChild(el("span", "file-from", f.document ? t("fileByModel")
      : f.url ? [sizeText(f.size), f.host].filter(x => x).join(" · ")
      : [sizeText(f.size), t("fileOnPc")].filter(x => x).join(" · ")));
    card.appendChild(info);
    // Uno del ordenador que el modelo enseñó (`local`) se pide a Hex, como un documento.
    if (f.url || f.document || f.local) {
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
          download("row=" + row + "&i=" + k, f.name, false).then(() => {
            save.classList.remove("busy");
            save.textContent = t("fileSave");
          });
        };
      } else {
        view.href = save.href = "#";
        view.onclick = e => { e.preventDefault(); download("row=" + row + "&i=" + k, f.name, true); };
        save.onclick = e => { e.preventDefault(); download("row=" + row + "&i=" + k, f.name, false); };
      }
      acts.appendChild(view); acts.appendChild(save);
      card.appendChild(acts);
    }
    box.appendChild(card);
  });
  return box;
}
