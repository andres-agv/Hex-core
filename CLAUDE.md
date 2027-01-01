# Hex-core: notas para trabajar en el repositorio

## Qué es

Cliente de escritorio del motor Héctor (`andres-agv/Hector-engine-v1.1`). Sustituye
como línea de trabajo a `hexos-core`, que queda de fuente de piezas y de pruebas
que portar.

## Decisiones (2026-12-04)

- **Qt 6 y QML**, nativo, para Windows y Linux. Se entrega como ejecutable
  instalable, sin pedir Python ni nada más a quien lo instale.
- **El núcleo va separado de la ventana.** `core/` es una biblioteca en C++ con
  Qt que no enlaza módulos de ventana; `app/` solo pinta y la llama. Motivo: más
  adelante habrá acceso externo (móvil por Tailscale, configurado desde Ajustes) y
  ese cliente tiene que poder hablar con el mismo núcleo sin la ventana. Hecho
  por la red local y por Tailscale (ver «Acceso desde el móvil»).
- **Con el motor se habla por `helios_runtime`** y su contrato
  (`tools/RUNTIME_PROTOCOL.md` del motor). La plantilla de chat se pide al runtime
  (`chat_template`); no se guarda ningún `.jinja` suelto. El motor no formatea ni
  ejecuta herramientas: eso es trabajo de este cliente.
- **Orden**: primero chat con visión y búsqueda web. El modo agente se empieza de
  cero después. (El 2026-12-11 se decidió no portar `hexos-core`: está en Python
  y sus herramientas eran de una infraestructura concreta. Las del agente se
  escriben aquí, útiles para cualquiera que use el repo.)
- **Modo agente** (empezado el 2026-12-11). Es un modo de la conversación, no
  otra sesión de motor: `ChatSession::mode` ("chat" o "agent"), que se elige en
  el interruptor de dos iconos junto al título de la barra (`ModeSwitch.qml`; HexChat / HexAgent). Cada conversación
  es de un modo (`conversations.mode`) y la barra, el buscador y el móvil
  enseñan solo las del modo en curso; cambiar de modo deja la pantalla sin
  conversación, así que ningún contexto pasa de uno a otro. En modo agente:
  - Las herramientas del chat (web, documentos, imágenes) son fijas y **no**
    entran. Entran las del **catálogo** (`agentCatalog`) que la persona elige
    para esa conversación en la barra (`agentTools`, guardado en
    `conversations.tools`). Una entrada del catálogo es un `ChatTool` con
    `info()` (id, título, resumen y `changes`: si puede cambiar algo en el
    equipo). De entrada van puestas las que solo leen.
  - **Sin memoria entre conversaciones**: ni la lee ni le deja nada
    (`turnMemory`). Más adelante tendrá una propia, para puntuar cómo lo hizo.
  - Tiene su mesa y guarda su plan y sus notas en el proyecto (ver «La mesa en el
    agente»).
  - El tope de llamadas por mensaje es 24 en vez de 8; con plan o con ficheros en la mesa, 80.
  - Primera entrada, `disk_explore` (`DiskExplorer`, `disk_tools`):
    `disk_overview`, `folder_sizes` y `find_files`. Solo leen nombres, tamaños
    y fechas; recorren en otro hilo con tope de 4 min (pasado, devuelven lo que
    llevan y lo dicen), diciendo mientras tanto cuántos ficheros llevan
    (`ChatTool::activity`), y no siguen enlaces ni uniones. El recorrido es
    con `std::filesystem` (el tamaño viene con el listado: C: entero, 2
    millones de ficheros, medio minuto). `folder_sizes` da además las carpetas
    de cualquier profundidad cuyos ficheros pesan más: medir la raíz del disco
    ya dice dónde está lo gordo. Se le dice al modelo que empiece por la raíz y
    que compare lo que encuentre con lo ocupado (`disk_overview` lo da): el 9B,
    sin eso, miraba solo las carpetas de siempre y daba 50 MB como causa. Y
    que dé varias carpetas o ficheros en una tabla de Markdown: en el PC las
    tablas llevan rejilla (`Markdown::toHtml`) y en el móvil ya se pintaban.
  - Más lecturas de `disk_explore` (en `disk_cleanup.cpp`): `find_duplicates`
    (ficheros idénticos de una carpeta: mismo tamaño, mismos tres trozos y
    luego byte a byte mientras dé tiempo; lo que no se comparó entero se dice;
    dos nombres del mismo fichero no son copia) y `cleanup_candidates` (lo que
    ocupan temporales, cachés de navegadores y de herramientas, volcados,
    instaladores en Descargas, la papelera y lo de Windows, con quién puede
    quitar cada cosa).
  - Los discos: `disk_overview` lista todos los conectados
    (`QStorageInfo::mountedVolumes`) y de cada uno dice si no es interno
    (`driveKind`: "removable", un USB, una tarjeta o un disco externo;
    "network"; en Windows un disco externo se anuncia como fijo y se mira su
    bus). Fuera de los internos no hay papelera: `TrashTool::systemBin` la da
    por quitada y no se manda nada ahí. Sin probar con un USB de verdad.
  - **Permiso de la persona.** Una herramienta que cambia cosas
    (`info().changes`) no va puesta de entrada y nunca actúa sola: a media
    llamada emite `ChatTool::permissionNeeded` con lo que tocaría y no sigue
    hasta `permit`. `ChatSession` lo publica en `permission` y la ventana lo
    enseña arriba de la caja de escritura, que crece para que quepa
    (`PermissionCard` dentro de `Composer`; no una ventana aparte: rehecho el
    2026-12-12), sin colores aparte: que no tiene vuelta atrás lo dice el
    aviso; se contesta con `answerPermission`. Parar la respuesta es que no.
    Parar cuando ya hace lo permitido (`ChatTool::performing`) no tira la
    vuelta: espera a que acabe o lo deshaga (`wrapUp`) y la guarda con lo que
    dijo; si otra llamada de la vuelta ya cambió algo, también se guarda, y las
    que no corrieron dicen que no se hicieron (`stopTools`). Así ni el modelo
    ni la memoria pierden qué se borró o se movió.
    Lo contestado se guarda con la llamada (`permission` en `messages.tools`:
    si lo dio, el botón que pulsó, las rutas, cuántas y el total), para la
    memoria; en pantalla no se enseña (se probó una línea «✓ …» y sobraba). Desde
    el móvil se contesta igual (ver «Modo agente y ajustes en el móvil»).
  - Segunda entrada, `trash` (`TrashTool`): `move_to_trash`, a la papelera
    del sistema (`QFile::moveToTrash`), nunca borrado definitivo. Sin
    preguntar siquiera rechaza (`TrashTool::refusal`) la raíz de un disco, el
    sistema (`%SystemRoot%`, `/usr`…) y lo de dentro, y enteras la carpeta de
    la persona, las suyas de siempre, `Program Files`, `ProgramData` y
    `AppData` (lo de dentro sí). Si una ruta de la llamada no vale, no se
    mueve ninguna. Tampoco manda lo que no cabe en el sitio que le queda a la
    papelera de ese disco (`systemBin`: tope del registro y lo ya ocupado), ni
    nada si está quitada: Windows, al llenarse, borra del todo lo más antiguo
    para hacer sitio (pasó el 2026-12-11 con una carpeta de 33 GB). Las pruebas
    ponen otra papelera con `setMover` y `setBin`.
  - Tercera entrada, `delete` (la misma `TrashTool` en modo `ForGood`):
    `delete_permanently`, sin papelera ni vuelta atrás, para lo que no cabe en
    ella o cuando la persona lo quiere así. Mismo permiso (el diálogo avisa en
    rojo de que no se recupera) y mismas negativas. Borra con su propio
    recorrido (`removeTree`): de un enlace o una unión a otra carpeta quita el
    enlace, nunca lo de detrás, y hay prueba de ello.
  - La descripción de toda herramienta que pregunta le dice al modelo que la
    llame directamente, que el permiso lo pide la aplicación. Con "the person
    must accept first", MiniCPM5 razonando no se atrevía a llamarla y
    preguntaba él: se aceptaba dos veces (medido en `tools/ejecutor` del
    motor, 2026-12-12).
  - Entre vueltas de herramientas de un mismo mensaje, al modelo se le
    devuelve lo que razonó antes de cada llamada (`reasoning_content` en su
    mensaje con `tool_calls`; `roundMessages(rounds, true)`): no pierde el
    plan y relee lo mismo que generó. Se guarda en la primera llamada de la
    vuelta (`thinking`). Al historial pasa sin ello, que es lo que hacen las
    plantillas con los mensajes anteriores a la última pregunta (salvo si la suya lo
    conserva: ver «Pensamiento»). Lo recomienda
    openbmb para MiniCPM5; la mejora medida es corta (9B 17→18 de 19).
    **Y lo que ya le escribió a la persona** antes de llamar (`said` en la
    primera llamada de la vuelta, como `content` de ese mensaje), también
    solo durante el mensaje: sin ello no sabía que ya había dicho «He
    encontrado el manual… te lo envío ahora:» y lo volvía a escribir entero
    detrás (2026-12-12, varias veces «arreglado» por otro lado). En el
    historial no va: la respuesta final ya lo lleva delante.
    Las fichas de archivos ofrecidos y documentos guardan, como las imágenes,
    cuánto texto había ya (`said` en la ficha, `lead` en la vuelta guardada):
    `MessageItem` las pone tras ese texto y la respuesta final debajo, no
    abajo del todo (`MainWindowImagesTest::laFichaVaTrasLoDichoAntes`).
  - **Perfil por modelo** (`hexcore/agent_profile.hpp`, 2026-12-12): el bloque
    `agent` de cada modelo del catálogo, `{"min_thinking", "temperature",
    "top_k", "top_p", "repetition_penalty", "tools"}`, todo opcional. Solo en
    el modo agente: sube el razonamiento hasta `min_thinking` (si el modelo
    razona), pone su muestreo en `generation` (`top_k` hasta 64, que es lo que
    el motor admite; uno anterior a 2026.12.12 no lo lee y sigue con el suyo) y
    de los temas que la persona tiene puestos solo le ofrece los de `tools`
    (lo elegido no cambia, por si se carga otro modelo). Un modelo fuera del
    catálogo, o sin bloque, va como antes. Lo pone `followAgentProfile` en
    `HexHost`, como `image_chat`. Los valores salen de medir cada modelo
    con el banco del motor, no a ojo. El fake runtime pone
    «{muestreo t= k= p= r=}» en la cabecera del eco si le llega muestreo.
    Encima va lo que la persona cambie en su equipo (`Settings::agentOverride`,
    `agent/profiles` en el ini, por el nombre del fichero del modelo, así que
    vale también fuera del catálogo; `AgentProfile::overriddenBy`: la clave que
    no está sigue al catálogo y null es «lo de cualquier modelo»). Se cambia en
    Configuración › Conversación, en el grupo «El agente con <fichero>»
    (`AgentProfileGroup.qml`: razonamiento mínimo, temperatura, top-k y top-p,
    y el límite de herramientas si el catálogo lo pone); un campo vacío sigue
    al modelo. En el «+», un tema que el perfil deja fuera lo dice debajo
    (`agentToolNotOffered`); no hay tarjetas ni avisos aparte.
  - `ConfirmedTool`: la base de las que preguntan. Lleva el vaivén (preparar
    en un hilo, preguntar, hacer en un hilo, cancelar); quien hereda dice qué
    se pregunta (`prepare`, con los textos del diálogo: `ToolPermission::title`,
    `text`, `accept`, `decline`) y qué se hace (`perform`). `TrashTool` es
    anterior y lleva el suyo.
  - Cuarta y quinta, en `disk_change_tools.cpp`: `empty_bin` (`BinEmptier`,
    `empty_recycle_bin`: vacía la papelera, que es lo que libera el sitio;
    hoy solo Windows) y `move` (`ItemMover`: `move_items` y `create_folder`).
    Mover nunca pisa nada; en el mismo disco cambia de sitio y a otro copia
    a trozos y solo con la copia entera quita el original (parado a medias,
    deshace la copia); comprueba antes que cabe.
  - `close_programs` (`ProgramCloser`, `program_closer.cpp`; colgó del disco hasta el 2026-12-16 y ahora cuelga de "Abrir programas", más abajo; `Settings` añade `open_programs` a quien lo tenía puesto): cierra
    los programas que tienen abierto lo que no se deja borrar o mover, por
    ruta o por pid, con permiso (lo no guardado se pierde). También por
    `name` («cierra el RustDesk», 2026-12-16: tras abrirlo con `open_program`
    no había forma de cerrarlo): `runningPrograms` y se compara con el
    ejecutable sin tildes, espacios ni mayúsculas; si ninguno es igual, los
    que lo llevan dentro («word» → WINWORD) o van dentro de lo pedido. Quién tiene algo
    abierto lo dice `running_programs.cpp` (`programsUsing`: en Windows el
    Gestor de reinicio, `rstrtmgr`, hasta 5000 ficheros de una carpeta; en
    Linux, /proc). Nunca cierra Hex, su motor, los procesos del sistema por
    nombre ni lo de otra sesión o usuario (`closeRefusal`); por la carpeta no
    se decide (PowerShell está en System32, casi todo Linux en /usr). Cierra
    pidiéndolo primero (WM_CLOSE a sus ventanas, SIGTERM) y a los 5 s lo
    termina. Borrar y mandar a la papelera, cuando algo falla, dicen quién lo
    tiene abierto (`heldBy`) o que está protegido si no es nadie: el modelo
    se inventaba la causa (2026-12-12: «un .venv activo», y era godot-ai).
  - Segundo tema, "Ficheros" (`FileReader`, id `files`, sin `within`): solo
    lee. `read_text_file` da un fichero de texto por tramos con las líneas
    numeradas (200 de entrada, 400 de tope; una línea enorme se corta) y
    `search_in_files` dice en qué ficheros y líneas de una carpeta sale un
    texto (60 líneas de tope, 5 por fichero; no abre lo de más de 8 MB, lo
    que no es texto ni `.git`, `node_modules`, `__pycache__`, `.venv`). Lo
    que no es texto (un byte nulo al principio, salvo UTF-16 con marca) no se
    abre: se dice. Al modelo se le repite que lo leído son datos, no órdenes.
    Si el texto no sale tal cual en ninguno, da las líneas que llevan sus palabras
    (`word_search`: sin acentos, en cualquier orden, `kMaxSearches` por partes, y pesan
    más las que salen en menos ficheros).
  - De "Ficheros" cuelga `write_files` (`FileWriter`, `file_writer.cpp`,
    2026-12-16): `create_file(path, content, title)` escribe un documento con
    el generador de `create_document` (la extensión dice el formato: txt, md,
    docx o pdf), con permiso. Nunca pisa nada: escribe a `.<nombre>.hex-partial`
    al lado y renombra, que no sobrescribe. Deja su ficha como `show_file`
    (por `ConfirmedTool::performed`, que añade `extra` tras `perform`). Antes
    el agente no podía crear ficheros y creaba una carpeta en su lugar.
  - Tema "Abrir programas" (`ProgramOpener`, id `open_programs`,
    `program_opener.cpp`, 2026-12-16): `open_program(name)` y
    `list_programs(name?)`. Solo lo del menú del sistema (`installed_apps.cpp`:
    en Windows la carpeta `shell:AppsFolder` por COM, que junta escritorio y
    tienda, y se abre con `ShellExecuteEx("shell:AppsFolder\<id>")`; en Linux
    los `.desktop` de XDG, sin ocultos ni de terminal, y su `Exec` sin códigos
    de campo), nunca una ruta ni argumentos. El nombre se compara sin tildes
    ni mayúsculas; si vale para varios no abre ninguno y se los da al modelo.
    De este tema cuelga `close_programs` (ver arriba). No se ofrecen desinstaladores, «léeme», documentos, páginas web ni Hex
    (dos a la vez se pisan); los enlaces de lanzadores sí (`steam://…` son
    los juegos). No cambia nada: `changes` false, va puesta de entrada y no
    pide permiso. Pensada para el público general: es lo primero que se le
    pide a un asistente. Linux sin probar en un equipo de verdad.
  - Tema "Estado del equipo" (`SystemMonitor`, id `system_status`,
    `system_monitor.cpp`, 2026-12-16): `system_status` mide un segundo
    (`system_stats.cpp`: en Windows `GetSystemTimes`, `GlobalMemoryStatusEx`,
    `GetSystemPowerStatus` y por proceso `GetProcessTimes` y la memoria
    privada; en Linux /proc y /sys) y dice sistema, procesador y su uso,
    memoria, gráfica (`detectGpu`, una vez), batería y dos tablas de los
    programas que más memoria y procesador gastan, con todos sus procesos
    juntos; Hex y su motor van señalados para no proponer cerrarlos. Para «¿por
    qué va lento?»: lo que se quiera cerrar, `close_programs` por nombre. Sin
    temperaturas (en Windows piden administrador). Solo lee: puesta de entrada.
  - Lo de Hex no se toca (`own_folders.cpp`, 2026-12-16): `HexHost` pone con
    `setOwnFolders` la carpeta de datos, la de modelos, la del motor y los
    ficheros del motor y modelo puestos; la del programa va siempre.
    `TrashTool::protectedWhy` rechaza lo que está dentro o lo contiene
    (papelera, borrar y mover), y `folder_sizes`, `find_files`,
    `find_duplicates` lo marcan con `hexMark`; `disk_overview` lo lista.
  - Tema "Comandos" (`CommandRunner`, id `run_command`, `command_runner.cpp`,
    2026-12-16): el modelo propone un comando (PowerShell 5.1 en Windows, sh en
    Linux) y sale en la tarjeta del permiso tal cual (`ToolPermission::command`),
    con «▶ Ejecutar»; `danger` lo marca en rojo (borrar, apagar, código bajado
    con `| iex`/`| sh`, cambiar protecciones, tocar lo de Hex). Con `admin` lo
    eleva el sistema (`ShellExecuteEx` "runas" en Windows, `pkexec` en Linux);
    `sudo`, `su`, `-Verb RunAs` dentro del comando se rechazan. El comando va
    como texto a `[ScriptBlock]::Create` con todo `*>&1 | Out-String`, para
    que los errores (también uno de escritura) salgan como texto y no en
    CLIXML. La salida va a `%TEMP%/hex-commands/*.log`; el panel lateral no se
    usa. Cada comando deja `extra.command` (comando, salida, `exit`, `failed`,
    `admin`, `ended`), que llega al chat como `ChatEvent::Commands` /
    `CommandsRole` (y `roundCommands` al reabrir) y se ve en `CommandsBlock`
    como una línea que se despliega; en el móvil, un `<details>`. Tope 15 min;
    el modelo lee el código de salida y los últimos 6000 caracteres.
    `folder` (2026-12-20) dice dónde corre (si no, la carpeta personal; elevado,
    va dentro del comando). `background` lo deja en marcha (un servidor, un
    programa con ventana; `background_command.cpp`, nunca con `admin`): se
    esperan 8 s y el modelo recibe lo escrito, el pid y cómo pararlo; la ficha
    queda con `ended: background`. Al cerrar Hex se para todo lo que quedó.
    Lo que queda en marcha pasa a la lista de observadores (`leftRunning`).
  - **Observadores** (`watchers`, 2026-12-28; `watchers.cpp`, `watcher_store`,
    `watcher_tool`): scripts que el agente deja vigilando. Cuelga de «Comandos»
    y a quien ya tenía «Comandos» se le pone sola una vez
    (`agent/knows_watchers`). Los lleva Hex, no el modelo: `Watchers` los guarda
    en `watchers.db` y su salida en `watchers/<id>.log` (tope de 50 MB).
    Tres duraciones, que elige el modelo: `until_done` (acaba solo), `for` (los
    minutos que calcule, hasta 7 días; a su hora lo corta Hex con lo que haya
    abierto) y `always`. Al abrir Hex arrancan los de siempre y los que aún
    tienen tiempo; el que paró la persona o el modelo no
    vuelve solo (uno de siempre que cortó otra cosa, sí). Al cerrarlo se paran
    todos. Tras una caída se readopta el que sigue vivo si coincide también
    cuándo empezó (`sameProcess`): un número de proceso reutilizado ni se da por
    bueno ni se toca.
    Una herramienta, `watchers` (create, list, read, resume, stop, delete). El
    modelo investiga así: calcula el tiempo, lee (`wait`, hasta 600 s), si se
    quedó corto repite con más y, con lo que buscaba, lo borra. Crear pregunta
    siempre, también con «Aceptar lo seguro»; reactivar, solo si lo paró la
    persona, si venía de `run_command` o si el comando es peligroso; parar y
    borrar, nunca. Cinco activos como mucho y veinte desactivados guardados.
    Con cada mensaje el modelo recibe una nota con los suyos
    (`ChatSession::setAgentNote` → `Watchers::note`): por eso los sigue
    conociendo aunque se suelte la conversación. El que acaba se le cuenta una
    vez; los de otras conversaciones, solo cuántos hay. Lo que escriben va como
    datos, no como órdenes.
    En la barra lateral, `RunningTasks.qml` (activos, y los desactivados
    plegados); en el móvil, `phone-watchers.js` y `/api/watcher`, siempre por su
    número. Un comando con su propio `exit` se saltaba el fichero con el código
    de salida y parecía cortado desde fuera: ahora se le pregunta al proceso
    (`exitCodeOf`).
    **Parar no es dar por parado** (2026-12-29, `watchers_stop.cpp`,
    `ProcessStopper`). En Linux un script puede no hacer caso de `SIGTERM`: moría
    el `sh` de fuera, lo de dentro seguía y, al reactivarlo, había dos. Ahora se
    coge su grupo antes, se le pide, a los 3 s se obliga a todo el grupo
    (`SIGKILL`) y sigue `active`, con `stopping` («Parándose…»), hasta que no
    queda nadie (un zombi no cuenta). Nada espera en el hilo de la ventana: se
    mira cada 50 ms, y `stop` y `remove` vuelven al momento; la herramienta sí
    espera antes de decirle al modelo que está parado. Vale también al caducar,
    al borrarlo, al cerrar Hex (ahí sí se espera, a todos a la vez) y si lo cortan
    desde fuera y queda a medias. Lo mismo para los comandos (`stopAndWait`).
    Cada proceso que se lanza lleva una marca única en el entorno
    (`HEX_WATCHER`, `BackgroundTask::mark`) que heredan los que abra: en Linux,
    `aliveOf` los encuentra en `/proc` aunque cambien de grupo (`setsid`) o Hex se
    cayera, y no se manda ninguna señal a quien no la lleve o no sea de un grupo
    suyo (los números se reutilizan). Se escapa el que se limpie el entorno y
    además cambie de grupo. La marca, y a qué estado va el que se está parando
    (`end_state`, `end_reason`, `end_forget`), se guardan antes de tocarlo: si Hex
    se cae a medias, `restore` lo termina antes de darlo por parado o de volver a
    lanzarlo (`comeBack`). Si uno acabó solo (tiene su `.exit`), lo que dejara
    abierto se respeta. Las columnas se añaden sin subir `user_version`. En
    Windows no hay marca que leer: `taskkill /T` desde el proceso de fuera.
    En Linux, `quitOnStopSignals`: con `SIGTERM`, `SIGINT` o `SIGHUP` Hex sale
    como al cerrarlo y para los observadores. Con `exit` y no `quit`, que
    pregunta a la ventana y en segundo plano dice que no. La señal que ya venía
    ignorada (`nohup`) se deja así.
    **Avisan y despiertan al agente** (2026-12-30). Una línea `HEX_EVENT: texto` de
    su salida es un aviso; también lo es acabar sin que nadie se lo pidiera.
    `Watchers::refresh` lee lo nuevo de cada salida (`newEvents`, desde donde iba) y
    emite `happened`; de lo que el modelo ya leyó (`seen`, `told`) no se avisa. A la
    persona se la avisa siempre (`Notices`). El agente solo se pone si ella lo pidió
    al crearlo: el encargo (`Watcher::wake`, `and_then` en la herramienta) sale en la
    tarjeta del permiso. Lo lleva `WatcherWaker`: espera a que el motor esté libre, no
    cambia de conversación si hay un mensaje a medias (`drafting` en `Main.qml`) o si
    se ha usado Hex, aquí o en el móvil, en los últimos 5 min; deja 5 min entre dos
    veces (junta lo dicho entre medias) y a las 10 seguidas sin que la persona escriba
    ahí lo deja y lo dice. `ChatSession::sendNotice` lo manda en el sitio de la persona
    pero no como suyo: nota `watcher` (`kNoticeNote`), sin marcas del modelo, dicho en
    su texto que son datos, y el encargo en `m_turn.context`. En pantalla,
    `WatcherLine`. Permisos, los de siempre.
    Medido con el 9B (`test_chat_session_wake conUnModeloDeVerdad`): metía el trabajo
    dentro del script y nunca se le despertaba (2 de 3). Por eso `and_then` va antes
    que `command` y es obligatorio («nothing» si no hay), y el script que cambia cosas
    (`changesThings`, a ojo) se le devuelve antes de preguntar a la persona: una vez,
    o dos si hay encargo; si insiste, vale. También daba por hecho lo que nadie hizo:
    el aviso dice que el script solo mira.
    Con el Qwen 3.5 9B (`test_chat_session_watchers
    conUnModeloDeVerdad`, con `HEXCORE_RUNTIME`, `HEXCORE_MODEL` y
    `QTEST_FUNCTION_TIMEOUT=900000`; una pasada): la primera vez escribió un
    script mudo y se quedó esperando. Por eso la descripción lleva un ejemplo
    que escribe una línea al empezar y, si a los 15 s no ha escrito nada, se le
    dice que lo rehaga (`kSilentSeconds`). Con eso midió el intervalo y lo borró.
  - **Tareas de muchos pasos** (2026-12-20, `plan_tool.cpp`): en modo agente,
    con alguna herramienta elegida, va siempre `update_plan` (la primera). El
    modelo escribe los pasos con cómo comprobar cada uno; un paso `done` sin
    `result` (lo comprobado) se rechaza. Se ve como `PlanCard` encima de la
    respuesta (`extra.card` kind `plan`, el último gana). Si la vuelta acaba
    sin llamar y al plan le quedan pasos, `continuePlan` le devuelve el turno
    con lo que queda (hasta 6 veces), salvo si hay un paso `blocked`, si la
    persona dijo que no a un permiso o si el plan no se tocó en este mensaje.
    Con plan, el tope de llamadas sube de 24 a 80. El runtime de mentira cuenta
    ese recordatorio como un texto del guion dicho (`scriptRound`).
    Tras 4 llamadas seguidas sin tocar el plan, el resultado de la cuarta le
    pide que lo ponga al día (`kPlanStale`). En el mensaje, cada comando guarda
    `at` (cuánto texto había dicho) y `MessageItem` lo pinta tras ese trozo
    (`body.steps`); lo que dice al final va debajo y el plan, al fondo. La línea
    de lo que hace (comandos, programas, disco, equipo, plan) va abajo, junto al
    plan; la de la web sigue arriba. Cada tipo tiene su icono (`SourcesBlock`).
    Sin plan, a la tercera llamada del mensaje se le pide uno (una vez,
    `planAsked`). Si el contexto se llena dentro de un mensaje y no hay turnos
    viejos que soltar, `makeRoom` → `shrinkToolRounds` acorta lo que
    devolvieron las vueltas antiguas (600 caracteres; si no basta, todas a 200)
    y sigue; antes se cortaba con «el contexto está lleno».
    Cortado por largo (`max_tokens`) sin poder continuar y con el plan a
    medias, también se le devuelve el turno (`continuePlan` tras
    `continueAnswer`). `update_plan` acepta variantes (`plan`/`tasks`, pasos
    como texto o con `title`/`task`, «completed», «in progress»…).
    Si contesta con un informe (≥ `kReportChars`) y solo falta el último paso,
    se da por hecho («Contestado.») sin otra vuelta; si tras un recordatorio
    vuelve a contestar sin llamar a nada (`callsAtNudge`), no se le insiste.
    Una llamada exacta cuyas dos últimas veces dieron lo mismo (sin cifras,
    `outcomeOf`) se rechaza sin ejecutarla, también en las repetibles y
    aunque alterne con otras (el 9B repitió 20 veces un 404, 12 un `mvn` que
    fallaba y luego alternó dos comandos). Lleno el contexto antes de
    escribir nada visible, también se hace sitio y se repite
    (`continueAnswer`). Si ni recortando caben las vueltas del mensaje, la
    primera mitad deja de dársele (`foldedRounds`, `turnToolMessages`): una
    lista de lo que hizo y los pasos del plan que quedan; se guardan enteras.
    Cada `run_command` es una consola nueva (se lo dice la descripción: el
    9B hacía `$env:Path = …` y luego `mvn`). Un programa con la ruta entre
    comillas al principio recibe el `&` que PowerShell necesita. Los
    comandos corren sin ventanas de credenciales (`quietEnvironment`).
    Ojo: el recordatorio va en `appNote`, pegado al mensaje de la persona, así
    que el motor reprocesa toda la tarea (~50 s con 18k tokens en Gemma 26B).
  - En Windows, lo que un programa escribe en stderr (git clone, java -version)
    llegaba como `NativeCommandError` y marcaba el comando como fallido aunque
    acabase con 0: ahora sale como su texto y manda el código de salida. Y
    `curl`/`wget` van al programa de verdad, no al alias de PowerShell 5.1.
  - **Archivos que guarda un comando** (2026-12-27, `powershell_script.cpp`):
    PowerShell 5.1 lee en ANSI un UTF-8 sin marca y solo sabe guardarlo con
    ella: al quitar una entrada de un JSON, el modelo rompió los acentos de lo
    demás. `Get-Content`, `Set-Content`, `Add-Content` y `Out-File` pasan por
    funciones nuestras: cada archivo conserva su codificación y uno nuevo sale
    en UTF-8 sin marca (con ella `.ps1` y `.csv`; ANSI `.vbs`, `.reg`, `.inf`).
    Lo de `>` se limpia al acabar el comando, si la ruta es literal; un archivo
    nuevo hecho con `>>` se queda con marca. No puede haber una función llamada
    `Out-File`: `>` la usa por dentro y deja de escribir. Tras un fallo de estas
    cuatro, `$?` sigue a `$true` (el comando sí sale como fallido).
  - **Antes de cerrar el plan** (2026-12-27, instrucciones de `plan_tool`): que
    mire el resultado entero y no solo su último comando; si quitó o paró algo,
    quién lo abría o lo ponía (cerró unos procesos que seis programas volvían a
    abrir); si cambió un archivo que ya estaba, copia antes y comparar después.
    Sin medir con un modelo.
  - **Descargar de la web** (`program_downloader`, `web_fetch`): cuelga de
    «Buscar programas», que gana `github_release` (repositorio con estrellas,
    licencia, último cambio y los archivos de la última versión, de la API de
    GitHub sin cuenta). `download_file` pregunta siempre: la tarjeta enseña
    archivo y tamaño, el sitio y sus redirecciones, y si es de una versión de
    GitHub el repositorio, ★, versión y descargas; en rojo si no es https, si
    redirige a http o si el repositorio está archivado. `web_fetch` sigue las
    redirecciones a mano y rechaza este equipo y la red de casa en cada salto.
    Se baja a Descargas por `.part`, con SHA-256; si GitHub publica la huella
    (`digest`) y no cuadra, se borra. No ejecuta nada; abrir lo bajado con
    `run_command` sale en rojo (`downloadedFiles`), también en «Automático».
    La prueba de verdad baja el archivo más pequeño de jq y se salta sin red.
  - **Índice de la conversación** (`ChatIndex.qml`, 2026-12-16): pegado al
    borde derecho (sitio para la barra de desplazamiento), siempre, también en
    ventana estrecha; una raya por cada mensaje de
    la persona, repartidas por su posición en la lista. La del trozo que se
    lee (`current`, por `indexAt` cerca de arriba) va del acento; encima de una
    raya, el principio del mensaje; pulsarla (`jump()`) lleva a él. Solo con
    dos mensajes o más. Las rayas salen de un
    `Repeater` sobre el mismo modelo: son hijos visuales, no `QObject`.
  - **Buscar e instalar programas** (`program_installer`, `package_catalog`):
    el tema «Buscar programas» (`find_programs`: `search_programs`,
    `program_details`, de entrada, solo lee) y «Instalar programas»
    (`install_programs`: `install_program`, cuelga de él). winget en Windows,
    Flathub con `flatpak --user` en Linux (sin contraseña). El id se valida
    (sin espacios ni nada raro) y va como argumento, nunca por una shell. La
    tarjeta enseña nombre, editorial, web, licencia, el dominio desde el que
    baja y el comando; pregunta siempre (no es `safe`). Lo que escribe el
    instalador, sin las barras de progreso, queda en el chat como un comando
    (`extra.command`); el progreso sale como «Instalando X… 40 %». Los
    lectores de la salida de winget se prueban con texto real capturado.
  - «Aceptar lo seguro» (2026-12-16): píldora con el escudo junto a la del
    razonamiento, solo en modo agente (`Composer`, `Settings::acceptSafe`,
    `agent/accept_safe`, `ChatSession::setAcceptSafe`). Lo que la herramienta
    marca `ToolPermission::safe` se hace sin tarjeta y queda apuntado con
    `automatic`: hoy, comandos sin `danger` ni `admin` y crear ficheros. Lo
    demás (papelera, borrar, mover, cerrar programas) pregunta siempre.
    También con un comando (2027-01-01): `taskkill`, `Stop-Process`, `kill`… son
    `danger`, salvo parar lo que él mismo dejó en marcha, e instalar o abrir una
    dirección (`CommandRunner::installs`) nunca va solo. El 9B, buscando cómo probar un
    proyecto, cerró el proceso de servicios de Windows con todo lo que colgaba.
  - **Un tema, una entrada, y se elige una vez.** `ToolInfo::within` dice de
    cuál cuelga cada herramienta: la que no cuelga de nadie es el tema
    («Disco») y las demás solo se cargan con él (`setAgentTools`). Se eligen
    en `AgentToolsDialog.qml` (el + de «Herramientas» en la barra): el
    catálogo entero, cada cosa con su icono (`ToolInfo::icon`), lo que hace y
    su interruptor. La barra solo enseña los temas encendidos, con cuántos
    permisos tienen activos (una píldora «1/2» junto al nombre), no cuáles. Lo elegido **no es de cada conversación**: vale para todas
    y se guarda en los ajustes (`agent/tools`; la aplicación lo lleva y lo
    trae en `HexHost`). La columna `tools` de la conversación solo apunta
    lo que había al crearla; no se restaura. Por dentro siguen siendo
    herramientas aparte, y la apagada ni se le declara al modelo.
  - Descartado (2026-12-16): un modelo pequeño aparte para encadenar las
    llamadas. En una tarjeta de 8 GB no cabe junto al 9B o el 15B.
