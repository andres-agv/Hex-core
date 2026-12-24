#pragma once

#include <QDateTime>
#include <QString>

namespace hexcore {

// Un trozo de una conversación guardada: lo que dijo la persona y lo que se le
// contestó. Lo da `ConversationStore` y lo lee la memoria (`recall`).
struct PastTalk {
    qint64 conversation = 0;
    QString title;
    QDateTime opened;       // cuándo empezó la conversación
    qint64 opening = 0;     // su primer mensaje, del que suele salir el título
    QDateTime when;         // cuándo se dijo esto
    qint64 question = 0;    // el mensaje de la persona
    qint64 answer = 0;      // el que lo contesta; 0 si no hay
    QString asked;
    QString answered;
};

// Dónde está un mensaje guardado.
struct MessagePlace {
    qint64 message = 0;
    qint64 conversation = 0;
};

// Dónde se busca. Una fecha sin valor no limita; `to` no entra.
struct TalkFilter {
    QDateTime from;
    QDateTime to;
    qint64 except = 0;      // la conversación en la que se está
    int limit = 60;
};

}
