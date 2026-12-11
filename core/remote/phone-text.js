"use strict";
// Los textos de la página del móvil (phone.html), en los dos idiomas: los usa
// phone.js, que se carga después. El idioma es el de Hex (llega en `state.lang`).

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
    tool_create_document: "Document created", tool_create_image: "Image created",
    tool_disk_overview: "Drives seen", tool_folder_sizes: "Folder measured", tool_find_files: "File search",
    tool_find_duplicates: "Identical files",
    tool_cleanup_candidates: "What could be cleaned",
    tool_move_to_trash: "Sent to the recycle bin",
    tool_delete_permanently: "Deleted for good",
    toolFailed: "failed", unsecured: ""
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
    tool_create_document: "Documento creado", tool_create_image: "Imagen creada",
    tool_disk_overview: "Discos vistos", tool_folder_sizes: "Carpeta medida", tool_find_files: "Búsqueda de ficheros",
    tool_find_duplicates: "Ficheros repetidos",
    tool_cleanup_candidates: "Lo que se podría limpiar",
    tool_move_to_trash: "Mandado a la papelera",
    tool_delete_permanently: "Borrado del todo",
    toolFailed: "falló", unsecured: ""
  }
};
let lang = (navigator.language || "en").slice(0, 2) === "es" ? "es" : "en";
const t = k => (TEXT[lang] || TEXT.en)[k] || TEXT.en[k] || k;