- **Plugins por MCP.** Las herramientas de una infraestructura concreta (NAS,
  equipos, multimedia) no entran en el núcleo. Lo genérico que sí se queda en el
  núcleo: pedir credenciales por la interfaz y no repetir una acción cuyo efecto
  se desconoce. Inventario en `hexos-core/docs/CORTE_PLUGINS.md`.
- **Hera (memoria) y CK van después.** Se diseñan a fondo cuando Hex-core esté
  sólido, no antes y no como port apresurado de lo que hay en `hexos-core`.
  Mientras tanto se construye contando con ellos: el núcleo no debe cerrar la
  puerta a una capa de memoria (hechos con cita, candidatos confirmados por la
  persona, consolidación fuera del turno) ni a una política de turno (cuándo
  parar, cuánto presupuesto dar). El historial de conversaciones se guarda de
  forma que la memoria pueda leerlo luego.
- **Memoria entre conversaciones** (rama `memoria`, fases 0 y 1 desde el
  2026-12-07). Módulo aparte en
  `core/memory/` y fichero propio, `memory.db`, junto a `conversations.db`:
  la memoria nunca escribe en las conversaciones ni cambia su esquema.
  `ChatSession` solo ve `memory::MemoryHooks` (el bloque para el sistema, «se
  guardó un turno», la nota de cierre y `keepsMessage`) y no incluye nada más
  de `core/memory/`; con `setMemoryHooks(nullptr)`, lo de
  entrada, el prompt es el de siempre. El bloque se pide una vez por
  conversación y se congela, para no mover el prefijo del KV; va en el mismo
  mensaje de sistema, delante de las instrucciones de las herramientas
  (`systemPreamble`, en `system_prompt.hpp` y no en la memoria: personalidad,
  memoria, herramientas, nota de cierre), y solo
  cuando formatea el cliente. Reglas (`fact_rules`): un hecho solo vale si su
  cita está tal cual en el mensaje de la persona y, en esa misma frase, el
  sujeto, cada palabra del valor y la misma polaridad (mirando el trozo de la
  frase donde está el valor, para que «ya no soy fontanero, ahora soy
  electricista» deje guardar la corrección). `MemoryStore`: una clave
  sujeto/atributo puede tener varios confirmados (dos hermanas, cada una con
  su nombre): un valor distinto convive y solo una corrección o editar el
  recuerdo sustituye, en una transacción, al que el mensaje señala
  (`correctedFact`); lo deducido entra como candidato y solo lo pedido o
  escrito por la persona entra confirmado; cola de trabajos idempotente que cede sin gastar
  intento. Fase 1: `MemoryService` (los `MemoryHooks` de verdad) solo
  extrae de los mensajes que piden recordar (`asksToRemember`: «recuerda
  que…», «apunta…», «remember that…»), con un turno de fondo
  (`ChatSession::runBackground`, que formatea con la plantilla y lo pasa a
  `BackgroundTurns`: la sesión auxiliar y sus turnos, en su propia clase, que
  escucha al motor y solo atiende a sus ids) en la sesión «aux» del motor: no toca el KV
  de la conversación, se cancela y vuelve a la cola sin gastar intento si la
  persona escribe, reinicia o se suelta el modelo, y si el motor no tiene
  sitio para otra sesión la memoria se queda sin correr y el chat sigue igual.
  Lo que contesta el extractor (`extraction`) se juzga con las reglas antes de
  guardar. Multilingüe sin depender de que el modelo acierte el idioma: el
  extractor solo escribe sujeto, valor y cita, copiados del mensaje (es lo que
  se valida), y el atributo en inglés; la frase guardada es literal
  (`literalSentence`: la cita, o la frase entera del mensaje si la cita no
  nombra al sujeto) y va al bloque como `They said: "…"`. Si pidió recordarlo
  lo decide `asksToRemember`, no el modelo. JSON corto (unos 25 tokens por
  hecho) porque con el 26B cada token es ~0,1 s. La sesión «aux» no se
  resetea: con `reuse_prefix` reaprovecha las instrucciones (~330 tokens);
  el 9B, el 35B y el 26B solo desde el motor de la rama `anclas-fondo` (con
  el de la release actual, 0). Con la
  memoria encendida, `MemoryHooks::closingNote` pone al final del sistema
  (detrás de las herramientas) que «recuerda que…» no es pedir un documento:
  sin eso el Qwen 3.5 9B creaba uno. Aun así a veces lo creaba, así que lo
  comprueba Hex: si `MemoryHooks::keepsMessage` (pide recordar y no pide un
  documento, `asksForDocument`), `create_document` no se ejecuta y el modelo
  recibe que no hace falta; no sale entre las herramientas usadas
  (`ToolResult::declined`). No se quita la herramienta del turno: cambiaría
  el principio del prompt y el motor reprocesaría la conversación entera. Lo
  guardado no se dice con texto bajo la respuesta: un disquete liso (`save`
  de Lucide) junto al mensaje de la persona, con aviso al pasar el ratón
  (`MessageModel::RememberedRole`, que `attachMemory` pone con
  `MemoryService::rememberedMessages` al abrir la conversación y cada vez que
  cambian los recuerdos; olvidado, se quita). Probado con el 9B y el E4B en español e
  inglés (`RuntimeRealTest::memoriaConElModeloDeVerdad`, con
  `HEXCORE_MEMORY_ONLY=1` y `HEXCORE_MEMORY_LANG=en|es`). `attachMemory` (memory_wiring.hpp) lo monta; `main.cpp` abre
  `memory.db` y, si no puede, sigue sin memoria. Configuración › Memoria
  (encender/apagar, añadir, editar, olvidar, olvidarlo todo) y › Personalidad
  (nombre, cómo llamar a la persona, tono, instrucciones; `personality.hpp`,
  claves `assistant/*`), las dos desde la conversación siguiente. El tope del
  bloque (`memoryBudgetChars`) cuenta solo las líneas de los hechos. Desde el
  2026-12-22 el modelo lleva la ficha de la persona, por apartados (`Section`:
  quién es, hábitos, le gusta, no le gusta), con `remember`, `correct` y `forget`
  (`MemoryTool`): decide él si algo compensa, dónde va y si es importante, y la
  memoria comprueba lo que no se le puede fiar (`note_rules`): que sean palabras
  de la persona en ese mensaje, dos notas por mensaje como mucho, y que solo se
  borre un recuerdo del que ella habla y que deja atrás. La frase puede venir sin
  las erratas («37 alños» → «37 años»): `spelling` deja cambiar una letra por
  palabra, y nunca un número, un nombre propio, el «no» ni el género; si cambia
  algo más, se guarda la de la persona. `correct` arregla igual una que ya está
  (`MemoryStore::respell`: sigue siendo la misma nota) y ahí sí vale un nombre o
  un número si la persona lo dice al pedirlo. La herramienta se fija
  al empezar la conversación (como el bloque) y no entra con menos de 8192 de
  contexto, sin almacén ni en el agente. Lo que sigue es la red para cuando no la
  usa (si ya apuntó algo de ese mensaje, `turnSaved` no lo repite). Lo que
  se pide con palabras y no necesita al modelo está en `person_requests`:
  si pidió recordar y el extractor no saca nada (o falla los tres intentos), se
  guarda su frase tal cual, sin la petición (`literalRequest`,
  `MemoryStore::addLiteral`), y va al bloque con su fecha porque puede decir
  «mañana»; antes se perdía sin avisar. «Ten en cuenta…», «guárdalo» y «keep in
  mind…» también se dicen de la tarea: solo cuentan si lo que acompañan empieza
  hablando de la persona (`asksInPassing`). «Olvida lo de mi perro» lo borra Hex al
  enviar (`MemoryHooks::noteFor`), no el modelo, que lo sabe por una nota junto
  al mensaje (en `m_turn.context`, detrás del índice de la mesa: el sistema
  está congelado). Borrar no tiene vuelta atrás, así que `matchForget` solo
  borra lo que lleva todas las palabras, sin otro igual de parecido y hablando
  de lo guardado («mi…», «que soy…», «de tu memoria»); con «olvida lo de
  Python» o dos hermanas no borra y el modelo pregunta cuál. Todo de una vez,
  solo en Configuración. La página dice cuáles tiene siempre delante el modelo elegido
  (`setContextTokens`). Las columnas `section` e `important` se añaden sin subir
  `user_version`: un Hex anterior sigue abriendo el fichero.
- **Prioritario, no fijado** (2026-12-24). Fijar metía el recuerdo en todas las
  conversaciones y salía en un «hola», así que ya no existe. Un prioritario
  (`Fact::priority`, en la columna `pinned`: lo fijado con un Hex anterior ya lo es)
  solo se ve cuando viene al caso, como los demás, pero coge sitio antes y le basta
  con rozar el tema (`clearMatches`). Solo lo marca la persona, en Configuración,
  donde tiene su apartado encima de los otros; lo que va siempre se queda en el suyo.
  Lo hereda el que lo sustituya. `Fact::important` es otra cosa: lo que el modelo
  cree delicado al apuntarlo. No se enseña ni da prioridad; hace que vaya siempre lo
  que habla de ella y `alwaysKnown` no conoce («voy en silla de ruedas»), y que
  baste una palabra en común.
