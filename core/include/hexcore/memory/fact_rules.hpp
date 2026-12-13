#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>
#include <QStringList>

// Las reglas que deciden si un hecho propuesto se sostiene con lo que dijo la
// persona. Funciones puras: sin almacén, sin motor, sin Qt Sql.
//
// Vienen de HERA (hexos-core/hera/src/hera_store.c, validación y duplicados) y
// de los fallos del experimento de memoria dentro del motor: un resumen que
// copió un capítulo entero, una oferta del modelo que acabó en el diario y
// datos inventados («se llama Ana y vive en Bilbao») con el perfil vacío.
namespace hexcore::memory {

// Texto para comparar: minúsculas, sin acentos, sin signos y con un solo
// espacio entre palabras. «¡Mi PERRO se llama Byté!» → «mi perro se llama byte».
QString normalize(const QString& text);

// Las palabras de un texto ya normalizado.
QStringList words(const QString& normalized);

// Parte un mensaje en frases: por . ! ? ; y saltos de línea, sin romper
// abreviaturas sencillas ni números con punto (3.5). Cada frase, recortada.
QStringList sentences(const QString& text);

// La frase (de `sentences(message)`) que contiene `quote`, ya comparadas
// normalizadas; -1 si ninguna la contiene entera.
int sentenceContaining(const QStringList& messageSentences, const QString& quote);

// Si un texto normalizado niega: «no», «nunca», «ni», «sin», «jamás», «ya no»,
// «tampoco» y sus equivalentes en inglés («not», «never», «no longer», «n't»…).
bool negates(const QString& normalized);

// Lo que se propone, antes de ser un `Fact`.
struct Proposal {
    QString subject;
    QString attribute;
    QString value;
    QString sentence;  // la que se guarda: literal, de la persona (`literalSentence`)
    QString quote;     // copiada del mensaje de la persona
    bool explicitRequest = false;  // la persona pidió recordarlo
    bool correction = false;       // dice que algo cambió
};

// Límites de forma.
constexpr int kMaxKeyPart = 30;
constexpr int kMaxValue = 200;
constexpr int kMaxSentence = 200;

// Clave en minúsculas, sin acentos, palabras unidas con «_»; vacía si no vale
// (vacía, demasiado larga o con algo que no sea letra, número o «_»).
QString normalizeKeyPart(const QString& part);
// El sujeto como clave: `normalizeKeyPart`, y la propia persona siempre «yo»
// (el modelo puede decir «me», «I», «user»…).
QString subjectKey(const QString& subject);

// Comprueba la forma y que se sostiene con `message`, lo que escribió la
// persona en ese turno. No mira duplicados ni lo vigente: eso es `judge`.
Verdict checkAgainstMessage(const Proposal& proposal, const QString& message);

// Una corrección sobre una clave con varios vigentes (dos hermanas, cada una
// con su ciudad): a cuál de ellos corrige. Si solo hay uno, ese. Si hay
// varios, el que el mensaje señala: aquel del que más palabras propias (las
// que no comparte con los demás ni con el valor nuevo) aparecen en él, como
// el nombre de la hermana o la ciudad que deja. Sin uno claro, 0: no se
// sustituye a ninguno y el nuevo convive con ellos.
qint64 correctedFact(const Proposal& proposal, const QString& message, const QList<Fact>& current);

// Lo que ya hay guardado y cuenta para decidir: hechos vigentes y candidatos.
// Devuelve el veredicto final. Una clave (sujeto, atributo) puede tener
// varios vigentes: «hermana» no es una persona, y quien tiene dos guarda el
// nombre de cada una. Un valor distinto convive con lo que hay; solo una
// corrección sustituye. `current`, si se da, recibe el id del vigente al que
// sustituye (`correctedFact`; 0 si no sustituye a ninguno).
Verdict judge(const Proposal& proposal, const QString& message, const QList<Fact>& known,
              qint64* current = nullptr);

}
