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
  ese cliente tiene que poder hablar con el mismo núcleo sin la ventana. El acceso
  externo no se implementa todavía.
- **Con el motor se habla por `helios_runtime`** y su contrato
  (`tools/RUNTIME_PROTOCOL.md` del motor). La plantilla de chat se pide al runtime
  (`chat_template`); no se guarda ningún `.jinja` suelto. El motor no formatea ni
  ejecuta herramientas: eso es trabajo de este cliente.
- **Orden**: primero chat con visión y búsqueda web. El modo agente se empieza de
  cero después, portando piezas de `hexos-core` de una en una y verificando cada
  una. Los comentarios y las pruebas de Hexos son la especificación de lo portado.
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
- **Todo texto visible va en español e inglés**, con el sistema de traducción de
  Qt (`qsTr`) desde el principio.

## Reglas

- Informes, mediciones y notas de diseño internas se quedan en `informes/`, que
  está fuera de Git.
- Mensajes de commit en inglés.

## Estado (2026-12-04)

Chat de texto de extremo a extremo, comprobado en Windows 11 con MSVC 2022,
Qt 6.11.3 y el Gemma 4 E4B. En Linux no se ha probado.

- `core/`: `RuntimeClient` lanza `helios_runtime` y habla su NDJSON (arranque,
  plantilla, turno, cancelación, cierre). `ChatTemplate` interpreta la plantilla
  Jinja del HNF (con minja, en `third_party/`). `ChatSession` lleva una
  conversación encima: lista de mensajes, estado, parar, conversación nueva.
  `ConversationStore` guarda las conversaciones en un fichero SQLite.
- **El prompt lo formatea el cliente con la plantilla del HNF.** En cada turno se
  envía la conversación entera ya formateada (`preformatted`, `reuse_prefix`,
  `close_turn=false`) y el motor salta lo que ya tiene en el KV. Comprobado con
  el E4B: mismos tokens de entrada y misma respuesta que el formato del motor, y
  el segundo turno reutiliza el primero.
- Si el HNF no trae plantilla, no se puede interpretar o el motor no anuncia
  los tokens, formatea el motor como antes (`ChatSession::usesModelTemplate` y
  `templateNote` dicen cuál y por qué).
- **Contexto.** La aplicación lanza el motor con `--ctx auto` (con el E4B en
  8 GB da 61.440 tokens; sin la opción el motor se queda en 4.096). Cuando la
  conversación no cabe, `ChatSession` suelta los turnos más antiguos hasta dejarla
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
  reabrir se envía todo y se recorta otra vez si hace falta.
- **Reabrir y continuar.** Con plantilla, el turno siguiente lleva la
  conversación guardada y el motor reprocesa lo que no coincida con su KV.
  Comprobado con el E4B cerrando el motor por medio: recuerda lo guardado y no
  lo de otra conversación. Cuando formatea el motor se le vacía el KV y se le
  da entera una vez (`m_synced`); lo mismo tras un turno fallido o si el motor
  muere y se vuelve a arrancar. Una conversación guardada se puede leer sin
  motor. El esquema lleva versión en `PRAGMA user_version`; al cambiar tablas
  hay que escribir el paso de una a otra.
- **Nada escrito por familia en el cliente.** El token inicial y el final para la
  plantilla los anuncia el motor en `ready` (`bos_token`, `eos_token`), leídos
  del tokenizer del HNF. Con un motor anterior a ese cambio no llegan y formatea
  el motor. Regla: lo que describe al modelo va en el HNF; el motor lo lee y lo
  cuenta; el cliente no adivina.
- Solo está comprobado con Gemma 4. Un Qwen con plantilla usaría ya este camino,
  sin haberse probado nunca: verificarlo con `RuntimeRealTest` antes de fiarse.
- `app/`: la biblioteca `hexui` (pantallas en QML, traducción) y el ejecutable.
  La ventana es un chat mínimo sin diseño: sirve para ejercitar el núcleo.
  A la izquierda, la lista de conversaciones guardadas (abrir, borrar con
  confirmación). El estilo de los controles está fijado a Fusion en
  `backend.cpp`: el que Qt elige por defecto en Windows pintaba texto negro
  sobre fondo oscuro con el tema oscuro del sistema.
- El motor y el modelo se dan al lanzar (`--runtime`, `--model`, o las variables
  `HEXCORE_RUNTIME` y `HEXCORE_MODEL`). No hay pantalla de ajustes.

Lo que falta para el modo chat: imágenes, búsqueda web, pensamiento visible
(hoy se pide sin pensamiento; con él habrá que separar del texto las marcas de
canal, que en modo preformateado llegan tal cual) y la pantalla de ajustes. De
las conversaciones guardadas falta renombrarlas y buscarlas.

## Pruebas

CTest, siempre con `-j 1`. Siete pruebas:

- `ChatTemplateTest` y `ConversationStoreTest` no necesitan nada.
- `RuntimeClientTest`, `ChatSessionTest` y `MainWindowTest` usan
  `tests/fake_runtime.cpp`, que habla el protocolo sin modelo ni GPU.
  `MainWindowTest` carga la ventana de verdad y la maneja en los dos idiomas.
  Las que guardan conversaciones usan un almacén en memoria (`:memory:`):
  ninguna prueba toca la carpeta de datos del usuario.
- `RuntimeRealTest` y el caso `conElMotorReal` de `MainWindowTest` van contra el
  motor: solo corren con `HEXCORE_RUNTIME` y `HEXCORE_MODEL` definidas (y las DLL
  de CUDA en el `PATH`). Sin ellas, la primera sale como saltada.
- Con `HEXCORE_SCREENSHOT=<carpeta>`, `MainWindowTest` deja capturas de la
  ventana: es la forma de verla sin estar delante.
- Los ejecutables de prueba no escriben en la consola en Windows: para leer su
  informe, `-o fichero.txt,txt`.

Textos: el código va en inglés y el español en `app/i18n/hexcore_es.ts`. Tras
añadir un texto, `cmake --build build --target update_translations` y traducirlo.

## Compilar en el PC de desarrollo (Windows)

Qt 6.11.3 está en `C:\Qt\6.11.3\msvc2022_64`, puesto a mano desde los archivos
de `download.qt.io` (sin el instalador de Qt): solo el kit base, sin módulos
adicionales. Si hace falta uno (WebSockets, HttpServer…), se baja del mismo sitio.

Desde una consola con `vcvars64.bat` cargado:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.11.3/msvc2022_64
cmake --build build
ctest --test-dir build -j 1
```

Para ejecutar `build\hex-core.exe` hace falta `C:\Qt\6.11.3\msvc2022_64\bin` en
el `PATH`. Al configurar salen dos avisos inofensivos (`WrapVulkanHeaders` y
`Qt6TaskTree`): son piezas opcionales que no usamos.