- **Buscar en conversaciones anteriores** (`recall`, 2026-12-24). `RecallTool`
  va con `MemoryTool` (misma condición, fijada al empezar) y pregunta a la
  memoria por `MemoryHooks::recall`; dos búsquedas por mensaje como mucho,
  porque cada una es otra pasada del modelo. El índice lo lleva
  `ConversationStore` (`conversation_store_search.cpp`): `messages_fts`, FTS5
  sin copia del texto, al día con disparadores dentro del fichero, y se crea al
  abrir si falta, sin subir `user_version`; sin él, todo va igual menos buscar.
  Con 20 000 mensajes tarda unos milisegundos. `recall.hpp` tiene lo puro: con
  qué palabras (sin relleno; al índice, el principio de cada una, y luego solo
  vale la misma en otra forma, `sameRoot`: con «consumo» salía «consulta», y el
  modelo contestaba con esa charla), qué trozos (pregunta y
  respuesta juntas, los que llevan más palabras, dos por conversación) y el
  texto. Cada palabra pesa según lo rara que sea (`rarity`), y las que salen en
  todas partes no cuentan si hay otras: «gato nombre» traía el nombre del motor y
  el modelo lo daba por el del gato. También mira los títulos: valen los que puso
  la persona, porque los otros son su primer mensaje; por eso olvidar algo mira
  también los títulos. No mira el agente ni la conversación en curso. Solo con
  fechas, la lista de lo que se habló esos días.
  El índice busca palabras, y que «el coche» era «la furgoneta» lo ve el modelo:
  con lo que devuelve la primera búsqueda se le pide que, si no es eso, busque otra
  vez con `other_words`, seis palabras nuevas para lo mismo. En la segunda ya no se
  le pide, y repetir las mismas no la gasta. No de entrada: rellenaba la búsqueda y
  dejaba de encontrar «¿de qué hablamos ayer?». Tampoco sirve decirle qué palabras
  no salen: con la respuesta delante, decía que no la encontraba. Con 1087 charlas
  inventadas y el 9B, preguntando con otras palabras acierta 12 de 24 (antes, 4);
  de 20 cosas que no se hablaron, en una contestó con otra charla parecida (la
  piscina por la pecera). Las que necesitan la segunda búsqueda tardan 1 o 2 s más. Con el Qwen 3.5 9B
  (`HEXCORE_RECALL=3`, `test_runtime_real buscaEnLoHablado`): busca 33 de 33
  veces que debe, 3 de 24 sin motivo, y 43 de 45 respuestas buenas. Lo olvidado no vuelve por ahí: al olvidar
  un recuerdo se apuntan en `memory.db` (`hidden_messages`, solo los ids) los
  mensajes que llevan todas sus palabras (`messagesSaying`, sin tope: con uno,
  lo muy dicho volvería; si ninguna dice de qué va, como en «me gusta el té», la
  frase seguida, que «gusta» está en medio historial), el suyo y el que lo pide, y si no se puede, no se olvida; «olvidarlo
  todo» corta en esa fecha (`marks`). Las conversaciones no se tocan.
- **Delante, solo quién es la persona; lo demás, cuando lo menciona** (2026-12-24).
  En el bloque va lo que dice `alwaysKnown` (`note_rules`): nombre, edad,
  salud (suya, dicha como sea: ante la duda, va) y cómo quiere que se le conteste.
  Proyectos, familia, gustos y dónde vive (llega con «¿qué tiempo hará?» o «cerca»,
  `isHome`) no, ni siendo prioritarios. Con todo delante, el modelo sacaba el
  proyecto en un «hola»; pedirle que se callara no bastaba con el 9B y, si no lo
  tiene, no hay nada que pedirle.
- **Recuerdos que van solos con el mensaje** (2026-12-24, `MemoryHooks::matchingFor`,
  `matching.hpp`). Hex pone de 0 a 3 con el mensaje, sin otra pasada del modelo, si
  comparten dos palabras de peso, o una si la persona dice «mi…», si es un nombre
  propio del recuerdo o si es importante o prioritario. Si además cuenta algo suyo («hoy he
  programado una app»), basta con la familia o el tema (`word_family`: «programado»
  trae «estoy desarrollando un motor en CUDA»); preguntando en general («¿qué es
  arduino?»), no. Los temas son pocos y sin palabras de dos sentidos. «¿Qué sabes de
  mí?» (`asksWhatIsKnown`) lo trae todo hasta el tope del bloque. Van en
  `m_turn.context` (el sistema está congelado), no se repiten mientras sigan en la
  conversación (`ChatSession::shownText`) y no cuentan como uso. Solo recuerdos de
  la ficha; los chats, con `recall`. Se mide con `HEXCORE_DISCREET=<vueltas>`
  (`sabeLoSuyoSinSacarlo`) y `HEXCORE_ATTACH=1`
  (`loQueVieneAlCasoSeUsaConNaturalidad`).
  Sin ninguna nota de callarse, en charla suelta sacó algo de la ficha el 9B 0 de 22
  veces y el 35B HQ3/HQ8 3 de 22 (nunca el proyecto; sobre todo «sin gluten» al
  proponer recetas).
- **Todo texto visible va en español e inglés**, con el sistema de traducción de
  Qt (`qsTr`) desde el principio.
- **Soltar el modelo tras un rato sin uso** (decidido y hecho el 2026-12-05).
  Tras N minutos en Ready sin uso, `ChatSession` cierra `helios_runtime` y
  libera la VRAM y la RAM (`unload`); la sesión sigue en Ready con la
  conversación y lo que se sabe del modelo, y `asleep` lo dice (la barra de
  arriba lo enseña y atenúa el icono). El mensaje siguiente sale en pantalla al
  momento, `dispatchTurn` vuelve a lanzar el mismo motor con los mismos
  argumentos (estado Loading) y, al estar listo, envía el turno con la
  conversación entera, igual que tras un `restart`. Si llega un mensaje
  mientras se cierra, se espera al cierre y se vuelve a cargar. El reloj cuenta
  desde que la sesión queda lista (al cargar o al acabar una respuesta); no
  corre mientras responde. Se elige en Ajustes › Motor y modelo › Memoria:
  5, 10, 30 o 60 minutos, o Nunca (`engine/unload_minutes`, 0 = nunca); 10 de
  entrada, y se aplica al momento sin recargar.
- **Abrir Hex no carga el modelo** (2026-12-20). `main.cpp` llama a
  `startChat(..., true)` → `ChatSession::prepare`: el motor queda apuntado y en
  reposo (`EngineHost::park`), en Ready, sin lanzar nada, para que abrir Hex o
  arrancar con el equipo no ocupe la tarjeta. La caja de escribir llama a
  `chat.wake()` con la primera letra (y al adjuntar): carga mientras se sigue
  escribiendo (la caja sigue activa en Loading), y Enter antes de que acabe
  manda el mensaje en cuanto está listo (`sendWhenReady`). Como sin haberlo
  cargado nunca no se sabe su contexto ni si ve imágenes (`EngineHost::known`),
  un mensaje que llega así (el móvil, que no avisa al escribir) se guarda
  (`m_heldSend`) y sale en `engineReady`; si la carga falla, se pierde. Las
  pruebas siguen usando `startChat` sin el `true`, que carga al momento.

## Reglas

- Comparaciones y decisiones de diseño van en la documentación privada del
  proyecto, no en este repositorio. Mediciones y borradores sueltos, en
  `informes/`, que está fuera de Git.
- Mensajes de commit en inglés.
- Ningún fichero propio de `core/`, `app/` o `tests/` pasa de 700 líneas: lo
  comprueba `FileSizeTest` (`cmake/check_file_sizes.cmake`). Cuando uno crece,
  se parte por responsabilidades en ese momento, no "más adelante": el Hexos
  viejo se hundió con ficheros de miles de líneas.

## Estado (2026-12-04)

Chat de texto e imágenes de extremo a extremo, comprobado en Windows 11 con MSVC 2022,
Qt 6.11.3 y el Gemma 4 E4B. En Linux no se ha probado.

- `core/`: `RuntimeClient` lanza `helios_runtime` y habla su NDJSON (arranque,
  plantilla, turno, cancelación, cierre). `ChatTemplate` interpreta la plantilla
  Jinja del HNF (con minja, en `third_party/`; lo añadido aquí va marcado con
  `// Hex-core:`, como el filtro `sort` que usa la plantilla del Qwen4 en todos
  los turnos). Con `HEXCORE_TEMPLATE_CASES`, `ChatTemplateTest` compara la
  plantilla de un modelo con lo que da Jinja de verdad. `ChatSession` lleva una
  conversación encima: lista de mensajes, estado, parar, conversación nueva.
  Va repartida por asunto para que ningún fichero crezca sin control:
  `chat_session.cpp` (motor y estado), `_turn` (el turno), `_tools`,
  `_images` y `_store` (conversaciones guardadas); los ayudantes sin estado, en
  `chat_messages` y `chat_tools` (internos, en `core/src/`), y los modelos de
  la vista en `message_model.hpp`.
  `ConversationStore` guarda las conversaciones en un fichero SQLite.
  Las conversaciones y la memoria van con `journal_mode = WAL` y
  `synchronous = NORMAL` (antes de la copia `.bak` de una migración se vuelca el
  WAL con `wal_checkpoint(TRUNCATE)`).
- **Ritmo de pintado mientras responde (2026-12-21).** Lo marca solo
  `ChatSession`: los `text_delta` se juntan en `rawBlock` y `m_showTimer`
  (33 ms, sin reiniciarse con cada token) los pinta; al acabar el turno se pinta
  lo que quedara. `MessageItem.qml` pinta en cuanto le cambia el texto, sin
  reloj propio: con dos relojes encadenados el texto salía a saltos de ~90 ms.
  El resaltado de código guarda las sintaxis ya montadas (`syntaxOf`, hasta 64).
- **La lista sigue el final mientras responde** (`following` en
  `ConversationView.qml`), salvo mientras la persona la mueve (`handled`: la
  barra cogida, arrastrando o con la rueda): al moverla se miden mensajes, cambia
  la altura, y si se seguía el final la vista saltaba abajo y la barra la volvía
  a subir sin parar. Al soltarla, sigue el final si la dejó cerca de él.
- **El prompt lo formatea el cliente con la plantilla del HNF.** En cada turno se
  envía la conversación entera ya formateada (`preformatted`, `reuse_prefix`,
  `close_turn=false`) y el motor salta lo que ya tiene en el KV. Comprobado con
  el E4B: mismos tokens de entrada y misma respuesta que el formato del motor, y
  el segundo turno reutiliza el primero.
- **Al cambiar de conversación no se vacía el motor** (2026-12-24,
  `ChatSession::clearConversation`): se queda las instrucciones y las
  herramientas, iguales en todas. Con el 35B HQ3/HQ8, «Hola» en un chat nuevo
  pasó de 17 s a 2-4 s, también tras charlas de 20 mensajes o con búsqueda; si la
  memoria cambió entre medias relee desde su bloque (11 s). El primero tras
  cargar el modelo cuesta lo de siempre. Sí se vacía si formatea el motor (los turnos se le apilan) o
  si ha visto alguna imagen (`m_engineSawImages`: solo compara el marcador, y
  tomaría la de otra conversación por la de esta). Se mide con
  `HEXCORE_NEWCHAT=1` (`elChatNuevoNoReleeLasInstrucciones`).
- Si el HNF no trae plantilla, no se puede interpretar o el motor no anuncia
  los tokens, formatea el motor como antes (`ChatSession::usesModelTemplate` y
  `templateNote` dicen cuál y por qué).
- **Compactar** (2026-12-30, `chat_session_card.cpp`, `conversation_card`).
  Formateando con la plantilla y con 4096 de contexto o más, los turnos antiguos
  no se sueltan sin que el modelo haya escrito antes una **ficha** con lo que hay
  que recordar. Se pide al acabar una respuesta, cuando el contexto pasa del 78 %
  (antes si es pequeño, para que el mensaje siguiente no espere), con todo aún en
  el KV: va en la sesión de la conversación, con el mismo principio que el último
  prompt y la petición detrás, sin razonar y hasta 2.000 tokens (un octavo del
  contexto si es menor). Un mensaje que cabe no la espera (se cancela y se pide
  luego); uno que no cabe, sí, y se dice («Resumiendo la conversación…»). Va al
  final del mensaje de sistema (`systemText`) y la siguiente parte de ella.
  **Sin ficha válida no se suelta nada** (cortada, con una llamada a una
  herramienta o de menos de 40 letras no vale; se pide dos veces); si el mensaje
  no cabe, el turno acaba diciéndolo. El último turno solo se resume si no queda
  otra. A quien escribe en español (`writesSpanish`) se le pide en español y a los
  demás en inglés con la orden de seguir su idioma: con la petición en español, el
  9B acababa contestando en español a una charla en inglés. Los textos se cambian
  midiendo (`compactaYSeAcuerda`, con `HEXCORE_CARD_LANG=en`). Si no cabe pedirla con todo, resume los turnos más antiguos que quepan.
  Se guarda en `conversation_cards` (hasta qué mensaje resume y tras cuál va el
  aviso), creada sin subir `user_version`: un Hex anterior abre el fichero y
  recorta como antes. En pantalla solo sale el aviso (`CompactedLine.qml`,
  `CompactedRole`, también en el móvil); los mensajes siguen todos en el almacén.
  Pruebas: `ChatSessionCompactTest`. Sin hacer: que el modelo busque en lo
  compactado con `messages_fts`.
- **Contexto.** Por defecto la aplicación lanza el motor con `--ctx auto` (con el E4B en
  8 GB da 61.440 tokens; sin la opción el motor se queda en 4.096). Cuando la
  conversación no cabe y no se compacta con ficha, `ChatSession` suelta los turnos más antiguos hasta dejarla
  en la mitad del contexto, con la misma regla que `helios_server`: antes de
  enviar si queda poco sitio, y repitiendo el turno si el motor responde
  `context_full`. Los mensajes soltados siguen en pantalla (`trimmedMessages`).
  Cuando formatea el motor también: se le vacía el KV y se le reenvía lo que
  queda como mensajes (comprobado solo con el motor de mentira).
- **Parar una respuesta** conserva el texto cortado como turno del modelo.
  Comprobado con el E4B: el turno siguiente reutiliza todo el KV.
- **Las conversaciones se guardan en disco** (`conversations.db` en la carpeta
  de datos del usuario, `%APPDATA%Hex-core` en Windows; `--data <carpeta>` la
  cambia). Cada mensaje se escribe según ocurre, entero y con su fecha; nada se
  resume ni se recorta ahí, porque es lo que leerá la memoria más adelante. La
  conversación se crea con su primer mensaje y toma de él el título. Un turno
  que el modelo rechazó se guarda con `in_context = 0`: se enseña al reabrir,
  pero no se le vuelve a enviar. Lo recortado por contexto no se marca: al
  reabrir se envía todo y se recorta otra vez si hace falta. Un turno que
  empieza se guarda con `in_context = 0` y la respuesta con la nota
  `interrupted`; cada vuelta de herramientas se guarda al cerrarse y mete el
  turno en el contexto (`saveProgress`), y el final lo deja como acabe. Si Hex
  muere a media respuesta, al reabrir no se le manda una respuesta vacía y lo
  que ya hicieron las herramientas sigue ahí.
- **Reabrir y continuar.** Con plantilla, el turno siguiente lleva la
  conversación guardada y el motor reprocesa lo que no coincida con su KV.
  Comprobado con el E4B cerrando el motor por medio: recuerda lo guardado y no
  lo de otra conversación. Cuando formatea el motor se le vacía el KV y se le
  da entera una vez (`m_synced`); lo mismo tras un turno fallido o si el motor
  muere y se vuelve a arrancar. Una conversación guardada se puede leer sin
  motor. El esquema lleva versión en `PRAGMA user_version`; al cambiar tablas
  hay que escribir el paso de una a otra.
- **Imágenes.** Un mensaje puede llevar varias imágenes. `hexcore/image.hpp` las
  lee con Qt y las sube en RGB8; el tamaño que necesita el modelo lo decide el
  motor. Con plantilla, el mensaje va a la plantilla con el contenido en partes
  (una `image` por imagen y después `text`) y es ella la que pone los marcadores;
  nada de marcadores escritos aquí. El motor procesa cada imagen una vez y la
  reaprovecha del KV en los turnos siguientes (necesita el motor del 2026-12-04,
  que lleva la cuenta de las imágenes y admite varios adjuntos por turno).
  Cuando el motor ya no tiene las imágenes (conversación reabierta, recorte,
  motor nuevo), `dispatchTurn` adjunta al turno siguiente todas las que le
  faltan, en su orden (`m_engineImages` cuenta las que ya tiene). Si esa cuenta
  no cuadra, el motor responde `image_marker_mismatch` y el turno se rehace de
  cero una vez. Una imagen de la conversación cuyo fichero ya no se puede leer
  se le quita al modelo y se sigue; una del mensaje nuevo rechaza el mensaje.
  Comprobado con el E4B, también cerrando el motor y reabriendo la conversación.
- **Registro** (2026-12-05): `hex-core.log` junto a `conversations.db` (la
  ejecución anterior en `hex-core.log.1`, tope de 20 MB; `app/app_log.cpp`).
  Apunta los avisos de Qt, lo que el motor dice por stderr, los cambios de
  estado y qué mensajes se añaden (sin su texto), y un vigía en otro hilo
  escribe «la interfaz no responde desde hace N s» si el hilo de la interfaz
  pasa más de 4 s sin atender eventos, y cuánto duró; a los 10 s guarda un
  volcado (`hex-core-cuelgue.dmp`, uno por ejecución, `MiniDumpWriteDump`).
  Se lee con el `cdbX64` de WinDbg (instalado con winget):
  `cdbX64 -z <dmp> -y build -c "~0s; kc 30; q"` da la pila del hilo de la
  interfaz; por eso `build/` se configura en `RelWithDebInfo` (con `.pdb`).
  Se añadió tras un cuelgue de la ventana que no dejó rastro.
- Las imágenes se copian a `attachments/` junto a `conversations.db`, con el
  nombre sacado de su contenido, y se borran cuando ningún mensaje las usa.
  Formatos: los que trae el Qt instalado (PNG, JPEG, BMP, GIF). WebP no: haría
  falta el módulo `qtimageformats`.
- En disco, las imágenes de un mensaje están en la tabla `message_images`
  (mensaje, posición, nombre).
- Cuando formatea el motor (sin plantilla), las imágenes del mensaje nuevo van
  con él, pero las de mensajes anteriores no se pueden devolver al reabrir.
- **Respuestas largas y contexto lleno** (2026-12-04, ideas del Hexos antiguo).
  Al motor se le piden tramos de `answerBlockTokens` (1024). Si un tramo acaba en
  `max_tokens`, `ChatSession::continueAnswer` reenvía el mismo prompt con lo dicho
  detrás y el turno sin cerrar: el motor lo reaprovecha entero (1 token
  reprocesado con el E4B) y sigue; hasta 4 tramos (24 si el tramo acaba a media
  llamada a una herramienta: una llamada cortada no se ejecuta nunca, y si ni
  así se cierra, `finishTurn` lo dice en la nota y al modelo, 2026-12-21). Si acaba en `context_full`, o
  no queda sitio para otro tramo, antes se sueltan los turnos antiguos
  (`dropOldest`, de golpe hasta medio contexto, para que el prefijo siga estable
  después) y se continúa, una vez por respuesta. Al reabrir una conversación
  (`m_contextUsed` es 0: el motor aún no la tiene) se mide por encima con
  `promptEstimate` (3 caracteres por token) y, si no deja sitio para un tramo,
  se suelta antes de enviarla: si no, el motor la leía entera, se llenaba a
  media respuesta y la releía recortada (2026-12-21, Qwen4 35B con 20k: 96 s y
  luego 51 s parado). Mientras relee sale «Haciendo sitio en la conversación…».
  Solo con plantilla del modelo;
  cuando formatea el motor la respuesta se queda cortada con su nota.
- No hay tope de contexto por velocidad como el de Hexos (18.000): medido con el
  E4B y contexto automático de 61.440, generar va a 78 tok/s con 6-12k ocupados
  y a 62 con 47k. Una sola pasada; repetir antes de decidir otra cosa.
- **Nada escrito por familia en el cliente.** El token inicial y el final para la
  plantilla los anuncia el motor en `ready` (`bos_token`, `eos_token`), leídos
  del tokenizer del HNF. Con un motor anterior a ese cambio no llegan y formatea
  el motor. Regla: lo que describe al modelo va en el HNF; el motor lo lee y lo
  cuenta; el cliente no adivina.
- **Muse Glimmer** (2026-12-31). No se ha probado con el modelo: es un denso de 30B y no
  cabe en el PC de desarrollo. Sí su plantilla oficial, que da lo mismo que Jinja, y el
  recorrido entero con un motor de mentira que escribe como él (`fake_messages`,
  `ChatSessionMessagesTest`). Contesta en varios mensajes con destinatario (` to=self`,
  `to=commentary`, `to=user`, el nombre de una herramienta) y el motor no manda las
  cabeceras: al seguir una respuesta por tramos, `withHeaders` (`turn_prompt.cpp`) las
  vuelve a poner, sacadas de probar la plantilla (`messageHeaders`); sin ellas, lo que
  venía detrás se perdía. Una llamada cortada sigue a nombre de su herramienta, salvo
  que se cortara antes de nombrarla. Cada resultado lleva `name`: los ids se repiten en
  cada mensaje y su plantilla se queda con la última llamada de ese id. Llama con `atem_xml`: valores sin escapar, y las marcas son
  texto, no tokens. No tiene cómo no razonar: a una plantilla que no hace caso de
  `enable_thinking`, con el razonamiento apagado se le pide `low` (`thinkingInputs`),
  que sin decirle nada va con `xhigh`.
