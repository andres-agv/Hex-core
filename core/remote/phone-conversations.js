"use strict";
// Las conversaciones guardadas, en el menú del móvil: abrirlas y, con los tres
// puntos de cada una, anclarlas, renombrarlas o eliminarlas (remote_conversations.cpp).
// Usa lo de phone.js (`conversations`, `t`, `el`, `$`, `post`, `closeDrawer`).

// La que tiene sus opciones abiertas y en qué paso va: "menu", "rename" o "delete".
// La lista se rehace entera con cada cambio, así que lo escrito a medias va aquí.
let convOpen = { id: 0, step: "", title: "", problem: "" };

function periodOf(iso) {
  const d = new Date(iso), now = new Date();
  const day = x => new Date(x.getFullYear(), x.getMonth(), x.getDate()).getTime();
  const days = Math.round((day(now) - day(d)) / 86400000);
  return days <= 0 ? "today" : days === 1 ? "yesterday" : days <= 7 ? "week" : days <= 30 ? "month" : "older";
}

function renderConversations() {
  const box = $("convList");
  const top = box.scrollTop;
  const wasTyping = !!document.activeElement && document.activeElement.id === "convTitle";
  box.innerHTML = "";
  if (!conversations.list.some(c => c.id === convOpen.id)) convOpen = { id: 0, step: "", title: "", problem: "" };
  let group = null;
  for (const c of conversations.list) {
    const g = c.pinned ? "pinned" : periodOf(c.updated);
    if (g !== group) { box.appendChild(el("div", "group", t(g))); group = g; }
    const open = c.id === convOpen.id;
    const line = el("div", "conv-row" + (c.id === conversations.current ? " current" : ""));
    const b = el("button", "conv", c.title);
    b.onclick = () => { closeConversationMenu(); post("/api/open", { id: c.id }); closeDrawer(); };
    const more = el("button", "conv-more" + (open ? " on" : ""), "⋯");
    more.setAttribute("aria-label", t("convOptions"));
    more.setAttribute("aria-expanded", String(open));
    more.onclick = () => open ? closeConversationMenu() : stepTo(c, "menu");
    line.append(b, more);
    box.appendChild(line);
    if (open) box.appendChild(conversationOptions(c));
  }
  box.scrollTop = top;
  const title = $("convTitle");
  if (title && wasTyping) title.focus({ preventScroll: true });
}

function stepTo(c, step) {
  convOpen = { id: c.id, step, title: c.title, problem: "" };
  renderConversations();
  const title = $("convTitle");
  if (title) { title.focus(); title.select(); }
}
function closeConversationMenu() {
  convOpen = { id: 0, step: "", title: "", problem: "" };
  renderConversations();
}

async function changeConversation(c, action, title) {
  const r = await post("/api/conversation", { id: c.id, action, title });
  if (r && r.ok) { closeConversationMenu(); return; }
  if (convOpen.id !== c.id) return;
  convOpen.problem = t(r && action === "delete" && c.id === conversations.current ? "convBusy" : "convFailed");
  renderConversations();
}

function conversationOptions(c) {
  const box = el("div", "conv-options");
  const button = (text, act, cls) => {
    const b = el("button", cls || "", text);
    b.onclick = act;
    return b;
  };
  if (convOpen.step === "rename") {
    const form = el("form", "conv-rename");
    const title = el("input", "");
    title.id = "convTitle";
    title.maxLength = 200;
    title.value = convOpen.title;
    title.setAttribute("aria-label", t("convRename"));
    title.oninput = () => { convOpen.title = title.value; };
    form.onsubmit = e => {
      e.preventDefault();
      if (title.value.trim()) changeConversation(c, "rename", title.value);
    };
    const save = el("button", "accent", t("convSave"));
    save.type = "submit";
    const cancel = button(t("convCancel"), closeConversationMenu);
    cancel.type = "button";
    form.append(title, cancel, save);
    box.appendChild(form);
  } else if (convOpen.step === "delete") {
    box.appendChild(el("p", "", t("convSure")));
    box.append(button(t("convCancel"), closeConversationMenu),
               button(t("convDelete"), () => changeConversation(c, "delete"), "danger"));
  } else {
    box.append(button(t(c.pinned ? "convUnpin" : "convPin"), () => changeConversation(c, c.pinned ? "unpin" : "pin")),
               button(t("convRename"), () => stepTo(c, "rename")),
               button(t("convDelete"), () => stepTo(c, "delete"), "danger"));
  }
  if (convOpen.problem) box.appendChild(el("p", "conv-problem", convOpen.problem));
  return box;
}
