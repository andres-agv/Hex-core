#pragma once

#include "hexcore/memory/fact_rules.hpp"

#include <QJsonArray>
#include <QList>
#include <QString>

// El extractor: qué se le pide al modelo para sacar hechos de un mensaje de la
// persona y cómo se lee lo que contesta. Funciones puras. Lo que diga el
// modelo es solo una propuesta: `MemoryStore::propose` la juzga contra el
// mensaje antes de guardar nada.
namespace hexcore::memory {

// Como mucho, cuántas operaciones se toman de una respuesta.
constexpr int kMaxProposals = 3;

// Los mensajes para la plantilla (sistema e instrucción) para extraer de
// `personMessage`, lo que escribió la persona en un turno. Solo su mensaje: lo
// del modelo nunca es fuente (en el experimento antiguo, una oferta del modelo
// acabó en el diario).
QJsonArray extractionMessages(const QString& personMessage);

struct Extraction {
    bool ok = false;         // la respuesta era el JSON pedido
    QString error;           // si no, por qué
    QList<Proposal> proposals;
    int skipped = 0;         // entradas con forma mala que se ignoraron
};

// Lee la respuesta del modelo: `{"facts":[{subject, attribute, value, quote,
// correct?}]}`. Tolera texto o ``` alrededor del JSON. La frase y si se pidió
// recordar no vienen del modelo: los pone quien llama.
Extraction parseExtraction(const QString& answer);

// La frase que se guarda, siempre literal (palabras de la persona, en su
// idioma): la cita si nombra al sujeto; si no («vive en Gijón»), la frase
// entera del mensaje donde está, que sí lo nombra (las reglas lo exigen).
QString literalSentence(const Proposal& proposal, const QString& message);

// Si el mensaje parece pedir que se recuerde algo («recuerda que…», «apunta
// que…», «no olvides…», «remember that…»). En la fase 1 solo se extrae de
// estos: lo demás sería un candidato, y los candidatos llegan en la fase 2.
bool asksToRemember(const QString& personMessage);

// Si el mensaje pide un documento o un fichero («en un documento», «hazme un
// PDF», «a note file»…). Con eso, aunque diga «apunta», crear el documento es
// lo que quiere.
bool asksForDocument(const QString& personMessage);

}