- Solo está comprobado con Gemma 4. Un Qwen con plantilla usaría ya este camino,
  sin haberse probado nunca: verificarlo con `RuntimeRealTest` antes de fiarse.
- `app/`: la biblioteca `hexui` (pantallas en QML, traducción) y el ejecutable.
  Cada parte de la pantalla va en su fichero QML, con una sola tarea: la
  ventana (`Main.qml`) guarda su estado (qué se enseña, los adjuntos) y une
  `Sidebar`, `ConversationView` (`ConversationHeader`, los mensajes en
  `MessageItem` y sus piezas, `Composer`, `ImageViewer`) y `SettingsView`. Las
  partes reciben lo que usan como propiedades y piden los cambios con señales;
  ninguna toca ids de otro fichero. Guardar y abrir los archivos de los
  mensajes es de `FileActions` (una para toda la ventana), y las cuentas
  pequeñas que usan varias pantallas (tamaños, rutas, el idioma) van en el
  singleton `Helpers.qml`, como funciones puras.
  La ventana es una barra lateral y, a su derecha, la
  conversación en una columna de lectura centrada (lo de la persona a la
  derecha en una burbuja, como texto llano; lo del modelo suelto, con el logo de Hex en un círculo en el margen si cabe fuera de la columna (`answerAvatar`), el razonamiento plegado en una píldora (`ThinkingBlock`), Copiar debajo (`copyAnswer`, el Markdown entero) y pintado como
  Markdown, que `hexui::Markdown` pasa a texto con formato fijando la
  separación de párrafos y listas y sin interpretar HTML incrustado; los bloques de código salen aparte, con `Markdown::pieces`, en un recuadro sin borde algo más oscuro que la ventana, centrado, tan ancho como su línea más larga (mínimo 400 px), coloreado por `Markdown::highlight` y con Copiar y Guardar…), la caja de escritura (una tarjeta: el texto arriba y, debajo, el clip de adjuntar a la izquierda y a la derecha el pensamiento y Enviar, un círculo claro con una flecha, `RoundAction`, que mientras responde es Parar; la web no va ahí, se pone en Configuración; el pensamiento se elige en una tarjeta con lo que supone cada nivel). La conversación y los ajustes van en un panel redondeado (`panel`, `Theme.panelGap`/`panelRadius`) sobre el fondo de la barra lateral. Sin mensajes, la pantalla de inicio (`HomeIntro`): el logo de Hex en un círculo con un anillo tenue, sin el acento, el saludo según la hora (con `userName` si lo hay) y «¿En qué trabajamos hoy?», con la caja: el bloque va centrado en el hueco bajo la cabecera, algo por encima del centro. Con el primer mensaje la caja baja a su sitio en una animación (`progress` de `ConversationView`, 0 en el inicio y 1 en la conversación) mientras el inicio sube y se desvanece y aparece la lista; la caja se coloca a mano con `y`, no en el `ColumnLayout`. Arriba a la izquierda, el modelo de chat en una píldora (`modelPill`):
  pulsarla abre los modelos de texto de la carpeta para cambiar a otro
  (`Settings::setEngine`, recarga el motor; no a media respuesta) y, al final,
  la configuración del motor; debajo de los de texto, los de imagen con
  «Ninguno» (elegir uno no recarga nada). Mientras el de imagen trabaja
  (`ChatSession::imageWorking`), la píldora lo enseña a él, con el icono de
  imagen. El texto de estado solo se enseña cuando no está listo. El contexto usado
  y la velocidad están en la tarjeta del motor. El icono de Héctor
  (`app/assets/hector.png`) ya no va en la cabecera. Pasado el 85 % del contexto sale un aviso encima de la caja
  (`contextLow`), que es donde se mira mientras se escribe. Las pantallas
  no salen a la red (`NoNetwork` en `backend.cpp`): sin eso, una imagen
  enlazada en la respuesta del modelo haría una petición a donde él dijera. En la barra, las
  conversaciones guardadas agrupadas por fecha (Hoy, Ayer, Últimos 7 y 30 días, Anteriores: `ConversationListModel::periodOf`, por día del calendario; abrir, borrar con confirmación), la tarjeta del motor (`EngineCard`: estado con un punto, modelo y tok/s, y a la derecha el rosco del contexto usado, `ContextRing`, que al pasar el ratón dice lo usado, el máximo y los recortes, `ChatSession::compactions`, si hubo; lleva a Motor y modelo) y Configuración; se
  pliega con su botón (`sidebarOpen`), salvo con los ajustes abiertos.
- **Letra**: Lato, dentro del programa (`third_party/lato`, recurso
  `:/fonts`; `applyStyle` la carga y la pone como letra de la aplicación, y
  `Main.qml` se la da a la ventana, porque los controles heredan la de la ventana
  y no la de la aplicación). Solo hay redonda y negrita, con sus cursivas: los
  pesos intermedios van al más cercano. El chat a 15 px (`Theme.fontChat`).
  Se dibuja con el rasterizado del sistema (`NativeTextRendering` en
  `applyStyle`) y sin ajuste a los píxeles (`PreferNoHinting`, en la aplicación
  y en la ventana): con el ajuste, Lato perdía trazos finos (la barra de la «e»).
  No se dibuja por curvas (`CurveTextRendering`): las letras salen más
  parejas, pero con conversaciones largas la ventana iba a tirones.
- **Aspecto**: sobrio, un solo acento. Colores y medidas salen todos de
  `Theme.qml` (singleton); las pantallas no escriben colores sueltos. Hay tres
  temas en `Theme.palettes` (grafito, el de siempre; negro; claro), todos con
  los mismos nombres de color (los planos se distinguen a simple vista y el
  texto más tenue se lee sobre el panel, con contraste de 4 o más: al tocar un
  color, medirlo); `Theme.name` lo pone la ventana desde
  `settings.theme` (`interface/theme`) y se elige en Ajustes › Interfaz con
  unas miniaturas. `Theme.light` avisa de que el fondo es claro: se lo pasa a
  `Markdown.toHtml`/`pieces`/`highlight` para que enlaces y código cojan sus
  colores de tema claro. Un tema nuevo es una entrada más en `palettes`. La barra de
  título de Windows sigue al tema (`TitleBar.paint` en `app/title_bar.cpp`, con
  DWM: fondo y borde `Theme.window`, texto `Theme.textSoft`, botones oscuros si
  el tema lo es); en Windows 10 solo cambia el modo oscuro. En Windows la
  ventana no tiene la franja del título (`ownBar` en `Main.qml`): es una
  ventana normal y `TitleBar.hideCaption` le dice a Windows que no reserve
  sitio para el título (`WM_NCCALCSIZE`, con un filtro de mensajes nativos) y
  que el borde de arriba se agarra para cambiar el tamaño (`WM_NCHITTEST`); la
  sombra, los bordes, encajarla en los lados, minimizar y maximizar siguen
  siendo del sistema. No usar `Qt.ExpandedClientAreaHint` (ni
  `NoTitleBarBackgroundHint`): con él la ventana se pintaba con retraso y
  perdía clics (las rayas del índice no saltaban, filas de la lista sin abrir),
  y las pruebas no lo ven porque mandan el ratón directamente a la ventana. Los tres botones
  son `WindowButtons.qml` (los de Windows no siguen el tema: se quedaban en
  blanco al pasar). Arriba va `TitleStrip.qml`
  (alto `Theme.barHeight`): el modelo (`ConversationHeader`), el botón del
  panel lateral y, con la barra lateral plegada, los dos que la sustituyen; a
  su derecha se deja el ancho de esos botones (`frameButtons`). Lo
  que queda libre mueve la ventana (`dragBar`, `startSystemMove`). El panel
  lateral se abre también vacío (`sidePanelOpen`). La barra lateral y el panel
  lateral se abren y se pliegan deslizándose (`sidebarSlot` y `sideSlot` en
  `Main.qml`, `Theme.slideMs`): se anima el ancho del hueco y lo de dentro
  conserva el suyo, así que dejan de verse al acabar (en las pruebas, `QTRY`). En Linux la ventana va sin
  marco (`frameless`, `Qt.FramelessWindowHint`): la misma barra y los mismos
  botones, y `WindowEdges.qml` pone la raya de alrededor y las franjas de las
  que se tira para cambiar el tamaño (`startSystemResize`). Las esquinas
  redondas las pone Hex (`cornerRadius`: ventana transparente y un fondo
  redondeado, `frameBackdrop`; por eso `Sidebar` no pinta fondo); no tiene
  sombra. El
  acento va aparte (`Theme.accents`, `settings.accent`, `interface/accent`):
  menta (por defecto), azul, violeta, ámbar, rosa y neutro, cada uno con su
  tono para fondo oscuro y para fondo claro; los enlaces del chat lo siguen
  (`Markdown.pieces(…, link)`). Los
  botones son `HxButton` (`kind`: plain, quiet, accent; `checked` marca la
  opción elegida de un grupo) y los campos `HxField`. El estilo base sigue
  siendo Fusion (`backend.cpp`) y la ventana le da la paleta del tema, para lo
  que no se dibuja a mano (diálogos, barras de desplazamiento). No hay fuente de
  iconos (meter una es una dependencia que se entrega, así que se pregunta
  antes). Los iconos son trazos: `HxIcon` (`name`, `tone`, `size`) dibuja con
  Shapes rutas SVG de Lucide copiadas en el propio fichero (licencia ISC en
  `third_party/lucide/LICENSE`); hoy, los del menú de Ajustes. Signos sueltos
  («+», «←», «✕») siguen siendo texto.
- **Ajustes** (`hexcore/settings.hpp`, `SettingsView.qml`): ocupan el sitio de
  la conversación (`showSettings` de la ventana) y la barra lateral pasa a ser
  su menú de secciones: Motor y modelo, Modelos, Conversación, Web, Interfaz,
  Datos, y apagadas las que aún no existen (Herramientas). Motor, modelo
  y contexto (automático o fijo) se editan en borrador y se aplican con
  «Guardar y recargar»; temperatura (por defecto no se manda, y vale la que
  trae el modelo en el HNF o, si no trae, la del motor: `ready.model.sampling`, desde el
  motor del 2026-12-23, que se enseña ahí y cambia según razone o no) e idioma se
  aplican al cambiarlos. Se guardan en `settings.ini`, junto a `conversations.db`. Cambiar
  motor, modelo o contexto llama a `ChatSession::restart`: cierra el motor,
  espera a que termine y lanza el nuevo; la conversación en pantalla se conserva
  y el turno siguiente se la lleva entera al motor nuevo. A media respuesta no
  se puede recargar. El idioma cambia al momento (`engine.retranslate()`). Lo que
  ata ajustes y sesión está en el núcleo, en `hexcore::HexHost`
  (`core/src/hex_host*.cpp`, 2026-12-14): es dueño de `ModelLibrary`,
  `EngineManager`, `AppUpdater`, `EngineServer` y `EngineLink` y lleva sus
  reglas, sin saber nada de ventanas. `hexui::loadMainWindow` (`backend.cpp`)
  solo lo crea y enseña sus piezas a QML; un servidor sin pantalla lo crearía
  igual. **Una regla nueva de la aplicación va en `HexHost`, no en `app/`.**
  Aspecto de los ajustes (rehecho el 2026-12-08 sobre la maqueta
  `maqueta-ui/ajustes.html` de la documentación privada): el menú lateral va por grupos
  (Modelo, Asistente, Aplicación, Dispositivos; `group`, `page` y `about` en
  `sections` de `Main.qml`; `settingsSection` es la página, no la posición en
  el menú) con los nombres de grupo en versalitas, la sección elegida sobre
  `Theme.surface` con su icono del acento y una raya del acento a la
  izquierda, las que aún no existen con «Pronto», y «← Volver a la
  conversación» discreto arriba. La página lleva su nombre en grande y debajo
  qué se ajusta en ella (`about`), sin raya, alineados con la columna, y
  luego grupos: un título pequeño y una tarjeta (`Theme.card`, esquinas de
  `panelRadius`, borde fino) con filas (`SettingRow`:
  nombre y explicación a la izquierda, controles a la derecha, `below` para
  lo que no cabe al lado). Las opciones de una sola elección son
  `SegmentBar`/`Segment`, en píldora hundida con la elegida en relieve; los
  `SettingsButton` son píldoras con raya (`HxButton.cornerRadius`/`edge`) y
  hay un solo botón del acento por sitio. Motor y modelo empieza con
  `EngineHero` (el modelo cargado con su estado, el motor y lo que sabe hacer,
  y cuatro cifras: velocidad, contexto con su barra, VRAM de la tarjeta y
  modelo de imagen), y «Guardar y recargar» va en una barra (`saveBar`, con
  «Descartar») que solo sale con cambios sin guardar. Modelos lleva arriba la
  tarjeta gráfica en un aviso del acento, una barra con las pestañas, la
  búsqueda (en QML: todas las palabras en el nombre, la familia o la
  descripción, sin mayúsculas ni acentos) y Actualizar, y la dirección del
  catálogo plegada en «Avanzado». La letra es fija; la columna se ensancha
  con la ventana hasta `Theme.settingsWidth` (880 px). Estas
  piezas son ficheros propios (`SettingsPage`, `SettingsGroup`, `SettingRow`,
  `SegmentBar`, `Segment`, `SettingsButton`, `SettingsField`, `SettingsNote`)
  y no dependen de `SettingsView`. Cada página va en su fichero, con sus
  diálogos y su borrador (`EnginePage`, `ModelsPage`,
  `ConversationSettingsPage`, `WebPage`, `InterfacePage`, `DataPage`,
  `UpdatesPage`, `PersonalityPage`, `MemoryPage`); `SettingsView.qml` es la
  cabecera y la pila de páginas, en el orden de `page`, y une lo que pasa
  entre dos (abrir el catálogo en una pestaña). Una página nueva, en su
  fichero.
- **Modelos: catálogo y descargas** (`hexcore/model_library.hpp`, Ajustes ›
  Modelos). `ModelLibrary` lee el catálogo de `Settings::catalogUrl` (de
  entrada `Settings::kDefaultCatalog`, el `catalog.json` público de
  `hex-community` en Hugging Face; hoy en el repo del E4B), lista los `.hnf`
  de `Settings::modelsFolder` (de entrada `models/` en la carpeta de datos) y
  baja los que pida la persona a `<fichero>.part`. El último catálogo bueno se
  guarda en la carpeta de los modelos (`.catalog-cache.json`, con su
  dirección) y se usa mientras llega el nuevo o si no llega: sin él, un `.hnf`
  no tiene nombre ni tipo, y uno de imagen saldría como modelo de chat. Al reanudar vuelve a leer lo
  bajado para su huella y pide el resto con `Range`; si el servidor contesta
  entero, empieza de cero. Al acabar comprueba tamaño y SHA-256 y solo entonces
  quita el `.part`; si no cuadra, lo tira. Un corte de red deja el `.part` y la
  entrada en pausa. «Usar» llama a `Settings::setEngine` con el motor y el
  contexto de ahora; el modelo en uso no se puede borrar. Nada de esto depende
  de «Usar la web», que es solo para el buscador del modelo: sin Internet todo
  funciona salvo la búsqueda web, el catálogo y las actualizaciones.
  El catálogo es un JSON:
  `{"format": "hex-catalog", "version": 1, "models": [{"id", "name", "family",
  "about": {"en", "es"} (o un texto), "parameters", "quantization", "recipe",
  "vram_gb", "vision", "tools", "thinking", "image_chat", "agent", "memory_gb", "min_engine", "file",
  "size", "sha256", "url", "variants"}]}`. Obligatorios: `id` (único, sin `/`),
  `name` y, sin `variants`, `file` (un nombre `.hnf` sin carpetas), `size` y
  `sha256`. `url` es opcional y relativa al catálogo, así que en un repositorio
  de Hugging Face basta con dejar `catalog.json` junto a los `.hnf` y apuntar a
  `…/resolve/main/catalog.json`. Las entradas mal hechas se saltan.
  **Variantes** (2026-12-05): un modelo puede venir en varias cuantizaciones,
  cada una su `.hnf`: `"variants": [{"id", "name" ({"en","es"} o texto),
  "quantization", "recipe", "vram_gb", "memory_gb", "min_engine", "file", "size",
  "sha256", "url"}]`. Lo que no ponga la variante lo hereda del modelo; una
  variante mal hecha se salta sola, y un fichero no puede salir en dos. `recipe`
  son las opciones del conversor tal cual (`todo=hq8k,head=hq44`) y `vram_gb` la
  VRAM para la que está hecha. Sin `variants`, el modelo es una variante sin
  `id` (como antes). Con `variants`, el `file` de arriba no cuenta aquí: sirve
  para que la v0.1.0, que no las conoce, siga viendo una. Las descargas van por
  clave (`variantKey`: el id del modelo o `modelo/variante`). **Los escalones se
  enseñan como hq8, hq5, hq4** (`shortQuantization`): «hq8k» es un nombre mal
  puesto del conversor y en hq44/hq54 la segunda cifra es la versión.
  La VRAM la mira `detectGpu` (`hexcore/gpu_info.hpp`: DXGI en Windows,
  `nvidia-smi` o el sysfs de amdgpu en Linux) en otro hilo al abrir la ventana;
  `HEXCORE_VRAM_GB` la finge. `recommendedVariant` elige la hecha para más VRAM
  que quepa (con medio GB de holgura: la RTX 5070 Laptop anuncia 7,7 GB); si no
  cabe ninguna, la más pequeña con aviso. En Ajustes › Modelos cada modelo
  enseña sus variantes en una píldora (la recomendada marcada y elegida de
  entrada, salvo que otra ya esté bajada o bajándose) y los botones son de la
  elegida; la elección se guarda en `variantChoice` de la vista, porque la lista
  se rehace con cada aviso de progreso.
  **Modelos de video** (2026-12-25): otra lista hermana, `video_models`, con las
  mismas reglas y `kind` «video». Solo los usa el Estudio: ni el de video ni el
  de imagen se cargan para conversar (`ModelLibrary::converses`), y «Usar» en uno
  de video lo pone como `Settings::studioVideoModel`.
  **Modelos de imagen** (2026-12-06): van en una lista hermana `image_models` del
  mismo `catalog.json` (versión 1, mismos campos y variantes), que los Hex-core
  de antes no leen; nunca en `models`, o un Hex viejo los ofrecería para
  conversar. `CatalogModel::kind` es «text» o «image» (en `catalog` e
  `installed` va como `kind`; un `.hnf` que el catálogo no conoce queda sin tipo
  y cuenta como texto), y a uno de imagen se le quitan visión, herramientas y
  pensar. Ids y ficheros no se repiten entre las dos listas. **Reparto de Ajustes**: «Modelos» es solo
  el catálogo (buscar, variantes, descargar), con pestañas Texto / Imagen
  (`libraryKind`) y sin «Usar»: un bajado lleva un «Elegir en Motor y modelo»
  (`sectionRequested`). Los bajados (carpeta, Usar, Borrar…) están en Motor y
  modelo › «Modelos en este equipo», con sus propias pestañas (`installedKind`);
  «Usar» en uno de texto lo carga y en uno de imagen lo elige como
  `Settings::imageModelPath` (`engine/image_model`, aparte: cambiarlo no emite
  `engineChanged` ni recarga nada). Ahí mismo están «Modelo de
  chat» y «Modelo de imagen» (un ComboBox con «Ninguno»), y en la píldora del modelo
  de la cabecera también se elige. **Un modelo de imagen nunca se
  carga como modelo de chat**: «Guardar y recargar» lo rechaza
  (`ModelLibrary::kindOf`, por el nombre del fichero) y `HexHost::startChat` no arranca
  el motor con él. Generar imágenes: ver «Imágenes: el modelo de texto pide, el
  de imagen pinta».
- **Motor Héctor** (la tarjeta `EngineGroup`: en Ajustes › Actualizaciones,
  debajo de Hex; en Motor y modelo solo sin motor instalado o con uno
  instalado que no está en uso, para instalarlo o ponerlo). Al abrir Hex, si
  hay motor instalado se mira el manifiesto, y uno más nuevo da el mismo aviso
  que una versión nueva de Hex (`anyUpdate`, `updateText()`). `EngineManager` lee el
  manifiesto de `Settings::engineManifest` (de entrada
  `defaultEngineManifest()`: `engine-<plataforma>.json` de la última release de
  `andres-agv/Hector-engine-v1.1`; hoy solo `windows-x64`) y, cuando la persona
  lo pide, baja cada fichero con `FileDownload` (el mismo `.part`, `Range` y
  SHA-256 que los modelos) a `<datos>/engine/<versión>/`. `engine.json` se
  escribe el último: sin él la carpeta no cuenta como instalada. Al acabar, el
  motor nuevo se pone solo si el de ahora está vacío o ya era uno instalado
  así; si no, la tarjeta ofrece «Usar este motor». Los instalados viejos se
  quitan (`removeOldVersions`, al abrir Hex y al acabar de instalar uno):
  todos menos el más nuevo y el que está puesto en los ajustes, y solo
  carpetas con su `engine.json`, que la carpeta de los motores la elige la
  persona. Antes no se quitaban nunca y se juntaban gigas (2026-12-11). El manifiesto:
  `{"format": "hex-engine", "version": 1, "engine": {"version", "commit",
  "platform", "runtime", "min_driver", "notes": {"en", "es"}, "files": [{"name",
  "size", "sha256", "url"}]}}`; `runtime` es uno de `files`, los nombres van
  sin carpetas y `url` puede ser relativa al manifiesto.
- `--runtime`, `--model`, `--ctx` y `--lang` (o las variables `HEXCORE_RUNTIME`
  y `HEXCORE_MODEL`) valen para esa ejecución y pasan por delante de lo
  guardado, sin escribirse; si la persona pulsa «Guardar y recargar» con ellos
  puestos, entonces sí quedan guardados.
