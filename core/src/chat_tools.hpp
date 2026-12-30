#pragma once

// Ayudantes internos de ChatSession para las herramientas: lo que se le declara
// y se le dice al modelo, `create_document`, el tamaño de las imágenes y las
// vueltas de herramientas guardadas con una respuesta. No son API pública.

#include <QJsonArray>
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "hexcore/runtime_client.hpp"
#include "hexcore/tool_calls.hpp"
#include "hexcore/web_tools.hpp"

namespace hexcore::detail {

// La declaración de `create_document`, al estilo de OpenAI.
QJsonObject documentDeclaration();
// La declaración de `create_image`.
QJsonObject imageDeclaration();
// Los párrafos del mensaje de sistema de `create_document` y `create_image`.
QString documentInstructions();
QString imageInstructions();
// Lo que se le dice al modelo cuando puede usar herramientas: la fecha, el
// párrafo de cada herramienta del mensaje (`ToolBox::instructions`) y que
// conteste en el idioma de la persona. En inglés, que es como mejor lo siguen
// los modelos; él contesta en el idioma de la persona.
QString toolInstructions(const QStringList& paragraphs);

// Una llamada a `create_document`: se comprueba y se describe lo que lleva. El
// fichero no se escribe aquí: se escribe cuando la persona lo ve o lo guarda.
// Un Excel con fórmulas mal también se crea: rechazado, un modelo pequeño decía que
// estaba hecho y la persona se quedaba sin nada. Se le pide otra vez corregido (la
// ficha lleva `wrong`: el siguiente con su nombre la sustituye) o, con `last`, que
// diga qué hay que mirar.
ToolResult createDocument(const ToolCall& call, bool last = false);

// Un tamaño que el modelo de imagen acepta: sin pasar de sus píxeles, múltiplo
// de lo que pide y de al menos 256.
QSize fitImageSize(QSize size, const ImageInfo& caps);
// Lo más grande que se pinta de una vez, sin una imagen de referencia: lo que
// anuncie el motor (`native_pixels`) o, si no lo dice, unos 2 MP. Más grande,
// el modelo repite el motivo.
qint64 freshImagePixels(const ImageInfo& caps);
// El tamaño de una imagen. En la resolución normal, los tamaños de siempre; en
// alta (unos 2 MP) y máxima (lo más que admite el modelo), la misma forma con
// más píxeles. Sin referencia (`fromReference`: se cambia la última imagen y el
// modelo la recibe), nunca más de `freshImagePixels`. Al cambiar la última
// imagen sin pedir forma, su forma (y su tamaño, si tampoco se pide resolución).
QSize imageSize(const QString& aspect, const QString& resolution, const QSize& last, ImageInfo caps,
                bool fromReference);

// Las vueltas de herramientas de una respuesta, como se guardan: una lista de
// vueltas y cada una la lista de sus llamadas, con `name`, `arguments`,
// `result` y, si se leyó una página, `url` y `title`; si se ofreció un archivo,
// `file` (`url`, `name`, `size`, `type`).
QJsonArray parseRounds(const QString& json);
// Las páginas leídas en esas vueltas, en orden: son las fuentes de la respuesta.
QVariantList roundSources(const QJsonArray& rounds);
// Las herramientas usadas en esas vueltas, por orden de primer uso: cuántas
// veces, cuánto tardaron en total y cuántas fallaron.
QVariantList roundUsage(const QJsonArray& rounds);
// Los archivos ofrecidos en esas vueltas, en orden y sin repetir. Cada uno
// lleva en «said» cuánto texto de la respuesta había ya al ofrecerlo, si había.
// Añade una ficha: la misma no se repite, y un Excel corregido sustituye al que tenía
// fórmulas mal.
void addFile(QVariantList* files, const QVariantMap& label);
QVariantList roundFiles(const QJsonArray& rounds);
// Los comandos ejecutados (`run_command`), en orden, como los enseña el chat.
QVariantList roundCommands(const QJsonArray& rounds);
// Añade una tarjeta a las de la respuesta; la del mismo tipo, sitio y día
// sustituye a la que ya había.
void addCard(QVariantList* cards, const QVariantMap& card);
// Las tarjetas que dejaron las llamadas de esas vueltas.
QVariantList roundCards(const QJsonArray& rounds);
// Esas vueltas como mensajes para la plantilla: el del modelo con sus llamadas
// y detrás la respuesta de cada una. Los ids son siempre los mismos para las
// mismas vueltas, así que el prompt no cambia al reabrir la conversación.
// El mensaje del modelo lleva lo que razonó antes de llamar (`reasoning_content`):
// así no pierde el plan entre una vuelta y la siguiente. En el historial solo se
// le da si su plantilla lo conserva (`buildTurnPrompt`).
// `current`: es el mensaje en curso, y lleva además, como su texto, lo que ya le
// escribió a la persona (`said`): sin ello lo volvía a escribir entero detrás
// («Te lo envío ahora:» y otra vez todo). En el historial no, que ya está en la
// respuesta final, que lo lleva delante.
QJsonArray roundMessages(const QJsonArray& rounds, bool current = false);

}
