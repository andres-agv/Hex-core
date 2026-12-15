# Hex-core

Cliente de escritorio para modelos servidos por el motor
[Héctor](https://github.com/andres-agv/Hector-engine-v1.1). Está empezando: hoy
conversa en texto e imágenes con un modelo cargado y guarda las conversaciones en disco
para reabrirlas, en una ventana aún sin diseño.

## Qué va a ser

- Una aplicación nativa (Qt 6 y QML) para Windows y Linux, instalable como un
  ejecutable.
- Primero, chat con visión y búsqueda web. Después, un modo agente.
- Las herramientas del agente llegan como plugins por MCP, programas aparte que
  se instalan o se quitan sin tocar la aplicación.

## Windows: ejecutables sin firmar

El instalador, `hex-core.exe` y el motor (`helios_runtime.exe`) todavía no están
firmados, y Windows puede ponerse en medio:

- Al abrir el instalador, SmartScreen avisa con «Windows protegió su PC»: pulsa
  **Más información** y luego **Ejecutar de todas formas**.
- Microsoft Defender puede bloquear o poner en cuarentena Hex o el motor, sobre
  todo al instalar o actualizar el motor desde Ajustes. Si la instalación falla o
  el motor no arranca, permítelo en Seguridad de Windows › Protección contra
  virus y amenazas › Historial de protección, o añade la carpeta de Hex a las
  exclusiones.
- Con el Control inteligente de aplicaciones activado, Windows no deja ejecutar
  nada sin firmar y hay que apagarlo (Seguridad de Windows › Control de
  aplicaciones y navegador). En algunas versiones de Windows no se puede volver a
  encender sin reinstalar.

## Estructura

- `core/`: el núcleo. Biblioteca en C++ con Qt, sin ningún módulo de ventana.
- `app/`: la interfaz en QML. Solo pinta y llama al núcleo.
- `tests/`: las pruebas.
- `third_party/`: código de terceros, con su licencia y su versión.

## Compilar

Hace falta Qt 6.8 o posterior con los módulos Qt PDF y Qt WebEngine (este
pide además Qt WebChannel y Qt Positioning), CMake 3.21 y un compilador de
C++20.

```
cmake -S . -B build -DCMAKE_PREFIX_PATH=<carpeta del kit de Qt>
cmake --build build
ctest --test-dir build -j 1
```

Al abrirla por primera vez, **Ajustes** (abajo en la barra lateral) deja elegir
el motor (`helios_runtime`), el modelo `.hnf`, el contexto, la temperatura, el
idioma, el tema (grafito, negro o claro) y el color de acento; queda guardado para la próxima vez.

Con el **+** de la caja se adjuntan imágenes (si el modelo ve) y documentos de
texto o PDF. El modelo puede buscar en Internet y leer páginas cuando le hace
falta para contestar (lo decide él; el motor dice si
el modelo cargado sabe usar herramientas) y las páginas que leyó se ven con la
respuesta. Si le pides un archivo (un manual en PDF, un ZIP…), lo busca y te lo
deja debajo de la respuesta con un botón para descargarlo donde elijas; no se
baja nada hasta que lo pulsas. También crea documentos: pídele un PDF, un Word
o un texto (un informe, una carta, unos apuntes) y te lo deja debajo de la
respuesta con **Ver** y **Guardar…**. Lo que se busca va a DuckDuckGo, o al buscador que elijas en
Ajustes › Web: Tavily o Brave con tu clave, o tu propio SearXNG.
En **Ajustes › Modelos** se ven los modelos de la carpeta de modelos y el
catálogo: se bajan cuando lo pides (con pausa y para seguir luego), se
comprueban al acabar y se cargan con **Usar**. En **Ajustes › Motor y modelo** se baja e instala el motor Héctor publicado (por ahora para Windows) y se buscan sus actualizaciones. Ahí mismo se
le puede quitar la web al modelo («Usar la web: Apagado»): deja de buscar y de leer páginas. Sin Internet todo sigue funcionando; solo se pierden la búsqueda web y las actualizaciones. También se pueden dar para una sola
ejecución:

```
hex-core --runtime <ruta a helios_runtime> --model <ruta al .hnf>
```