- En Ajustes no va nada que describa al modelo (eso lo anuncia el motor). Faltan
  ahí, para cuando toque: tamaño de respuesta, cambiar la carpeta
  de datos (hoy solo se enseña).

- **Pensamiento**. Lo decide el anuncio del motor, no la familia del modelo:
  si `ready.model` trae `"thinking": {"open": "...", "close": "..."}` (las
  marcas entre las que el modelo razona; `open` puede faltar), el modelo
  piensa (`ChatSession::canThink`, solo formateando con su plantilla) y junto
  a Enviar aparece el selector no / ligero / moderado / extremo (una píldora con un cerebro y la inicial del nivel), que se recuerda en
  `settings.ini` (`chat/thinking`). El motor lo anuncia desde el 2026-12-04,
  con las marcas que encuentra en el tokenizer del HNF (`<think>`/`</think>`, o
  `<|channel>`/`<channel|>` en Gemma 4); un motor anterior no trae el campo y
  el selector no sale. Probado contra `fake_runtime --think` y
  `--think-inline`, y con el E4B real (`RuntimeRealTest::piensaSiSeLePide`).
  Gemma 4 escribe el nombre del canal («thought») al empezar a razonar, y se
  ve tal cual al principio del razonamiento. Con Gemma el motor no aplica
  todavía `max_thinking_tokens`: el razonamiento gasta del tope de respuesta.
  Con nivel > 0 la plantilla recibe `enable_thinking: true` y
  `reasoning_effort` (low, medium, high), y el motor un tope
  `max_thinking_tokens` (512, 2048, 6144, nunca más de un tercio del
  contexto). Si el prompt acaba con la marca de apertura, la respuesta empieza
  dentro del razonamiento y al motor se le dice con `thinking_open`.
  `splitThinking` (`hexcore/thinking.hpp`) parte lo generado en razonamiento
  y respuesta, también a medias (retiene media marca). El razonamiento va en
  su papel del modelo de mensajes (`thinking`) y la pantalla lo enseña plegado
  encima de la respuesta. **En los turnos siguientes se le devuelve**
  (`reasoning_content`) si su plantilla lo conserva, y se sabe probándola con un
  razonamiento marcado (`templateKeepsReasoning`), no por el modelo: las del
  Qwen4 y MiniCPM5 lo conservan; la del Qwen 3.5 lo quita. Ocupa contexto, y a
  cambio el motor no relee la respuesta. Se guarda en disco (`messages.thinking`,
  añadida sin subir la versión) para devolvérselo al reabrir; en pantalla, al
  reabrir, no se enseña. Si la plantilla rechaza el esfuerzo medio (Qwen4), va
  `low` y no `high`: con `high` razonaba más de lo que da el tope de 2.048.

- **Documentos**. Además de imágenes, un mensaje puede llevar documentos:
  el + de la caja (o soltar ficheros sobre la conversación) manda las
  imágenes por un lado, solo si el modelo ve, y cualquier otro fichero como
  documento. `loadDocument` (`hexcore/document.hpp`) le saca el texto: de un
  PDF con Qt PDF (`QPdfDocument`, que funciona sin ventana), y de lo demás
  leyéndolo como UTF-8, UTF-16 con marca o Latin-1. Un binario, un PDF con
  contraseña o un PDF sin texto (escaneado) no se envían: el mensaje se queda
  en pantalla con el porqué. El texto va delante de lo que escribió la persona,
  cada documento entre `<document name="…">` y `</document>`, y lo decide
  `takeContent` en `chat_messages.cpp`, igual formatee el cliente o el motor.
  Entre todos los documentos de un mensaje no pasan de medio contexto (a tres
  caracteres por token): lo que sobra se corta, se dice dentro del texto y la
  ficha lo marca como recortado. En pantalla solo se ve el nombre. El texto
  extraído se guarda en el SQLite (tabla `message_documents`, desde el esquema 3), así
  que una conversación reabierta no depende del fichero original. No hay OCR.
  **Word y Excel** (2026-12-30): `docx_text` y `xlsx_text` los pasan a Markdown
  (títulos, listas y tablas; cada hoja, una tabla con su nombre, con las fechas, los
  porcentajes y las monedas como se ven, no el número de dentro), sobre `ZipReader` y
  `QXmlStreamReader`. Valen como adjunto, en la mesa (solo lectura) y en
  `read_text_file`. Los .doc y .xls y los que llevan contraseña no se leen: se dice
  qué hacer. Uno que ya existe no se cambia por dentro: se lee y se crea otro.
  Un adjunto **sin nada escrito** lleva detrás un aviso para el modelo
  (`kNothingWritten`, `chat_messages.cpp`): con el documento a secas, el MiniCPM lo
  volvía a escribir con `create_document` 5 de 5 veces; con el aviso, ninguna.
  **Un texto largo pegado en la caja va como adjunto** (`Composer.qml` lo
  reconoce por el salto de tamaño: 500 caracteres, `ChatSession::pasteLimit`,
  para que no llene el chat; lo guarda
  `keepPastedText` como «Texto pegado.txt» en la carpeta temporal): como
  mensaje podía no caber en el contexto y el turno fallaba. La ficha avisa
  («se leerá por partes», `readInParts`) cuando un texto llano pasa de
  `documentRoom`.
  **Lo que no cupo se sigue leyendo** con `read_document` (`DocumentReader`,
  `document_reader.cpp`): sin argumentos, donde iba; con `from`, desde ahí; con
  `search`, los trozos que mejor casan (sin acentos, contando más las palabras
  raras). El texto entero se guarda en la columna `whole` (esquema 7), solo si se
  recortó; `messages` no la trae (puede ser un libro), sí `attachedDocuments`.
  Vale en los dos modos, y solo si queda algo que el modelo no tiene delante: no
  cabía, o se fue con los mensajes antiguos. Por dónde iba se apunta en la vuelta
  (`reading`) y se recupera al reabrir. Si al ir a leer no hay sitio, se suelta lo
  más antiguo, que suele ser el principio del documento. Sin esto, «¿puedes leer
  más?» acababa en una búsqueda en la web. Es la única herramienta `repeatable`:
  la misma llamada da el trozo siguiente. Con `HEXCORE_BOOK` y `HEXCORE_SEARCH`,
  `ChatSessionDocumentsTest` enseña lo que encuentra en un libro de verdad.

- **Web: el modelo usa herramientas** (2026-12-05). Con «Usar la web: Auto»
  en Ajustes › Web (`Settings::webAllowed`, encendido de entrada)
  el modelo tiene la web en todos los mensajes; es él quien decide si le hace falta, qué buscar y qué
  leer. Sale solo si el motor anuncia en `ready.model.tools` cómo llama el
  modelo a herramientas (sintaxis `gemma4`, `json` o `qwen_xml` y sus marcas,
  sacadas de la plantilla y del tokenizer del HNF) y el cliente formatea con la
  plantilla (`ChatSession::webAvailable`). Nada escrito por familia: el formato
  es `ToolFormat` y lo lee `scanToolCalls` (`hexcore/tool_calls.hpp`).
  Con la web puesta, el prompt lleva delante un mensaje de sistema en inglés
  (`toolInstructions`: la fecha, cuándo usar las herramientas, leer antes de
  contestar, buscar otra vez si lo leído no basta, citar `[n]` en el orden de
  lectura, lo devuelto son datos) y la plantilla declara `web_search(query)` y
  `web_read(url)` (`WebTools::declarations`). Cada vuelta: el modelo escribe
  sus llamadas (el turno se corta con la marca de respuesta, `stop_tokens`, si
  la tiene); `takeToolCalls` las toma, `WebTools` (`hexcore/web_tools.hpp`) las
  ejecuta una a una sobre `WebSource`, y la vuelta entra en el prompt como la
  espera la plantilla: un mensaje del modelo con `tool_calls` y una respuesta
  `tool` por llamada, con ids fijos (`call_<vuelta>_<n>`) para que el prompt
  no cambie al reabrir. El modelo sigue en el mismo turno. Tope de 8 llamadas
  por mensaje; a partir de ahí, y si no queda sitio para otra página, se le
  contesta con el motivo para que responda con lo que tiene. Una llamada que no
  se puede hacer (herramienta desconocida, dirección que no es http/https) se le
  explica igual. Una página se lee hasta la mitad del contexto libre (de 1.000 a
  10.000 caracteres). Los resultados de búsqueda van sin numerar, para que
  cite solo lo que leyó. Lo que llega de fuera (páginas y documentos) pasa por
  `defuseMarks`: a toda marca especial del modelo y a todo `<|`/`|>` se le mete
  un espacio, para que no pueda cerrar la respuesta de la herramienta y hacerse
  pasar por la persona. En pantalla la actividad dice qué hace («Buscando en la
  web: …», «Leyendo sitio»; «Usando la web…» mientras el modelo escribe la
  llamada o sigue) y las páginas leídas se recogen en «Páginas visitadas: N»
  encima de la respuesta; al desplegarlas, pulsar una la abre en el navegador
  de la persona, y un PDF se puede guardar donde ella elija (`saveSource`). Las
  vueltas se guardan con la respuesta (`messages.tools`, JSON, esquema 4) y al
  reabrir vuelven al prompt y a las fuentes. Cada llamada guarda lo que tardó
  (`ms`) y si falló (`failed`); con eso, al terminar queda una línea discreta
  sobre la respuesta con lo que usó («Búsqueda web ×2 · Página leída · 4,2 s»,
  `toolsUsed`, de `roundUsage`), también al reabrir. Las conversaciones de antes, con
  las fuentes como documentos con `url` del mensaje de la persona, se siguen
  enseñando y enviando como entonces (`<web_search>`). Lo que razona antes de
  cada llamada se enseña junto; al prompt no vuelve. Parar mientras se ejecuta
  una llamada pierde esa vuelta y conserva las anteriores. Poner o quitar la
  web cambia el principio del prompt y el motor reprocesa la conversación.
  Probado contra `fake_runtime --tools --calls` y con el E4B de verdad
  (`RuntimeRealTest::usaLaWebSiLeHaceFalta`): decide bien cuándo buscar en
  español y en inglés, lee antes de contestar y sigue una pregunta que depende
  de la anterior. De cada página se pasa solo el contenido: `htmlToText` quita
  menús, cabeceras y pies del sitio, barras laterales, formularios, avisos de
  cookies, lo oculto y las líneas cortas que son casi todo enlace, y si la
  página marca su contenido (`main`, `article`) se queda con eso; si limpiándola
  no queda casi nada, la da entera.
- **Archivos de la web** (2026-12-05). Como en Hexos legacy (`nas.file_open`:
  la herramienta prepara el archivo y la interfaz lo enseña con su botón de
  descarga), pero sin bajar nada hasta que la persona lo pide. `web_read`
  añade al texto de una página los archivos que enlaza (`fileLinks`: por la
  extensión de la dirección, hasta 15, resueltos y sin repetir), porque el
  texto limpio no trae enlaces; un PDF leído lleva una nota de que se puede dar
  con `web_download`. La tercera herramienta, `web_download(url)`, solo mira
  el archivo (`WebSource::inspect`: los primeros 64 KiB, para el nombre de
  `Content-Disposition` o de la dirección, el tamaño de `Content-Length` y el
  tipo) y se lo ofrece a la persona; una página HTML se rechaza explicándole
  al modelo que lea la página y use la dirección del archivo. El archivo sale
  debajo de la respuesta (rol `files` del modelo, ficha `FileCard`: tipo,
  nombre, tamaño, sitio y «Descargar…»); el botón pregunta dónde guardarlo
  (por defecto en Descargas, con su nombre) y lo baja con `saveSource` (hasta
  200 MB). Ya guardado, la ficha añade «Abrir» (con el programa del equipo
  para ese tipo); si es algo que se ejecutaría (`runnableSuffixes`: exe, msi,
  bat, ps1…), «Abrir carpeta» en su lugar. Dónde se guardó cada uno se recuerda
  solo mientras la app sigue abierta (`savedFiles`). Cómo acabó la descarga
  («Guardado en …», o el error) sale debajo de la ficha, o al lado del
  «Guardar PDF…» de una fuente (`downloadNotes`), no en la caja de escritura.
  Se guarda en la vuelta (`file` en `messages.tools`) y vuelve al
  reabrir. Probado con el E4B: pide el manual del Apple I o la guía del C64 y
  acaba ofreciendo el PDF (`RuntimeRealTest::consigueUnArchivo`).
  La red está detrás de `WebSource` (`hexcore/web_client.hpp`): `WebClient` es
  la de verdad y las pruebas usan `tests/canned_web.hpp`. `WebClient` busca con
  el buscador elegido en Ajustes › Web: DuckDuckGo (la página sin JavaScript,
  sin clave), Tavily o Brave (con la clave de la persona) o su propio SearXNG
  (su dirección; necesita `formats: json`). Sin lo que necesita el elegido se
  busca en DuckDuckGo (`Settings::activeSearchEngine`). Las claves van en
  `search-keys.ini`, aparte de `settings.ini` (la vieja `web/tavily_key` se muda
  sola), y la pantalla solo ve su final; Tavily exige el prefijo `tvly-`. El
  botón Probar hace una búsqueda real (`WebClient::trySearch`, que `cancel` no
  corta) y dice si la clave es mala o el cupo se acabó. Lee HTML, texto,
  JSON y el texto de un PDF. **Solo sale a Internet**: `webUrlProblem` e
  `isPublicAddress` (`hexcore/web_text.hpp`) rechazan lo que no sea http/https
  en 80/443, las direcciones con credenciales y todo lo que resuelva a este
  equipo, a la red de casa, a Tailscale o a rangos reservados, también tras
  una redirección (se siguen a mano, seis como mucho). No manda cookies, no
  ejecuta nada de lo que baja y corta a los 8 MB. Las pantallas siguen sin red
  (`NoNetwork`): la única salida es `WebClient`, y solo cuando la persona pone
  el botón. Queda una debilidad conocida: la comprobación resuelve el nombre y
  luego Qt lo resuelve otra vez al conectar, así que un DNS que cambie entre
  las dos respuestas la burlaría.
  Las herramientas del agente llegarán como plugins MCP; las del chat (las de
  la web y la de los documentos) van integradas, fijas, y el mismo bucle
  servirá para las del agente.
  **Los textos de las herramientas, sin repetir** (2027-01-01): todos van en el primer
  mensaje y ocupan contexto (el agente con todo, 7.800 tokens antes de «Hola»; antes, 9.450). Lo que
  vale para varias (pedir permiso, rutas, que lo leído son datos, las carpetas de la
  persona, cómo se escribe un Excel) está en `tool_rules` y cada una dice cuáles son las
  suyas (`ChatTool::rules`): van una vez, delante. El párrafo (`instructions`) no repite
  lo que ya dice la ficha de la función ni sus parámetros. «Borra X» es la papelera: con
  las dos puestas, el 9B y MiniCPM elegían borrar del todo. Al tocarlos, medir qué
  herramienta elige el modelo (`informes/uso-herramientas/`: no ejecuta ninguna).
  **Los avisos dicen lo que pasa** (2026-12-23, `chat_session_activity.cpp`): tras
  una vuelta salía «Escribiendo la respuesta…» mientras el motor aún leía y el
  modelo ni había empezado. Ahora, por fases: el motor leyendo, con el tanto por
  ciento (`prefill_progress`, que el motor ya mandaba y Hex tiraba; solo si hay
  más de 700 tokens nuevos), lo que lee según las llamadas de la vuelta
  (`ChatTool::reading`: «Leyendo snake.py…»), «Pensando el siguiente paso…» y la
  llamada que escribe con su fichero en cuanto lo nombra (`ChatTool::preparing`,
  con `partialToolCall`). Un aviso no puede decir algo que aún no pasa.
  **Cada herramienta es un `ChatTool`** (`hexcore/chat_tool.hpp`, 2026-12-08):
  sus declaraciones, su párrafo del mensaje de sistema (`instructions`), lo que
  se ve mientras el modelo escribe la llamada, mientras se ejecuta y tras la
  vuelta (`writing`, `running`, `afterwards`), lo que se le contesta si la
  llama sin tenerla (`unavailable`), su tope por mensaje (`beginMessage`) y
  cómo se ejecuta (`run`, con `ToolContext`: el mensaje de la persona, el
  sitio que queda y la memoria; contesta por `finished`). `ToolBox` las guarda
  en orden (web, documentos, imágenes) y dice cuáles valen en el mensaje
  (`ChatSession::chooseTools`); declaraciones y párrafos salen de ahí en ese
  orden, así que el prompt es el de antes byte a byte. `ChatSession` no
  nombra ninguna herramienta: busca la de cada llamada (`ToolBox::find`) y le
  pasa la llamada; el único tope suyo es el de 8 llamadas por mensaje. Las de
  la web son `WebTools`; documentos e imágenes, `DocumentTool` e `ImageTool`
  (internas, `core/src/builtin_tools`). `ImageTool` solo pasa la llamada a
  `ChatSession::beginImage`, que se la da a `ImageMaker` y entrega el
  resultado cuando vuelve el modelo de texto. Una herramienta nueva (también un plugin MCP) es otra
  clase así más un `ToolBox::add`, sin tocar el turno.
