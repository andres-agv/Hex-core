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

// Lee la respuesta del modelo: `{"facts":[{op, subject, attribute, value,
// sentence, quote, explicit}]}`. Tolera texto o ``` alrededor del JSON.
Extraction parseExtraction(const QString& answer);

// Si el mensaje parece pedir que se recuerde algo («recuerda que…», «apunta
// que…», «no olvides…», «remember that…»). En la fase 1 solo se extrae de
// estos: lo demás sería un candidato, y los candidatos llegan en la fase 2.
bool asksToRemember(const QString& personMessage);

}
