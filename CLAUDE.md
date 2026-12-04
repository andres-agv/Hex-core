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

## Estado

Solo esqueleto: una ventana vacía, una biblioteca con la versión y una prueba.
Compila, la prueba pasa y la ventana abre (2026-12-04, Windows 11, MSVC 2022,
Qt 6.11.3). En Linux no se ha probado.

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