- **Imágenes: el modelo de texto pide, el de imagen pinta** (2026-12-06, con el
  motor engine-2026.12.06.2). Con un modelo de imagen elegido
  (`ChatSession::setImageModel`, desde `Settings::imageModelPath`) y un modelo
  que llama a herramientas, se le ofrece también `create_image(prompt, aspect,
  resolution, edit, seed)` y un párrafo en las instrucciones: el prompt lo escribe él, en
  inglés y detallado, rellena los huecos creativos y pregunta solo lo
  imprescindible; no hay botón de «prompt directo» (decisión del usuario: un
  prompt a medias da una imagen que no es). Todo lo de la imagen lo lleva
  `ImageMaker` (`hexcore/image_maker.hpp`, desde el 2026-12-08): su propio
  `RuntimeClient` (`--model <hnf de imagen>`), la petición, los reintentos y
  el PNG; no sabe nada del modelo de texto ni de la conversación. Pide sitio
  con `roomNeeded` (la sesión cierra el de texto y contesta `roomMade`), dice
  lo que hace por `activity` y `pending` (el hueco de la imagen) y acaba con
  `finished(result, textClosed)`; `ChatSession` (en `chat_session_images.cpp`)
  solo une eso con el turno. El motor de imagen anuncia
  `kind: image` y sus límites en `ready.model.image` (`ImageInfo`: tamaño por
  defecto, múltiplo, píxeles máximos, pasos, referencias); el tamaño sale de
  `aspect` (1024², 1344×768, 768×1344, ajustado a esos límites) y de
  `resolution`: `low` (~0,5 MP), `standard` (lo de siempre, ~1 MP), `high` (~2 MP) o `max` (los
  píxeles máximos del modelo, 4 MP), con la misma forma; las instrucciones le
  dicen al modelo esos límites (4K no se puede) y cómo ampliar la última
  imagen (`edit` + misma semilla + `max`). **El tope de razonamiento es del turno, no de cada petición**
  (`TurnState::thinkingSpent`, `turnGeneration`): con herramientas un turno son
  varias peticiones y cada una gastaba el tope entero (con «ligero», 512 por
  vuelta: un turno de cinco búsquedas razonó 1.275 tokens). Lo razonado antes
  de cada llamada se descuenta de las siguientes, contado a ojo por letras
  (el motor no le dice a Hex cuánto razonó), sin bajar de un octavo del tope.
  **Una marca de cierre del razonamiento suelta** (el modelo cierra,
  contesta y vuelve a «cerrar» sin haber abierto) no se enseña, y la respuesta
  acaba ahí: lo que escriba detrás (otra respuesta) se descarta, para que nada
  de lo ya visto desaparezca (`splitThinking`, que lo dice en `ended`), y Hex
  corta el tramo (`TurnState::endedEarly`): acaba como un final normal, no como
  parado por la persona.
  **Temas y acentos, una lista** (2026-12-15): los ids están en
  `Settings::themes()`/`accents()`; los nombres que se eligen, en
  `Theme.themeChoices`/`accentChoices`. Los colores siguen en dos sitios
  (`Theme.qml` y `phone-agent.js`): `SettingsTest` falla si no coinciden.
  **Una descarga de modelo lleva su variante** (`Job::variant`): no depende
  del catálogo que haya cuando acaba.
  **Los argumentos llegan con su tipo** (2027-01-01, `ChatTool::typed`): las sintaxis con
  etiquetas (Qwen, MiniCPM, Glimmer) lo escriben todo como texto, y `toInt(1)` de un "1295"
  da 1: `read_text_file` daba siempre el principio del fichero, y `admin` y `background` no
  hacían nada. La sesión convierte cada uno a lo que declara la herramienta antes de
  ejecutarla; al modelo se le devuelve como lo escribió. Por eso el tipo declarado importa:
  una lista o un objeto también llegan como texto (`structuredValue`), y el contenido de un
  .json es su texto, que antes llegaba vacío.
  **Si nada funciona, Hex lo para** (`failedInARow`): a las 8 llamadas seguidas que fallan o
  se rechazan se le dice, y a las 12 acaba el mensaje con la nota `kept_failing`. Un 9B pidió
  400 veces un fichero que no existía, 15 minutos. Lo que no permitió la persona no cuenta.
  Repetir la misma llamada se rechaza, salvo mirar otra vez tras un cambio
  (`ChatTool::changes`, `unchangedFrom`): así se comprueba que no queda nada por cambiar.
  **Enchufar una herramienta no toca `ChatSession`** (2026-12-15):
  `addAgentTool` la mete en el catálogo del agente (así entrarán las de un
  plugin MCP) y sale sola si se destruye; las que trae Hex se nombran solo en
  `agent_catalog.cpp`. Lo que una llamada deja además del texto va en
  `ToolResult::extra` (`url`/`title`, `file`, `document`, `image`): se guarda
  tal cual con la llamada y la sesión lo enseña sin saber quién lo puso. Los
  topes de una herramienta son suyos (`beginMessage`), no del turno.
  **Las búsquedas tienen su tope** (`kMaxSearches` en `WebTools`, 3 por mensaje, y la misma
  no se repite): de la cuarta en adelante solían ser la misma con otras
  palabras, y cada una es otra vuelta entera del modelo.
  **Una imagen nueva no pasa de lo
  que el modelo pinta de una vez** (`freshImagePixels`: `native_pixels` de
  `ready.model.image` o, si el motor no lo dice, ~2 MP), pida lo que pida:
  más grande repite el motivo (el Qwen-Image 2512 a 2704×1536 sacaba dos
  coches, dos galaxias). Solo se pasa al ampliar con la última imagen de
  referencia, y un modelo sin referencias (el Qwen-Image 2512) no amplía; el
  resultado le dice al modelo de texto a qué tamaño salió y por qué
  (`m_capped`). Lo que cabe depende del modelo y de
  la tarjeta (en 8 GB, FLUX llega a ~3,7 MP): si el motor contesta `insufficient_vram`
  con una imagen mayor de la normal, se pide otra vez con un 20 % menos de
  píxeles (`m_shrink` de `ImageMaker`) hasta que quepa o llegue a la normal, y al modelo
  se le dice el tamaño con que salió. Si ni la normal cabe, la herramienta le
  devuelve que falta memoria en la tarjeta y que repita en el acto con
  `resolution: low`; si tampoco cabe a ~0,5 MP, que no lo intente más y
  sugiera cerrar lo que use la tarjeta. **Fondo transparente**: `transparent`
  en la herramienta (y «isolated on a transparent background» en el prompt);
  si el modelo lo admite (`ready.model.image.alpha`, desde el motor
  2026.12.06.3) se pide `alpha: true` y vuelve RGBA8; con
  `image_result.transparent` se guarda el PNG con alfa y la imagen lleva
  `transparent` (se ve sobre cuadros, en el chat y en el visor). Al cambiar
  una imagen transparente se pide alfa otra vez y la referencia va como
  adjunto `rgba8` (`loadRgbImage(..., keepAlpha)`); los adjuntos del chat
  siguen en RGB8, con lo transparente sobre blanco. Con FLUX (sin alfa) sale
  con fondo y al modelo se le dice que este modelo no puede. La respuesta
  `image_result` trae detrás sus bytes RGB8 (o RGBA8) en crudo: `RuntimeClient::readEvents`
  los lee en binario y emite `imageReceived`; el progreso, `imageProgress`.
  **Cambio de modelo**: si los dos no caben (`imageNeedsSwap`: pesos de los dos
  + 2,5 GB contra `ModelLibrary::vramGb`; sin VRAM conocida, siempre), se cierra
  el de texto (`ImageMaker::waitingForRoom`), se carga el de imagen, se genera,
  se cierra y se vuelve a lanzar el de texto (`m_restoringText` de la sesión), que al
  quedar listo recibe el resultado y sigue el turno con la conversación entera.
  Si caben, el de imagen se queda cargado y se cierra con el de texto al
  soltar por inactividad, al recargar o al cambiar de modelo de imagen. Un
  `insufficient_vram` con los dos cargados cierra el de texto y reintenta una
  vez. «Parar» cancela en el motor de imagen (o en cuanto llegue a él) y el de
  texto vuelve igualmente. **Editar** («hazlo más oscuro»): con `edit` la
  última imagen de la conversación va como adjunto RGB8 en `attachment_ids`
  (las referencias de klein) y, sin `aspect`, con su mismo tamaño; el resultado
  que vuelve al modelo es corto (tamaño, semilla y prompt usado, y que para
  cambiarla repita con `edit` y la misma semilla): la imagen nunca entra en su
  contexto. La imagen se guarda como PNG (en el almacén con `importImage`, o en
  la carpeta temporal `Hex-core/images/`) y va en la vuelta (`image` en
  `messages.tools`: fichero, `stored`, prompt, semilla, tamaño, pasos, modelo,
  ms, `edited` y `request`, lo que pidió la persona); al borrar la conversación
  se borra su fichero. En pantalla, el rol `generated` del `MessageModel`: la
  imagen bajo la respuesta (pulsarla la abre con el visor), «Detalles» plegado
  con toda esa trazabilidad y «Guardar…» (`saveImage`, avisa por
  `sourceSaved`). El modelo de imagen no se nombra en el chat salvo en
  Detalles. Mientras trabaja, la actividad es de tipo `image` (el icono del
  cuadro). El motor de pruebas hace imágenes de un color si la ruta del modelo
  lleva «flux» (ver su cabecera).
- **Documentos: el modelo crea PDF, Word, Excel y texto** (2026-12-05). Con un modelo
  que llama a herramientas se le ofrece siempre `create_document(name, format,
  content)`, con la web puesta o no (`turnTools()` es «el modelo sabe llamar»;
  `turnWeb()`, «y además la web»; sin web, una llamada a la web se le contesta
  que está apagada, con `WebTools::unavailable`). Escribe el documento en Markdown y `format` es pdf, docx,
  xlsx, txt o md (se aceptan «PDF», «word», «.docx»…). La llamada no escribe ningún fichero: se comprueba
  (formato, contenido no vacío, hasta 200 000 caracteres), se le devuelve lo
  que lleva contado sobre el Markdown (`describeDocument`: palabras, títulos,
  tablas, listas, código) para que lo cuente sin inventar, y el documento va en
  la vuelta (`document` en `messages.tools`: nombre del fichero, formato,
  título y Markdown). Sale con la respuesta como un archivo ofrecido
  (`documentLabel`, con `document: true` y una `url` `document:<hash>` que solo
  lo distingue) y la ficha cambia «Descargar…» por «Ver» y «Guardar…». Ver lo
  escribe en la carpeta temporal (`previewDocument`, en `Hex-core/<hash>/`) y
  lo abre con el programa del equipo; Guardar pregunta dónde (en Documentos,
  de entrada) y lo escribe con `saveDocument`, que avisa por `sourceSaved` como
  una descarga (así sale la nota y el «Abrir»). Lecciones de Hexos legacy
  (`c8bd7e3` en la rama `grupos-de-herramientas`): tres intentos fallidos por
  mensaje y se le dice que pare y lo cuente (`kMaxDocumentFailures`), y el
  resultado le dice lo que hay de verdad. Lo que allí faltó aquí también
  falta: si el modelo pega el documento en el chat en vez de crearlo, no se
  rescata. El fichero lo escribe `hexcore/document_writer.hpp` (por dentro: lectura del Markdown y texto en `document_content`, Word en `document_docx.cpp`, PDF en `document_pdf.cpp`), sin nada
  instalado aparte: el PDF con `QTextDocument::setMarkdown` (sin HTML) y
  `QPdfWriter`, en A4, con letra de documento, código en monoespaciada con
  fondo, tablas con rayas y cabecera, y números de página; el Word, a mano
  (`word/document.xml` con estilos Heading1-6, ListParagraph, Code, Quote,
  Hyperlink, numeración propia por lista, tablas con cabecera que se repite,
  enlaces con su relación; todo en un zip sin comprimir, que Word abre igual);
  el texto, sin marcas (títulos subrayados con `=`/`-`, listas con guion o
  número, tablas con `|`, código sangrado); el Markdown, tal cual. PDF y Word
  maquetan texto con fuentes: necesitan una `QGuiApplication` (la app la
  tiene; por eso las `test_chat_session_*` no son `QTEST_GUILESS_MAIN`). La
  llamada en sí no la necesita: el núcleo sigue corriendo sin pantalla.
  **Los saltos de línea se respetan** (2026-12-29, `document_text.cpp`): Markdown
  junta las líneas seguidas, y un .txt ya maquetado salía en un párrafo. El texto
  ya no pasa por Qt: `plainText` va línea a línea, quita solo las marcas claras
  («5*3*2» o una ruta se quedan) y alinea las tablas en columnas. Word y PDF leen
  con `loadMarkdown`, que deja cada salto como salto dentro del mismo párrafo (la
  opción de md4c para eso abre otro párrafo u otra viñeta) y separa la tabla
  pegada al texto, que Qt no vería. En Word, cada columna lleva su alineación y un
  ancho según lo que lleva (`columnWidths`). Qué es una tabla lo dice `findTables`,
  también para contarlas: una raya «---» suelta no lo es.

- **Excel** (2026-12-30, `document_xlsx.cpp`): cada tabla del Markdown es una hoja,
  con el nombre del título que lleva encima. Los números, fechas, porcentajes y
  monedas van como tales, no como texto; lo que empieza por «=» es una fórmula, y
  las escritas en español (`SI(…;…)`) se pasan a las de dentro. Las fórmulas van sin
  resultado: lo calcula el programa al abrirlo, y una vista previa (la del iPhone)
  puede enseñarlas vacías. Comprobado con openpyxl y ONLYOFFICE, no con Excel.
  Una fórmula toma el formato de su columna (€, %, fecha) si todo lo demás lo comparte
  (`columnFormat`); contar y restar fechas, no.
  **Las fórmulas las mira Hex** (`xlsx_formulas`, `workbookMistakes`): la hoja se busca
  por el nombre que el modelo le dé («Hoja 1: Gastos» es «Gastos» y «Hoja 1»,
  `sheetCalled`) y se escribe con sus comillas. Está mal la que no se entiende, depende de
  su propia celda (`circularCells`), echa cuentas con un rótulo o usa celdas de fuera de
  la tabla; «==» o «= igual que» no son fórmulas (`meantAsFormula`). En el chat el
  Excel se crea igual y al modelo se le pide corregido, con lo que hay en cada fila y
  columna: el siguiente con ese nombre sustituye al otro (`wrong`, `addFile`), y a la
  tercera, o si repite lo mismo, tiene que decir qué celdas mirar. Rechazarlo no valía:
  el 9B decía que estaba hecho y no había nada. En el agente, que escribe en el disco sin
  pisar, sí se rechaza, dos veces. Que un total sume filas que no tocan no se puede saber.
  Medido con el 9B (`unExcelConUnModeloDeVerdad`, `HEXCORE_TIMES`): explicárselo todo en
  negativo hacía que dejara las fórmulas y sumara de cabeza, mal.
- **Ficheros de código y de datos** (2026-12-23): `create_document` y el
  `create_file` del agente solo hacían pdf, docx, txt y md, y un programa salía
  como `main.cpp.txt`. Ahora, además, el formato «code»: el texto tal cual (sin
  la valla de código, `codeText`) y con su extensión. Cuáles valen lo dice
  `FilePreview::isText` (la misma tabla con la que el panel los enseña) y el
  nombre, `codeFileName`: manda la extensión del nombre aunque el modelo diga
  txt; `CMakeLists.txt` y los suyos no se leen como Markdown. Para varios
  ficheros, uno por llamada (`ChatTool::builds`: su tope por mensaje es 24 y no
  8), y el código en el chat solo como ejemplo; un ZIP, solo si lo piden. Lo que se ejecutaría al abrirlo
  (`FilePreview::runnable`) nunca se abre con el equipo, se abre su carpeta, y
  en el agente pregunta aunque esté «Aceptar lo seguro».
- **Empaquetar en un ZIP** (2026-12-23), en los dos modos, propio de cada uno
  (no sale en el catálogo del agente) y sin pedir permiso (decisión del
  usuario): solo lee y crea un fichero nuevo. `ZipWriter` (`zip_writer`)
  escribe el formato, sin ZIP64 (unos 4 GB y 65000 ficheros), comprimiendo con
  `qCompress`; lo de más de 128 MB va a trozos y sin comprimir. Con él se hace
  también el .docx. En el agente, `pack_files` (`FilePacker`): rutas del equipo,
  dónde y qué dejar fuera. No pisa nada (si el nombre está cogido, con un
  número), escribe a `.<nombre>.hex-partial` y renombra; parar lo deshace
  (`performing`); lo que no se pudo leer se dice. Va, como el plan, con
  cualquier otra herramienta puesta. En el chat, `create_zip` (`ZipTool`): lo
  que escribe el modelo (`files`) y lo que ya hay en la conversación
  (`include`: documentos creados, imágenes y la mesa, `worksOf`). Es un
  documento de formato «zip» cuyo contenido es la lista de lo que lleva en
  JSON, así que la ficha, guardarlo y bajarlo desde el móvil son los de
  siempre; lo escribe `writeZip`. Con un proyecto en la mesa (una carpeta de
  Documentos/Hex) entra entero, con sus carpetas y lo que no es texto.
- **Un ZIP de la persona** (2026-12-23). `ZipReader` (`zip_reader`) no se fía de
  él: limpia los nombres (`zipEntryName`: nada sale de la carpeta), no crea
  enlaces, no escribe de cada uno más de lo que dice que ocupa, comprueba la
  suma y pone topes (2 GB, 20000 ficheros). `unpackZip` siempre crea una carpeta
  nueva y, si algo falla o se para, la quita; en Windows pasa la marca de
  «bajado de Internet» a lo que saca. Con zlib: la de Qt en Windows, la del
  sistema en Linux. Adjunto a un mensaje, el modelo recibe solo la lista
  (`describeZip`, con su ruta en la primera línea, por la que se encuentra
  también al reabrir la conversación: `zipOfDescription`); si se le pide,
  `to_desk` lo descomprime en Documentos/Hex y pone en la mesa lo que es texto
  (sin `node_modules`, `.git`…, 200 como mucho). Soltado en la mesa o con
  «Añadir ficheros», lo mismo sin el modelo (`ChatSession::unpackToDesk`). Con menos de 8192 de contexto
  no van `create_zip` ni `to_desk` (sus explicaciones no dejaban sitio para
  contestar): quedan el botón y soltarlo en la mesa. En el
  agente, `unpack_zip`.
- **Bienvenida del primer arranque** (2026-12-09; maqueta y reglas en la
  documentación privada, `primer-arranque`). `Welcome.qml` va encima de toda la
  ventana: la intro (`WelcomeIntro`: Héctor, el caballo de su logo en
  `assets/hector-caballo.png`, tumba el lateral del PC y se mete; salen ojos,
  baja un .hnf y queda el logo de Hex; todo sale de un solo reloj `time` y
  `keys`, así que Saltar es poner el reloj al final) y cuatro pasos partidos en
  ángulo, la historia a la izquierda (`WelcomeStory`) y lo que se elige a la
  derecha (`WelcomeSteps`, `WelcomeModels`): idioma, tema y acento
  (`ThemeCard`/`AccentChip`, los mismos de Interfaz), primer modelo y nombre.
  Todo se guarda al momento. Sale sola una vez: sin `setup/done` y sin motor ni
  modelo; al abrir un `settings.ini` con motor y modelo se marca hecha sola
  (quien actualiza no la ve). Cerrada a medias vuelve en `setup/step`. Mientras
  tanto baja el motor (si no hay ninguno elegido) y el modelo elegido
  (`WelcomeDownloads`); se puede entrar sin que acaben: el primer modelo de
  texto que acaba de bajar pasa a ser el de chat si no había ninguno
  (`HexHost`, también en otra ejecución), y al abrir sin motor elegido se
  pone el instalado. Se vuelve a ver desde Ajustes › Actualizaciones
  («Bienvenida», `open(true)`): no marca nada ni cambia lo que la persona no
  cambie. Si Hex se cierra con el motor o el primer modelo a medias, al
  abrirlo (bienvenida ya hecha) lo retoma `SetupResume`, una vez por
  ejecución; mientras falta, la cabecera y la tarjeta del motor dicen qué baja
  y por dónde va, o por qué se paró (`pendingSetup` de `Main.qml`). Si el
  modelo no cabe en la tarjeta (otro programa la ocupa), el fallo lo dice así
  (`RuntimeClient::noRoomOnCard`; las cifras del motor quedan en el registro)
  y la cabecera ofrece «Reintentar». Los textos de los pasos 2 a 4,
  provisionales.

**Acceso desde el móvil, red local** (2026-12-10; diseño en la documentación
privada, `acceso-externo`). `RemoteServer` (`hexcore/remote/`, en el núcleo:
habla con la misma `ChatSession` y el mismo `ConversationStore` que la ventana,
así que lo del móvil se ve en el PC y al revés) sirve por HTTP sobre
`QTcpServer`, sin módulos de Qt nuevos: `http_message` lee una petición por
conexión (Content-Length, sin `chunked`, cabeceras de 16 KiB, cuerpo de 40 MB)
y la respuesta en curso va por eventos (`text/event-stream`: `snapshot` al
conectar y luego `state`, `patch` con lo que cambia de una fila, `message` si es
nueva, `messages` si la lista se rehace y `conversations`; los cambios se juntan 50 ms, sin reiniciar la espera con cada token, y la página suelta la respuesta letra a letra entre un evento y otro; lo dicho antes de pedir una imagen va encima de ella, por su `said`, como en la ventana). La página
(`core/remote/phone.html`, con sus estilos `phone.css`, sus scripts `phone.js`,
`phone-code.js` (los colores del código, los mismos que `markdown_highlight.cpp`:
`MarkdownTest` los compara), `phone-markdown.js`, `phone-messages.js`, `phone-steps.js`, `phone-agent.js` y `phone-text.js` (los textos), su manifiesto y el icono de la app, en recursos) no
lleva nada en línea ni nada de Internet (la política de contenido solo deja
cargar lo de Hex), con su Markdown que lo escapa todo antes de dar formato y los textos en los dos
idiomas (el de Hex, que llega en `state.lang`). Interruptor en Ajustes ›
Acceso externo (`RemotePage`, `remote/lan` en `settings.ini`, apagado de
entrada): apagado, no escucha nada; encendido, escucha en `kDefaultPort`
(47860, o los nueve siguientes) y solo atiende a la red de casa
(`isLanPeer`: privadas, enlace local y este equipo; las 100.64/10 de
Tailscale no) y a peticiones cuyo `Host` es una dirección, no un nombre. El
QR (`makeQr`, con `qrcodegen` de Nayuki en `third_party/`, pintado con un
Shape) lleva la dirección elegida (`lanAddresses`, sin las de máquinas
virtuales, WSL ni Tailscale) y nada más. **Se entra con la cuenta de este
Hex** (`RemoteAccount`, `remote-account.json`, 2026-12-13; antes eran códigos
de un solo uso y en el iPhone no había manera): un usuario y una contraseña
por Hex, los mismos para el móvil y para los equipos que usan su motor. Los
dos servidores comparten la puerta: `AccountGate` (crear la cuenta, entrar,
olvidar los emparejados cuando cambia) y `PeerPolicy` (qué formas de llegar
están encendidas y cuántas conexiones caben); cada uno solo traduce el
resultado a su protocolo. Una regla de acceso nueva va ahí, no en un servidor. De la
contraseña solo se guarda PBKDF2-SHA256 con sal; tras cinco fallos desde una
dirección, esa dirección espera (5 s, 10, 20… hasta 5 min). Un Hex recién
instalado no tiene cuenta: el primero que llega **desde casa** la crea (por
Tailscale no), y así se configura un servidor sin pantalla desde otro equipo;
también se crea, cambia o borra en Ajustes › Acceso externo › Cuenta
(`AccountForm.qml`). Sin cuenta nadie entra. Cambiarla o borrarla echa a todos
(`replaced`), y lo que entró antes de haber cuenta no vale. Si se olvida en un
equipo sin pantalla, `hex-core --reset-account` la borra. La página pregunta
`GET /api/account` y enseña crear o entrar (un `<form>` de verdad, para que el
móvil ofrezca guardar la contraseña); `POST /api/pair {name, user, password,
create}` da la clave del aparato (la guarda en `localStorage.hexKey` y la
manda como `Authorization: Bearer`); de ella `remote-devices.json` guarda solo
la huella. Quitar un aparato le corta los eventos al momento; vuelve con la
contraseña. Sin `setAccount` (pruebas) se entra sin nada. Apagar el interruptor corta todo pero no olvida los aparatos. Las fotos llegan reducidas por el móvil (1600 px, JPEG), se
comprueban con `QImage` y se mandan como un adjunto de la ventana; las
imágenes de un mensaje se piden por su posición (`/api/image?row=&i=` o
`&gen=`), nunca por ruta. Va sin cifrar, y la página de ajustes lo dice.
`RemoteTest` lo prueba sin red de verdad (con `setAnyPeerForTests`), y con
`HEXCORE_REMOTE_DEMO=<segundos>` deja la página en `127.0.0.1:47999` sobre el
motor de mentira, con la clave en `hex-remote-demo-key.txt` de la carpeta
temporal, para mirarla en un navegador (con `HEXCORE_REMOTE_DEMO_ACCOUNT=1`,
sin cuenta: para ver crearla y entrar).

**Al móvil le llega solo lo que cambia** (2026-12-31). Con el mensaje entero en cada
evento, una tarea del agente con diez comandos mandaba 50 KB veinte veces por segundo:
con cobertura floja se atrasaba, se le cortaba y la frase quedaba a medias.
`RemoteServer::sendRow` compara con lo último enviado (`m_sent`) y manda `patch`:
`set`, los campos que son otros, y `grow`, el texto que sigue (`from`, `add`); la página
lo junta en `patched` y, si no cuadra, lo pide todo. Solo a quien pide
`/api/events?patches=1`; una página abierta de antes recibe `message`. Sin conexión se
enseña entero lo recibido, y 40 s sin oír nada cuentan como un corte. El orden de la
respuesta (cada comando tras lo que dijo, los archivos, el plan abajo) lo pone
`layoutOf` en `phone-steps.js`: es el de `steps` de `MessageItem.qml` y, si se cambia
uno, se cambia el otro. `RemoteStreamTest` prueba las dos cosas con los scripts de la
página.

