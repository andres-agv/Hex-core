# Mesa de trabajo (diseño; fases 1, 2 y 3 hechas)

Una mesa de ficheros de texto, en el modo chat y, desde el 2027-01-01, también en el
agente (ver «En el modo agente»). Le pasas los documentos,
se quedan a mano mientras hablas, y el modelo los lee, cambia solo el trozo
que hace falta (dejando copia de lo anterior) y crea otros nuevos. Pensada
para libros, documentación, apuntes, guiones o informes.

## Qué ve la persona

**Escritorio.** En el panel lateral, una pestaña fija «Mesa» con la lista de
ficheros: nombre con su extensión (`capitulo-03.md`), tamaño en palabras y
cuándo cambió. Botón «+» para añadir desde el disco, y también se pueden
arrastrar. Al pulsar un fichero se abre en su propia pestaña (la vista de texto
que ya existe). Quitarlo de la mesa no lo borra del disco.

**Móvil.** Un botón con la hoja, a la derecha del todo de la cabecera, abre
la lista en un cajón por la derecha. Al pulsar un fichero se abre a pantalla
completa, con márgenes de móvil; «atrás» vuelve al cajón. Desde el cajón se
suben ficheros del móvil, que quedan en el PC junto a los demás (con la mesa
vacía, en Documentos/Hex).

**En el chat**, cada cambio del modelo sale como una tarjeta pequeña: fichero,
qué quitó y qué puso (lo justo, no el capítulo entero), y «Deshacer». En el
panel, la pestaña de ese fichero salta al trozo cambiado y lo marca un momento.

## Cómo trabaja el modelo

No se le mete ningún documento entero en el contexto. Recibe solo el índice de
la mesa: nombres, palabras y los títulos de cada fichero (los `#` del
Markdown, que en un libro son los capítulos y escenas). Con eso sabe dónde está
cada cosa y lee lo que necesita. Así cabe un libro entero con modelos de 9B.
El índice va con el mensaje en el que se envió y se queda en él; solo se manda
otro cuando la mesa cambia, para que el motor no tenga que volver a leer el
turno anterior.

Herramientas (solo en modo chat y desde que la mesa tiene algo; si se vacía, se
quedan hasta que acaba la conversación):

- `desk_read(file, section | from_line/to_line | find)`: lee una sección por
  su título, un tramo de líneas o las líneas con una palabra, con los números
  de línea delante.
- `desk_edit(file, old_text, new_text)`: cambia un tramo. `old_text` tiene
  que estar en el fichero **una sola vez**; si no aparece, o aparece varias,
  no toca nada y le devuelve los trozos parecidos para que lo intente bien.
  Para un pasaje largo, `old_text` son sus primeras palabras y `old_end` las
  últimas: copiarlo entero era tanto que el modelo señalaba solo el principio,
  escribía la escena completa y la vieja se quedaba debajo (2026-12-23). Si el
  resultado repite un pasaje que antes no estaba repetido (`newlyRepeated`), no
  se escribe y se le explica; lo mismo en `desk_write` y `desk_create`. En código
  no se mira.
  Con `old_text` vacío añade al final. Para un trozo, no se reescribe el
  fichero entero.
- `desk_write(file, content)`: lo reescribe entero, solo cuando la persona
  pide rehacer casi todo. No copia el texto viejo, así que cuesta la mitad que
  un `desk_edit` del documento entero (2026-12-21: con Qwen4 un documento de
  8,6 KB no cabía y la llamada se cortó). Se guarda la versión y sale la misma
  ficha de cambio, con Deshacer.
- `desk_create(name, content)`: un fichero nuevo junto a los otros, que entra
  en la mesa.
- `update_plan`: el del agente, explicado para documentos, para las tareas de
  varios pasos (repasar todos los capítulos).

Solo puede escribir en ficheros que estén en la mesa. No hay herramienta de
borrar.

Una llamada larga llega en varios tramos. Si un tramo se corta a media
llamada, el turno sigue hasta cerrarla con su propio tope (24 tramos, no los 4
de una respuesta) y el del contexto. Una llamada a medias nunca se ejecuta: si
ni así se acaba, el fichero se queda como estaba, la nota del mensaje dice qué
cambio quedó a medias y el modelo lo ve en la conversación, para hacerlo por
partes.

## Respaldo

Antes de cada cambio, la versión anterior se copia a
`desk-history/`, junto al fichero de conversaciones. Se guardan las últimas
50 de cada fichero. «Deshacer» en la tarjeta vuelve a la anterior; en el
panel, «Versiones» lista todas y deja recuperar cualquiera. Si cambiaste el
fichero por fuera, el trozo que busca el modelo ya no está tal cual y no se
escribe nada: se le enseña lo que hay para que vuelva a leer.

## Formatos

- `.md` y `.txt`: se trabajan tal cual, en su sitio.
- `.docx` (fase 2; hoy no entra en la mesa): no se toca el original. Se abre una copia de trabajo en `.md`
  junto a él, y «Exportar a Word» la vuelve a sacar (el escritor de Word ya
  existe). Editar el Word con sus estilos sale mal con cualquier modelo.
- PDF: solo lectura.

## Dónde se guarda

Los ficheros se quedan donde estén (la carpeta de tu libro). La conversación
guarda la lista en una tabla nueva `desk_files(conversation_id, position, path)`.
Los documentos nuevos van a la misma carpeta que el primero de la mesa, o a
Documentos/Hex si la mesa está vacía.

## Por fases

1. **Núcleo**: tabla, herramientas, respaldo e índice en el turno, con
   pruebas con el runtime falso (el cambio único, el texto repetido, el que no
   está, el fichero cambiado por fuera, deshacer).
2. **Escritorio**: pestaña Mesa, tarjeta del cambio con Deshacer, Versiones.
3. **Móvil**: lista y lector en `phone.html` y su API.
4. **Más adelante**: escribir a mano en el panel.

## En el modo agente

La misma mesa, con lo que cambia para trabajar en un proyecto del ordenador:

- Se llena sola con lo que crea `create_file`, y con `desk_add` (un fichero o la
  carpeta de un proyecto), que pide permiso una vez.
- Un proyecto de más de 100 ficheros se abre entero con ese permiso: se ponen los de
  fuera y los demás entran cuando los nombra. El modelo recibe un mapa de las carpetas.
- Lo que está en ella lo cambia con `desk_edit` sin preguntar, con su versión y su
  «Deshacer». Lo que cambie con un comando se ve al día, pero sin «Deshacer».
- El plan y las notas van a `HEX.md`, en la carpeta del proyecto. Al compactar, al
  reabrir y en otra conversación sobre ese proyecto, el modelo vuelve a recibirlo.
