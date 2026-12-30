#pragma once

// Ayudantes internos de ChatSession para los mensajes: cómo se lleva un mensaje
// (`chatMessage`), cómo lo ve una vista (las etiquetas) y cómo se le da al
// modelo (`forTemplate`, `forEngine`). No son API pública: viven en `core/src/`.

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace hexcore::detail {

// El título de una conversación: el principio de su primer mensaje, en una línea.
QString titleFor(const QString& firstMessage);

// Un mensaje de la conversación tal como se lleva aquí: el texto en `content` y,
// si lo acompañan imágenes, las rutas de sus ficheros en `images`. Los documentos
// adjuntos van en `documents`, cada uno con `name`, `text` y `truncated`.
QJsonObject chatMessage(const QString& role, const QString& content, const QStringList& images = {},
                        const QJsonArray& documents = {});
// Una respuesta además puede llevar lo que razonó (`reasoning_content`) y, guardada,
// el `id` de su mensaje; ni uno ni otro llegan tal cual al motor (`forTemplate`,
// `forEngine`, `buildTurnPrompt`).
// Con `url` es una fuente de la web, y `name` su título.
QJsonObject documentEntry(const QString& name, const QString& text, bool truncated, const QString& url = {});

// Los documentos de un mensaje como los ve una vista: nombre y si se recortó.
QVariantList documentLabels(const QJsonArray& documents);
// Una fuente de la web como la ve una vista.
QVariantMap sourceLabel(const QString& title, const QString& url);
// Las fuentes de la web de un mensaje guardado con el método anterior a las
// herramientas: iban como documentos con `url` del mensaje de la persona.
QVariantList sourceLabels(const QJsonArray& documents);
// Un archivo ofrecido a la persona como lo ve una vista.
QVariantMap fileLabel(const QJsonObject& file);
// Un documento creado por el modelo como lo ve una vista: como un archivo
// ofrecido, con `document` y lo necesario para escribirlo. Su `url` no es una
// dirección: es lo que lo distingue (y lo que usan las notas de «guardado en…»).
QVariantMap documentLabel(const QJsonObject& document);

// Lo que ocupan los documentos de un mensaje, en caracteres.
qsizetype documentChars(const QJsonValue& message);
QStringList imagesOf(const QJsonValue& message);
int imagesIn(const QJsonArray& messages);
// Los mensajes como los espera una plantilla de chat: el contenido es texto o,
// con imágenes, una lista de partes con las imágenes delante. Dónde va cada
// marcador y cuál es lo decide la plantilla del modelo.
QJsonArray forTemplate(const QJsonArray& messages);
// Los mensajes para que formatee el motor: solo papel y texto.
QJsonArray forEngine(const QJsonArray& messages);
// El mensaje con lo que la app pone detrás de lo escrito (el índice de la mesa,
// sus notas), en `app`. Con eso entra también al historial: si en el turno
// siguiente llegara sin ello, el motor tendría que volver a leer desde ahí.
// La nota con la que se guarda un aviso de la aplicación (`ChatSession::sendNotice`):
// va como mensaje de la persona, y con ella se sabe que no lo es.
inline constexpr QLatin1String kNoticeNote("watcher");

QJsonObject withAppText(QJsonObject message, const QStringList& added);

// Una ruta o una URL `file:`, como ruta.
QString localPath(const QString& pathOrUrl);

}