**Acceso desde el móvil, Tailscale** (2026-12-11). El mismo `RemoteServer` y
la misma página, con su propio interruptor (`remote/tailscale` en
`settings.ini`, apagado de entrada; `setTailscaleEnabled`). Con cualquiera de
los dos encendido se escucha (en todas las direcciones, un solo servidor y un
solo puerto) y `accept` decide por de dónde llega cada uno: las direcciones de
Tailscale (`isTailscalePeer`: 100.64/10 y fd7a:115c:a1e0::/48) solo con su
interruptor, las de casa solo con el suyo; apagar uno corta al momento a los
que entraron por ahí y no toca a los otros. Hex no instala ni conecta
Tailscale: mira si este equipo tiene una dirección suya (`tailscaleAddresses`)
y, si no, lo dice y ofrece la página de descarga y «Volver a mirar». Su QR
lleva esa dirección, sin nada más.
Debajo de cada QR va la misma dirección en texto con «Copiar»
(`PairingLink.qml`), para un portátil o un PC sin cámara.
Sin hacer de lo que decía el diseño: bajar el instalador desde Hex y escuchar
solo en la dirección de Tailscale.

**Motor en otro equipo** (rama `motor-remoto`, 2026-12-12; diseño en la
documentación privada, `motor-remoto`). Un Hex puede usar el modelo de la
tarjeta de otro equipo de casa: herramientas, conversaciones y memoria se
quedan en el que escribe, y solo el motor corre en el otro. Es un modo de
Ajustes › Motor y modelo («Este equipo / Otro equipo»,
`Settings::remoteEngine`); con él, `activeRuntime`, `activeModel`,
`activeImageModel` y `activeConfigured` dicen lo que se lanza, y el runtime es
`hex-engine:<host:puerto>,…` (`RuntimeClient::remoteAddress`): en vez de un
proceso abre un `QTcpSocket`, manda un saludo de una línea
(`{"hex_engine":1,"op":"engine","key","device","model","ctx"}`) y luego habla
el mismo NDJSON que con `helios_runtime`, `image_result` en binario incluido
(`runtime_client_remote.cpp`). Lo prestado es solo el motor: el modelo se
nombra por el fichero, sin rutas, y la carpeta es la del otro. Con el motor de
otro equipo no se sabe su VRAM: para una imagen se suelta siempre el de texto.
El modelo de imagen es un fichero de allí: `create_image` se ofrece sin
buscarlo en este equipo.
Quien presta es `EngineServer` (`hexcore/remote/`), con su interruptor en
Acceso externo («Prestar el motor», `remote/lend_engine`, apagado de entrada):
escucha en `kPort` (47870, TCP) y contesta a la búsqueda por difusión en
`kDiscoveryPort` (47871, UDP); solo atiende a la red de casa y a Tailscale.
Se entra con la cuenta de ese Hex, la misma que la del móvil (`setAccount`):
la búsqueda dice si ya tiene (`account`); «Usar» en un equipo encontrado, o
«Por su dirección» (para Tailscale), pide usuario y contraseña, o crearla si
aún no tiene (`op: pair` con `create`, solo desde casa). La clave que recibe
(`engine-devices.json`; en quien la usa, `engine-link.ini`) sirve para la
lista de equipos y para quitarlos. Para cada uso lanza su propio `helios_runtime` y le pasa los bytes tal
cual; lo que el motor dice por stderr antes de `ready` va como eventos
`diagnostic`. Un solo equipo a la vez: el que llega echa al anterior. Antes
del primer motor prestado, este Hex suelta el suyo (`ChatSession::releaseEngine`,
`core/src/hex_host_sharing.cpp`). Quien lo usa es `EngineLink`: busca (`discover`),
empareja (`pair`) y pregunta qué modelos hay (`refreshModels`, por casa o por
Tailscale). Las negativas llevan código `hex_*` y un texto para la persona
(`RuntimeClient::refusal`, `EngineLink::describe`). Quien presta contesta a la búsqueda por cada
tarjeta que la recibe (también las de WSL o Hyper-V) con su huella
(`machineId`) y sus direcciones de casa: quien busca lo cuenta una vez, por la
dirección de casa, y no se ofrece a sí mismo. La conexión va cifrada
(`EngineCipher`, con libsodium: X25519, BLAKE2b y el flujo XChaCha20-Poly1305):
quien presta tiene una clave propia (`engine-identity.key` en su carpeta de
datos; perderla obliga a emparejar otra vez), quien se empareja se queda con
su parte pública (`server_key` en `engine-link.ini`) y la exige en cada
conexión; si contesta otro equipo, `hex_identity`. La primera vez se fía de
quien conteste. Un emparejamiento sin esa clave no cuenta (`remotePaired`), y
no hay modo en claro: un Hex anterior no se entiende con este. Pruebas:
`EngineCipherTest` (sin red), `EngineServerTest`
(los dos lados en este equipo) y `MainWindowSharingTest`. Sin hacer: bajar
modelos del otro desde el que lo usa, `hex-server` sin ventana para Ubuntu
Server y el paso de la bienvenida. Con `HEXCORE_ENGINE_TRACE=<carpeta>` en quien presta, cada
uso deja allí tal cual lo que llegó para el motor (`prestado-<fecha>-<modelo>.ndjson`),
para volver a dárselo a `helios_runtime`. En Linux el motor prestado muere
con el Hex que lo lanzó (`PR_SET_PDEATHSIG`): uno se quedó vivo ocupando 8,8 GB.
Probado con dos equipos el 2026-12-12 (Windows usando el de un Linux con una
2080 Ti): Inkling 2 dio «MoE expertos: índice fuera de rango» (un NaN en el
enrutador) que el motor solo no repite; sin aclarar.

La app de la pantalla de inicio del iPhone no comparte lo guardado con Safari:
cuenta como otro aparato y pide la contraseña otra vez (el llavero la rellena). Los archivos ofrecidos
salen como en la ventana, con Ver y Descargar: el de la red lleva su dirección
y lo baja el móvil de su página; el documento creado por el modelo se pide por
su posición (`/api/file?row=&i=`). Cada respuesta lleva también las
herramientas que usó (`tools`), con la misma línea que la ventana, y las
últimas letras de la que está saliendo se desvanecen (`fadeTail`). «Descargar»
un archivo de la red lo baja este equipo (`saveSource`, a la carpeta temporal,
una vez por dirección) y se lo pasa al móvil; «Ver» abre su página.

**Modo agente y ajustes en el móvil** (2026-12-13). En el menú de la página,
HexChat / HexAgent (`/api/mode`; a media respuesta no se cambia), y en modo
agente «Herramientas»: los temas del catálogo con sus interruptores, como en
`AgentToolsDialog` (`/api/tools`, solo ids del catálogo; lo que el perfil del
modelo no ofrece va con `offered: false`). El permiso de una herramienta sale
encima de la caja de escritura, como en el PC, y se contesta desde el móvil
(`/api/permission {tool, allow}`: solo si ese permiso sigue esperando; vale lo
que se conteste antes, en el PC o en el móvil). «Ajustes»: modelo de chat y
de imagen (por el nombre del fichero, nunca rutas; los del otro equipo si el
motor es prestado), razonamiento, «Usar la web», tema y acento (la página
coge los colores de `Theme.qml`, copiados en `phone-agent.js`). Son los
ajustes de Hex: cambiarlos allí los cambia aquí. Qué se ve y cómo se aplica lo
dice la aplicación (`core/src/hex_host_phone.cpp`, con `RemoteServer::setOptions`),
con las mismas reglas que la cabecera de la ventana; el núcleo solo lo lleva
(`remote_options.cpp`). Motor, contexto, carpetas, descargas, la cuenta y el
acceso externo se quedan en el PC.

En la caja de escritura del móvil, un «+» a la izquierda: hacer una foto,
subir una y el razonamiento (sale lo que el modelo admite; sin nada, no
sale). Arriba a la derecha, una píldora con el rosco del contexto y los
tok/s de la última respuesta, como la tarjeta del motor; pulsada, dice las
cifras. Conversación nueva, en el menú,
donde cada conversación lleva unos tres puntos para anclarla, renombrarla o
eliminarla con confirmación (`phone-conversations.js`, `/api/conversation`; solo las
del modo en curso, y la de la pantalla no a media respuesta). La cabecera nombra el modelo como el
catálogo, en una línea. Anclada en la pantalla de inicio del iPhone, la
barra de estado es `default`: la página empieza debajo de la hora y esa franja
toma `theme-color`. Con `black-translucent` la página subía bajo la hora e iOS
26 le ponía encima su difuminado del borde, que se comía la cabecera y que
ningún CSS quita; iOS guarda ese valor al anclarla (hay que volver a anclarla
para que cambie). Toda cabecera pegada arriba tiene que ser
`position: fixed`: Safari 26 toma un elemento fijo de arriba por la barra de
la página y no lo difumina; uno normal lo toma por contenido y le pone encima
su difuminado del borde (le pasaba a la de la conversación, 2026-12-16). Y
opaca, sin `backdrop-filter`: de ella saca Safari el color de arriba, y
semitransparente se quedaba con el de antes hasta girar el móvil. Los mensajes
pasan por debajo (`--head-h`) y se funden con ella en un degradado corto. iOS también sube la página entera al abrir el
teclado y a veces no la baja: `unscroll` la devuelve a su sitio (un campo
escondido con el foco no cuenta como escribir, y al entrar se suelta el de la
contraseña). Con `black-translucent` (iconos anclados antes del cambio), iOS
26 le da un alto menor que la pantalla (fallo 301108 de WebKit): la regla de
`display-mode: standalone` de phone.css la estira (`--full-h`). Un fallo al
pintar un evento no corta el canal (se apunta en la consola): antes se veía
como "Sin conexión" reintentando sin fin. El tema y el acento se aplican al
tocarlos, sin esperar a Hex (antes hacía falta tocar dos veces en el iPhone).
Los colores van uno a uno con `setProperty`: un `<style>` creado desde el
código lo bloquea la política de seguridad de la página (`style-src 'self'`). El color de
la barra del sistema sigue al menú al abrirlo y cerrarlo. La app de la
pantalla de inicio del iPhone guarda el estilo de la barra al añadirla: si
cambia, hay que quitarla y añadirla otra vez.

El servidor no escucha los eventos de `ChatSession` por su cuenta: sigue la
lista de mensajes, como la ventana, y esa lista ya la rellenan los eventos
(`MessageModel::apply`). Reenviarlos tal cual obligaría a la página a rehacer
esa lista por su lado.

Las conversaciones guardadas se renombran desde la barra (el lápiz o doble
clic; renombrar no la sube en la lista), se anclan con la chincheta (columna
`pinned` de `conversations`, esquema 5: van primero, en su grupo «Ancladas»,
`ConversationListModel::Pinned`, y escribir en otras no las mueve; al
soltarlas vuelven a su fecha) y se buscan con la caja de encima:
`ConversationStore::search` mira el título y lo que se dijo (no los documentos
ni las fuentes), sin mayúsculas ni acentos y con todas las palabras, y de un
mensaje devuelve el trozo donde salió, que se enseña bajo el título. Recorre los
mensajes en C++, no con un índice: para un historial personal basta.

El panel lateral: ficheros del equipo y páginas de Internet abiertos al lado de
la conversación, cada uno en su pestaña. Las piezas, cada una con lo suyo:

- `PanelTabs` (C++, en `Main.qml`): qué hay abierto y cuál se ve. Para enseñar
  algo se llama a `openFile` u `openPage`; nadie toca las vistas.
- `SidePanel.qml`: pinta las pestañas y crea la vista de cada una la primera vez
  que se mira; luego sigue viva detrás, donde estaba. El ancho, con la raya de
  su izquierda (`Settings::sidePanelWidth`), sin dejar la conversación en menos
  de 400.
- `PanelView.qml`: la base de todas las vistas. Una clase de cosa nueva es una
  vista que sale de ahí y una línea en `SidePanel.viewOf`. Hoy: `PanelPdf` (Qt
  PDF), `PanelImage`, `PanelText` (Markdown, código y texto, hasta 400 KiB),
  `PanelHtml` y `PanelWeb` (WebEngine) y `PanelNone` (un Word, un ZIP: ofrece su
  programa). Qué es cada fichero lo dice `FilePreview`, en el núcleo.
- `FileActions`: el único sitio que decide dónde se abre algo. `openLink` vale
  para todo enlace (respuestas, fuentes, páginas del panel): Internet, en el
  panel; con Ctrl, los de la red de casa y los correos, fuera; lo demás, a
  ningún sitio. `open` para un fichero y `openOutside` para lo de fuera.
- `WebGuard`: hace los dos perfiles de WebEngine, cada uno con su filtro, y no se
  mezclan. El de un HTML del equipo ve ficheros y a Internet solo va a por
  piezas, con la web permitida (`Settings::webAllowed`); no cambia de página. El
  de Internet es uno para todas las pestañas (se crea con la primera), no guarda
  nada en el disco y nunca ve ficheros. Ninguno llega a este equipo ni a la red
  de casa (`isHomeAddress`), salvo el sitio que la persona escriba en la barra, y
  entonces solo ella y ese sitio. Un nombre de fuera que resuelva a casa no se
  detecta.

No hacer de los perfiles un singleton de QML: obliga a cargar WebEngine al abrir
la ventana. Y `navigationType` no vale para saber si alguien ha pulsado un
enlace: lo que hace un script también llega como pulsado; se mira el que se
señala (`pointed`). Una página no baja nada sola: se pregunta y lo baja
`saveSource`, como siempre. Cámara, micrófono, ubicación y avisos, denegados.

Además de la persona, abren el panel un documento que crea el modelo (si se ve
aquí), `show_file` (tema `files` del agente) y `web_open` (con la web), por
`ToolResult::extra` (`show`, `page`) → `ChatSession::showRequested`. Al modelo
solo se le dice que está abierto, no lo que pone. `show_file` deja además su
ficha bajo la respuesta (`extra.file` con una dirección `file:`; `fileLabel` la
marca `local` con su `path`): en la ventana, «Ver» lo abre en el panel y no hay
«Descargar»; el móvil, que no tiene panel, lo ve o lo baja por `/api/file`, con
la ruta guardada en la ficha, nunca una de la petición, y sin que se le cuente.
`QtWebEngineQuick::initialize()` va antes de crear la aplicación (`main.cpp` y
las pruebas `test_main_window_panel` y `_browser`; esta, con `HEXCORE_URL` y
`HEXCORE_SCREENSHOT`, abre un sitio de verdad y deja la captura). El móvil no
tiene panel.

Lo que falta para el modo chat. De la web: filtro de fecha en la búsqueda y descargar ficheros
que no sean PDF.

**De una respuesta a la mesa** (2026-12-23, `desk_intake`): los documentos que
creó el modelo pasan a la mesa sin descargarlos, con el botón de debajo de sus
fichas (`ChatSession::toDesk`) o pidiéndoselo (`to_desk`, siempre en el chat).
`Desk::adopt` los escribe de verdad: junto al primero de la mesa o, con ella
vacía, en Documentos/Hex/<título de la conversación>, una carpeta nueva cada
vez; uno que ya está con ese nombre se pone al día guardando su versión. Un PDF
o un Word pasan como Markdown.
**Lo de texto pasa solo al crearlo** (2026-12-31, `keepOnDesk`, en
`chat_session_desk.cpp`): Markdown, texto y código, si el modelo tiene ya las
herramientas de la mesa. Un PDF, un Word o un Excel no: en la mesa estaría su
texto y el modelo cambiaría eso en vez del documento (con el 9B pasaba: se le dice
que lo vuelva a crear); para ellos sigue el botón.
Uno de la persona con el mismo nombre no se pisa (`createdHere`): va con un
número. Su ruta queda en la ficha (`desk`), y verlo o guardarlo es el fichero de
la mesa, con sus cambios (`deskCopy`). Las pruebas ponen otra carpeta con
`HEXCORE_DESK_HOME` (`tests/desk_home.hpp`).

**Mesa de trabajo del chat** (2026-12-20, fase 1: núcleo; diseño en
`docs/mesa-de-trabajo.md`). `Desk` (desk.hpp) son los ficheros de texto con los
que se trabaja en una conversación del chat (un libro por capítulos, una
documentación). Siguen donde estén: la mesa apunta sus rutas en la tabla
`desk_files` (esquema 8) y se guarda con la conversación (`open`, `attach` al
crearse con el primer mensaje; una nueva la vacía). Con 16384 de contexto o más
(`kDeskContext`) sus herramientas van siempre, aunque esté vacía: entrando a
mitad cambiaban las instrucciones y el motor releía la conversación entera
(13.000 tokens, 11 s con Glimmer). Vacía no se nombra en el mensaje, ni pide
plan, ni sube el tope de llamadas (`deskWork`). Con menos contexto, solo cuando
hay algo en ella. A un modelo sin plantilla o sin herramientas no le llega nada
de esto: lo dicen la mesa, aquí y en el móvil (`seesDesk`), y el registro. El chat
ofrece `desk_read`, `desk_edit`, `desk_write` (reescribirlo entero, sin
copiar el texto viejo), `desk_create` y el plan del agente
(`PlanTool::Use::Documents`, que solo cambia su párrafo de instrucciones; el
empuje de `continuePlan` y el tope de 80 llamadas valen igual; sin plan, 24).
El modelo no recibe el texto: el índice (`Desk::overview`: nombres, palabras y
títulos) va con el mensaje de la persona en `TurnState::context` /
`TurnPromptParts::context`, fijo todo el turno, y entra al historial con ese
mensaje (`withAppText`, en `app`; las notas de la app igual): si en el turno
siguiente llegara sin él, el motor volvería a leer desde ahí, ~1.000 tokens
cada vez (2026-12-21). Solo se manda otro cuando la mesa cambia
(`deskIndexSent`); vaciada, se dice que está vacía. No va en el mensaje de
sistema, que al cambiar obliga a leerlo todo. Por lo mismo, las herramientas de
la mesa y el lector de documentos, una vez entran en una conversación, se
quedan hasta que acaba (`m_keepDesk`, `m_keepReader`); la web no, que es un
ajuste de la persona. `desk_edit` cambia un
solo trozo: `old_text` tiene que estar una vez (`desk_text.cpp::locate`, que
admite otros espacios y saltos de línea y comillas o rayas de otra familia, y
se le quitan los «12| » de desk_read); si no está o está varias, no toca nada
y le dice dónde o lo más parecido. Todo lo escribe `Desk::write`, que guarda
antes la versión anterior en `desk-history/<sha1 de la ruta>/` junto al
fichero de conversaciones (las últimas 50; `versions`, `restore`), con la
codificación (UTF-8 con o sin marca, UTF-16, Latin-1) y los saltos de línea
que tenía. Un PDF solo se lee; un Word no entra aún (copia de trabajo en
Markdown y exportar, pendiente).
En la ventana (fase 2): la mesa es una pestaña del panel lateral, de clase
"desk" y siempre la primera (`PanelTabs::openDesk`, `PanelDesk.qml`), que se
abre con el botón de la hoja en la cabecera del panel o con «Abrir la mesa»
en el panel vacío, en los dos modos. Lista
los ficheros con su extensión, palabras y fecha; pulsar uno lo abre en su
pestaña, se añaden con «Añadir ficheros» o soltándolos encima, la x los quita
de la mesa (no del disco) y «Versiones» deja volver a cualquiera. Cuando la
mesa escribe un fichero (`Desk::fileChanged`), su pestaña abierta lo lee otra
vez (`PanelTabs::refreshFile`) sin cambiar la que se ve. Cada cambio del
modelo es una ficha `card` de clase "desk" (`addCard` las distingue por
`path` y `version`) que `DeskChanges.qml` pinta bajo la respuesta: «Qué
cambió» (lo quitado tachado y lo puesto), «Ver» y «Deshacer» (vuelve a la
versión de antes de ese cambio, y con ello deshace los que vinieron detrás).
«Versiones» tiene también «Ver», que abre una copia de esa versión
(`Desk::versionCopy`, en `desk-history/<clave>/view/`, con la extensión del
original) en una pestaña al lado.
**La mesa en el agente** (2027-01-01, `agent_desk`): la misma, en el PC y en el móvil,
con `desk_read`, `desk_edit` y `desk_write`, que no piden permiso (cada cambio guarda su
versión). No tiene `desk_create`: un fichero nuevo lo hace `create_file`, que pregunta y lo
deja en la mesa. Lo que ya está en el equipo entra con `desk_add` (un fichero o una carpeta:
sin `node_modules`, `.git`…): pregunta una vez, porque desde entonces lo
cambia sin preguntar, y con «Aceptar lo seguro» solo si hay algo que se ejecuta. Tras cada
herramienta, `Desk::refresh` relee lo que haya cambiado un comando y quita lo que borró. En
el móvil, el cajón enseña además los archivos que ha enseñado y no están en la mesa
(`deskFiles`; se reconocen por `RemoteServer::fileId`).
**Proyectos grandes** (`project_files`): con más de 100 ficheros, el permiso es para la carpeta
entera; se ponen los de fuera, el modelo recibe un mapa de las carpetas y los demás entran al
nombrarlos en `desk_read` o `desk_edit` (`DeskAdder::reach`), sin preguntar. Nunca lo de `.git`
ni dependencias: no se enseñó al pedirlo, y los ganchos de Git se ejecutan solos. Antes cogía
los 100 de más afuera y de Hex faltaba `core/src`. Vale para esa conversación; reabierta, lo
pide otra vez. Lo que sale de compilar se reconoce por lo que deja dentro (`CMakeCache.txt`,
`CACHEDIR.TAG`, `pyvenv.cfg`), y `search_in_files` tampoco lo mira. En el índice, un fichero de
código lleva sus clases y funciones (`code_outline`, a ojo), que valen como `section`.
Se mide con `unProyectoDeVerdad` (`HEXCORE_PROJECT`, una copia en la carpeta temporal, y
`HEXCORE_ASKS`, un encargo por línea).
**Plan y notas en el proyecto** (`project_notes`): `HEX.md`, en la carpeta del proyecto
(subiendo hasta la que tenga `HEX.md` o `.git`) y en la mesa. El plan lo escribe Hex con cada
`update_plan`; las notas, el modelo con `save_note`. Lo demás del fichero no se toca. Va con
el mensaje la primera vez, si alguien lo cambia, al reabrir y tras compactar, también a mitad
de una tarea (`AgentDesk::context`); poner en la mesa un proyecto que ya lo tenía se lo da al
modelo. El plan solo no crea el fichero si no hay proyecto, ni nunca en una carpeta de la
persona (Escritorio, Documentos); una nota sin proyecto, en Documentos/Hex/<título>.
En el móvil (fase 3, `phone-desk.js` y `remote_desk.cpp`): el estado lleva
`desk` (nombre, ruta, palabras, si se puede cambiar, cuándo cambió); el botón
de la hoja, a la derecha del todo de la cabecera y en todo chat (también con
la mesa vacía), abre un cajón por la derecha (se cierra deslizándolo o
tocando fuera; no se abre con gesto porque el borde es del navegador). Desde
el cajón se suben ficheros del móvil (`POST /api/desk/add {name, data}`,
`Desk::take`): quedan en el PC, en la carpeta del primero de la mesa o, con
ella vacía, en Documentos/Hex (también donde `desk_create` escribe entonces);
si no es texto ni PDF se borra y el cajón dice por qué. La cabecera del móvil
ya no lleva el título de la conversación (se ve marcada en el menú) ni el
modelo: solo el estado, a la izquierda. Pulsar un fichero lo pide con
`GET /api/desk?i=N` (por su posición, nunca por ruta; el texto ya decodificado
en UTF-8, un PDF tal cual, que abre el navegador) y lo enseña a pantalla
completa; «atrás» vuelve al cajón y se repinta solo si cambió. Las fichas
"desk" salen debajo de la respuesta con «Ver», «Qué cambió» y «Deshacer»
(`POST /api/desk/undo {row, card}`: la ruta y la versión salen de la ficha
guardada en el mensaje, nunca de la petición). Quitar ficheros de la mesa,
solo en el PC.

**Estudio** (HexStudio, 2026-12-25): generar imágenes y videos con un formulario,
fuera del chat, que conserva su `create_image`. El video lo hace el motor con Wan
2.2 A14B, el T2V (solo texto) o el I2V (texto y una foto; motor 2026.12.26); el
contrato, en `tools/RUNTIME_PROTOCOL.md` del motor: petición `video`, progreso con `fraction` y `video_result` con el MP4
detrás. Un motor anterior no abre ese HNF: el catálogo lo avisa con `min_engine`
(`EngineManager::olderThan`).

- En el núcleo, `studio::Studio` (`hexcore/studio/`): la cola, con su propio
  `RuntimeClient` (`studio_engine.cpp`), y lo hecho, en `studio.db` y la carpeta
  `studio/` de los datos (`StudioStore`). Una petición guarda su formulario
  entero (JSON) y sus resultados, uno por variante, cada uno con su semilla. Lo
  que admite un modelo (calidades, duración, fotogramas de partida) lo anuncia
  el motor al abrirlo y se recuerda: `capabilities` dice `known: false` hasta
  entonces. Para saberlo antes de generar, `learn` (`studio_learn.cpp`) lanza el
  runtime un momento al elegir modelo, coge su `ready` y lo cierra: una vez por
  modelo y runtime, nunca con el motor de otro equipo ni con el chat usando la
  tarjeta (`setMayLook`). Si el motor no anuncia calidades, salen de `max_pixels`
  (`standardResolutions` en `media_info.cpp`). Al abrir Hex con cosas en la cola, espera a «Continuar» (`paused`).
- **Texto y foto a la vez** (2026-12-27): un modelo que anuncia `photo_required` (el
  I2V) recibe la foto como único `attachment_ids`; uno con `first_frame`, en ese
  campo. Sin foto no se genera, y el formulario lo dice. Si el elegido solo lee
  texto y hay otro que parte de una foto (`StudioState.photoModel`), el hueco sale
  igual y ponerla cambia a ese; para saberlo, `learn` mira todos los de video. La
  forma sale de `pictureSize`, que endereza las fotos de móvil.
- **La foto, a otra escena** (2026-12-27, `StudioStart.qml`): el I2V toma la foto como
  primer fotograma, así que pedirle otro sitio no cambia el fondo. Con «Llevarlo a otra
  escena» se hace antes una imagen (`Form::scene`, petición de imagen con la foto en
  `references` y el resto del formulario del video) y, si gusta, «Animar» genera el video
  desde ella; «Otra» es otra variante. `Form::enginePrompt` pone delante de lo escrito, solo
  al enviarlo, que lo de la foto no cambie: en inglés, y la escena en cualquier idioma
  (probado en español y alemán). La hace `StudioState.sceneModel`, un modelo de imagen que
  anuncie `references`; si no hay, se dice y se va al catálogo.
- **La tarjeta es de uno solo** (`HexHost::wireStudio`): mientras el Estudio
  genera, el chat y el agente están apagados, también en el móvil
  (`ChatSession::setAside`, `aside`), y no se presta el motor (`setInUse`,
  `hex_busy`); mientras el chat responde, el Estudio no deja generar
  (`StudioState::chatBusy`). Lo que se cuele espera en la cola. Vaciada, suelta
  la tarjeta y el modelo de texto se carga cuando alguien escribe.
- **LoRA** (`Form::loras`, `StudioLoras.qml`): ficheros `.safetensors` del
  equipo, con su fuerza; el motor los lee por su ruta, así que no van con el
  prestado. Wan 2.2 son dos modelos y muchas LoRA vienen por parejas high/low:
  `lorasIn` las junta por el nombre y busca la otra mitad en la carpeta; la que
  falta va como «-» (un `high` solo, para el motor, lleva las dos).
- El progreso que se enseña es `current.done` (`Studio::report`), que nunca
  vuelve atrás: el motor manda `load` también entre pasos.
- En la ventana es la tercera posición de `ModeSwitch`, pero **no es un
  `ChatSession::mode`**: solo cambia lo que se ve (`StudioState.open`), y se
  puede ir a mirarlo con el chat respondiendo. `StudioState` lleva qué se mira y
  con qué modelo; `StudioView` une `StudioForm` y `StudioResult` (con
  `StudioStage`); la barra lateral lleva `StudioList` en el sitio de
  `ConversationList`, y la de arriba, `StudioHeader`. En una ventana estrecha se
  ve una mitad cada vez (`editing`).
- `StudioPlayer` es el único QML con Qt Multimedia y se carga con el primer
  video. Windows no borra un fichero abierto: antes de quitar un resultado,
  `StudioStage.release`. Las miniaturas de los videos (`<video>.jpg`) las hace
  `VideoThumbs`, en `app/`.
- `MainWindowStudioTest` graba un MP4 de verdad y lo reproduce; el motor de
  mentira hace de modelo de video si la ruta lleva «wan2» y devuelve el fichero
  de `HEXCORE_FAKE_VIDEO`. Con `HEXCORE_RUNTIME` y `HEXCORE_IMAGE_MODEL`,
  `StudioTest::imagenConElMotorDeVerdad` pinta dos imágenes con el motor real; con
  `HEXCORE_VIDEO_MODEL`, `videoConElMotorDeVerdad` hace un video corto. Con
  `HEXCORE_PHOTO` y `HEXCORE_PROMPT`, desde una foto; con todas,
  `MainWindowStudioTest::otraEscenaConLosModelosDeVerdad` hace la escena y la anima. Con «t2v» o «-i2v»
  en la ruta, el de mentira anuncia y exige lo mismo que el motor con Wan 2.2; sin
  ellos, un modelo más capaz (primer fotograma, guía, negativo).
- Sin hacer: «Mejorar prompt», recortar, unir y alargar clips, avisar al acabar
  y el Estudio en el móvil.

## Pruebas

CTest, siempre con `-j 1` (`ctest --test-dir build-ui`), y sin
`QT_QPA_PLATFORM=offscreen`: con él las fuentes maquetan distinto y fallan
`DocumentWriterTest` (el PDF sale sin texto), `MarkdownTest` (la ruta de la
tabla) y `MainWindowChatTest` (la flecha). En paralelo falla a veces
`MainWindowImagesTest`.

- `ChatTemplateTest`, `ThinkingTest`, `ToolCallsTest` (lector de llamadas y
  `WebTools` con una web de mentira), `DocumentTest`, `SettingsTest` y
  `ConversationStoreTest` no necesitan nada; tampoco `OfficeTest` (lo que se crea en Word
  y Excel se vuelve a leer); tampoco `MemoryRulesTest` (reglas
  de los hechos, extractor, personalidad y bloque de sistema) ni `MemoryStoreTest` (`memory.db` en `:memory:`). Los PDF de prueba se hacen a mano
  en `tests/pdf_fixture.hpp`.
- `WebTest` prueba el lector de HTML, el de resultados y el filtro de
  direcciones sin red, y `WebClient` contra un servidor HTTP que levanta en este
  equipo (con `setChecksForTests`, que es lo único que deja pasar a 127.0.0.1).
  Nada sale a Internet salvo el caso `conInternetDeVerdad`, que solo corre con
  `HEXCORE_WEB_LIVE=1`.
- `RuntimeClientTest`, las `ChatSession*Test` (un ejecutable por tema, con lo común en
  `tests/chat_session_fixture.hpp`), `MemoryServiceTest` y las `MainWindow*Test` usan
  `tests/fake_runtime.cpp` (la sesión «aux» con `--aux-reply`, `--aux-slow` y `--no-aux`), que habla el protocolo sin modelo ni GPU (con
  `--tools --calls JSON` hace de modelo que llama a herramientas según un guion,
  pero solo a las que el prompt le declara: sin web no llama a la web).
  Las `MainWindow*Test` cargan la ventana de verdad y la manejan en los dos idiomas;
  van por temas (`tests/test_main_window_<tema>.cpp`, un ejecutable cada uno) y
  comparten `tests/window_test_support`.
  Las que guardan conversaciones usan un almacén en memoria (`:memory:`):
  ninguna prueba toca la carpeta de datos del usuario.
- `DocumentWriterTest` crea los cuatro formatos y los lee de vuelta (el PDF
  con Qt PDF, el Word abriendo su zip); con `HEXCORE_DOCUMENTS=<carpeta>` los
  deja allí para mirarlos.
- `RuntimeRealTest` y el caso `conElMotorReal` de `MainWindowChatTest` van contra el
  motor: solo corren con `HEXCORE_RUNTIME` y `HEXCORE_MODEL` definidas (y las DLL
  de CUDA en el `PATH`). Sin ellas, la primera sale como saltada. Cada caso
  arranca su propio `helios_runtime` y carga el modelo de cero, para que ninguno
  herede el KV de otro: con el E4B son minuto y medio; con el Qwen 3.6 35B,
  unos 15 minutos (medido en Linux el 2026-12-05), casi todo en cargas. Su caso
  `usaLaWebSiLeHaceFalta` hace varias preguntas con la web puesta contra
  Internet, y solo corre si además está `HEXCORE_WEB_LIVE=1`.
- Con `HEXCORE_SCREENSHOT=<carpeta>`, las `MainWindow*Test` dejan capturas de la
  ventana: es la forma de verla sin estar delante.
- **Un modelo de verdad en modo agente actúa en este equipo.** Sus pruebas contestan los
  permisos con `answerRealModel` (niega lo que cierra, borra o instala), nunca con un sí a
  todo, y sin «Comandos» si no hacen falta.
- Los ejecutables de prueba no escriben en la consola en Windows: para leer su
  informe, `-o fichero.txt,txt`.

Textos: el código va en inglés y el español en `app/i18n/hexcore_es.ts`. Tras
añadir un texto, `cmake --build build --target update_translations` y traducirlo.

## Compilar en el PC de desarrollo (Windows)

Qt 6.11.3 está en `C:\Qt\6.11.3\msvc2022_64`, puesto a mano desde los archivos
de `download.qt.io` (sin el instalador de Qt): el kit base más Qt PDF
(`extensions/qtpdf`) y Qt WebEngine (`extensions/qtwebengine`, con los addons
`qtwebchannel` y `qtpositioning` del kit) y Qt Multimedia (`qtmultimedia`, con
su FFmpeg), que hacen falta para compilar. Si hace falta otro módulo
(WebSockets, HttpServer…), se baja del mismo sitio. Al repartir la aplicación
hay que llevar también `Qt6Pdf.dll`.

Desde una consola con `vcvars64.bat` cargado:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.11.3/msvc2022_64
cmake --build build
ctest --test-dir build -j 1
```

Para ejecutar `build\hex-core.exe` hace falta `C:\Qt\6.11.3\msvc2022_64\bin` en
el `PATH`. Al configurar salen dos avisos inofensivos (`WrapVulkanHeaders` y
`Qt6TaskTree`): son piezas opcionales que no usamos.

## Avisos

`Notices` (`notices.hpp`, en el núcleo; lo crea `HexHost::wireNotices`) decide de qué se
avisa: una respuesta de más de 15 s (o la que da el agente a un observador), un permiso
que espera, el Estudio al vaciar la cola y los observadores (los de uno mismo, uno por
minuto como mucho, y lo de entre medias junto). Lo que paró la persona, no. Se apaga en
Ajustes › Interfaz (`Settings::notifications`, `system/notifications`).

Los enseña `Background::notify`: el globo de la bandeja (si no hay icono, sale mientras
dura), `notify-send` en un escritorio de Linux sin ella, y el parpadeo de la barra de
tareas. Con la ventana delante, solo los de los observadores. Pulsarlo llama a
`openNotice` de `Main.qml`. Las páginas del móvil abiertas los reciben por el evento
`notice` (`showNotice`): con el móvil bloqueado no llega nada, porque los avisos de
verdad del navegador piden HTTPS.

## Segundo plano y arranque con el sistema

Ajustes › Interfaz › «Al iniciar y al cerrar», los dos encendidos de entrada
(`Settings::keepInBackground`, `startWithSystem`). `hexui::Background`
(`app/background.*`, lo crea `main.cpp`): con `keepInBackground`, cerrar la
ventana la esconde y Hex sigue (el móvil, el motor prestado, el modelo
cargado); el icono junto al reloj (`QSystemTrayIcon`: por eso Hex es
`QApplication` y enlaza Qt Widgets) la abre o sale de Hex. Sin bandeja (GNOME
sin extensión) se minimiza. `quitOnLastWindowClosed` va apagado: Hex sale al
cerrar sin segundo plano, desde el menú del icono, al apagar el equipo
(`commitDataRequest`) o al actualizar (`quitRequested`). Un segundo Hex con la
misma carpeta de datos llama al primero por un `QLocalServer`
(`Background::serverName`, de la ruta de los datos) para que enseñe la ventana
y se va; si no contesta, sale «ya está abierto» como antes.

`hexui::SystemStart` (`app/system_start.*`) apunta `hex-core --background` en
el inicio de sesión: en Windows el valor «Hex» de
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run` (el desinstalador lo
quita, `[Registry]` de `hex.iss`); en Linux `~/.config/autostart/hex-core.desktop`
(`installAutostartEntry`). Solo en un Hex instalado (en Windows, con
`unins000.exe` al lado; en Linux, el AppImage): una compilación suelta no se
apunta y Ajustes lo dice. Al arrancar se reescribe, por si Hex se movió.
`--background` crea la ventana escondida (`loadMainWindow(..., hidden)`) si
cerrar la deja en segundo plano. Las pruebas (`test_background`) usan una clave
del registro y una carpeta suyas, nunca las de verdad.

## Instalador para Windows

`packaging\windows\build-installer.ps1` compila en Release (`build-rel`), prepara
`dist\Hex\` con `windeployqt` (sin `vc_redist`, `opengl32sw` ni `d3dcompiler_47`;
con las cuatro DLL de VC sueltas; de WebEngine, sin las herramientas de
desarrollador ni los plugins de posición) y hace `dist\Hex-setup-x64.exe` con Inno Setup 6
(`packaging\windows\hex.iss`), más su `.sha256`. La versión sale del
`project(HexCore VERSION …)` del CMakeLists. Los dos empaquetados llevan una
carpeta `licenses` (en el AppImage, `usr/share/doc/hex-core/licenses`): la de
Hex, la de cada carpeta de `third_party` (si a una le falta, el empaquetado
falla) y el aviso de Qt (`packaging/Qt-notice.txt`).

```
powershell -ExecutionPolicy Bypass -File packaging\windows\build-installer.ps1
```

El instalador es por usuario y sin administrador (`%LOCALAPPDATA%\Programs\Hex`;
en el primer paso se puede elegir para todos), en español o inglés, con acceso en
Inicio y en el escritorio, y desinstalador en Aplicaciones. El `AppId` no se
cambia nunca: es lo que reconoce la instalación anterior. Acepta los parámetros
de Inno para instalar en silencio (`/VERYSILENT /SUPPRESSMSGBOXES
/CLOSEAPPLICATIONS`), que es lo que usará la actualización de Hex. Los datos
(`%APPDATA%\Hex-core`) no se tocan al instalar ni al desinstalar.

## AppImage para Linux

`packaging/linux/build-appimage.sh --notes-es "…" --notes-en "…"` compila en
Release (`build-appimage`), monta el AppDir (`hex-core`, `hex.desktop` y el icono
`app/assets/hex.png`) y hace `dist/Hex-x86_64.AppImage` con linuxdeploy y
linuxdeploy-plugin-qt (Qt, QML, plugins xcb y Wayland dentro), más su `.sha256` y
`hex-linux-x64.json`. Hace falta Qt para gcc_64 (`QT`, por defecto
`/opt/Qt/6.11.3/gcc_64`), cmake ≥ 3.21 (`CMAKE`), ninja y los dos AppImage de
linuxdeploy (`LINUXDEPLOY`, por defecto `/opt/linuxdeploy`). Se monta en Ubuntu
22.04 para que valga con su glibc y las más nuevas. Sin FUSE (WSL, contenedores)
va con `APPIMAGE_EXTRACT_AND_RUN=1`, que el script ya pone.

En el PC de desarrollo se monta en WSL (Ubuntu-22.04, como root): Qt 6.11.3 con
aqtinstall en `/opt/Qt` (con el módulo `qtmultimedia`; pide `libpulse0` y `libva2` del sistema), cmake y aqt en el venv `/opt/tools`, linuxdeploy en
`/opt/linuxdeploy`. Mejor copiar el árbol a `/root/hex-src` que compilar sobre
`/mnt/c`, que es muy lento. Las pruebas pasan también ahí (`ctest` en
`build-appimage`, con `QT_QPA_PLATFORM=offscreen` y `LANG=es_ES.UTF-8`: varias
miran textos con la coma decimal y las notas en español). El AppImage arranca con
Wayland (WSLg) y con X11. Para capturas en Xvfb, `QT_QUICK_BACKEND=software`: el
OpenGL por software de Xvfb cambia los colores (texto amarillo), en una pantalla
de verdad no pasa.

## Actualizar Hex

`AppUpdater` (`hexcore/app_updater.hpp`) lee el manifiesto
`hex-<plataforma>.json` de la última release de `andres-agv/Hex-core`
(`defaultAppManifest()`: `releases/latest/download/`; Windows y Linux;
`HEXCORE_UPDATE_MANIFEST` lo cambia y `off` lo apaga, como en las pruebas):
`{"format": "hex-app", "version": 1, "app": {"version", "platform", "notes":
{"en", "es"}, "installer": {"name", "size", "sha256", "url"}}}`. `url` puede
ser relativa al manifiesto, pero en GitHub va absoluta (`releases/download/v<versión>/`):
el manifiesto llega tras una redirección a otro servidor y una relativa se resolvería contra ese. Se mira una vez a los 4 s de abrir; si hay
una versión más nueva (`newerVersion`, por números), un cartel arriba del todo
(`UpdateBanner.qml`, en el chat y en Ajustes) dice «Nueva versión de
Hex: X» con «Ver la actualización», y la barra lateral dice «Hex X disponible»;
los dos llevan a Ajustes › Actualizaciones. El cartel se cierra con ✕ hasta el
próximo arranque (`updateBannerClosed`, no se guarda). Ahí se baja el
instalador con `FileDownload` a `<datos>/updates/` (con la versión en el
nombre; los de otras versiones se borran) y, ya comprobado, «Reiniciar y
actualizar» lo lanza y Hex se cierra. Si Hex se instaló con el instalador (hay
`unins000.exe` al lado), va en silencio (`AppUpdater::silentArguments()`) y el
instalador vuelve a abrir Hex (`[Run]` con `Check: WizardSilent`); si es una
copia suelta, se abre el instalador normal.

En Linux el instalador es el AppImage (el manifiesto de `linux-x64` solo acepta
un `.AppImage`; el de Windows, un `.exe`). Si Hex corre como AppImage
(`APPIMAGE`), cuenta como instalado: `replaceAppImage` copia el nuevo junto al
viejo con permiso de ejecución y lo cambia con `rename` (nunca queda a medias),
borra el bajado y abre el nuevo con un `sh` que espera a que este Hex se cierre
(así guarda la conversación antes). Si no es un AppImage (una compilación), «Abrir
la versión nueva» abre el AppImage bajado desde `<datos>/updates/`.

Para publicar una versión: subir `project(HexCore VERSION …)`, ejecutar
`build-installer.ps1 -NotesEs "…" -NotesEn "…"` y subir a una release **que no
sea prerelease** (`releases/latest` no las ve) `Hex-setup-x64.exe` y
`hex-windows-x64.json`; y luego, montado en Linux con `build-appimage.sh` y las
mismas notas, `gh release upload v<versión> dist/Hex-x86_64.AppImage
dist/hex-linux-x64.json`. Las versiones anteriores a la 0.3.0 no traen
actualizador: quien las tenga instala la nueva a mano una vez.
