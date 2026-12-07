#include "hexcore/memory/extraction.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace hexcore::memory {

namespace {

// En inglés, que es como mejor lo siguen los modelos. Los ejemplos son de otra
// persona y trabajados enteros (en Hexos, un ejemplo con «<marcadores>» se
// copiaba tal cual), en dos idiomas. Pedir «en el idioma de la persona» no
// funcionó: el Qwen 3.5 9B contestaba siempre en español y el E4B mezclaba.
// Así que lo que se valida contra el mensaje (sujeto, valor, cita) se copia
// de él, y lo demás (atributo y frase) va siempre en inglés, como el resto de
// instrucciones; el modelo contesta en el idioma de la persona, y
// Configuración enseña la cita, que son sus palabras.
const char* kInstructions =
    "You extract durable personal facts that the PERSON states about themselves or about the people, pets, "
    "places and projects in their life. Reply with JSON only, no other text:\n"
    "{\"facts\":[{\"op\":\"add\" or \"correct\",\"subject\":\"...\",\"attribute\":\"...\",\"value\":\"...\","
    "\"sentence\":\"...\",\"quote\":\"...\",\"explicit\":true or false}]}\n"
    "\n"
    "Rules:\n"
    "- \"quote\" is copied exactly from the person's message: one sentence or part of one.\n"
    "- \"value\" is the fact itself (a name, a place, a job...) and its words must appear in the quote.\n"
    "- \"subject\" is who or what the fact is about: \"me\" for the person; otherwise copy the word exactly as "
    "it is written in the quote, without translating it.\n"
    "- \"attribute\" is what kind of fact it is, in one or two English words (\"name\", \"city\", \"job\").\n"
    "- \"sentence\" states the fact in English, in the third person (\"Their...\", \"They...\"), keeping any "
    "negation.\n"
    "- \"explicit\" is true only if the person asks to remember it (\"remember that\", \"recuerda que\", "
    "\"apunta que\", \"don't forget\").\n"
    "- \"op\" is \"correct\" when the person says something changed or was wrong (\"now I...\", \"no longer\", "
    "\"ya no\", \"ahora\", \"me equivoqué\").\n"
    "- Skip questions, greetings, requests for tasks, opinions about the moment and plans for today.\n"
    "- At most 3 facts. Most messages contain none: then reply {\"facts\":[]}.\n"
    "\n"
    "Example. Message: \"Mañana tengo examen. Recuerda que mi hermana Lucía vive en Oviedo.\"\n"
    "Reply: {\"facts\":[{\"op\":\"add\",\"subject\":\"hermana\",\"attribute\":\"city\",\"value\":\"Oviedo\","
    "\"sentence\":\"Their sister Lucía lives in Oviedo\",\"quote\":\"mi hermana Lucía vive en Oviedo\","
    "\"explicit\":true}]}\n"
    "\n"
    "Example. Message: \"Remember that my dog is called Max. What should I cook tonight?\"\n"
    "Reply: {\"facts\":[{\"op\":\"add\",\"subject\":\"dog\",\"attribute\":\"name\",\"value\":\"Max\","
    "\"sentence\":\"Their dog is called Max\",\"quote\":\"my dog is called Max\",\"explicit\":true}]}";

// El JSON de dentro de la respuesta: desde la primera llave hasta la última.
QString jsonPart(const QString& answer) {
    const qsizetype open = answer.indexOf(QLatin1Char('{'));
    const qsizetype close = answer.lastIndexOf(QLatin1Char('}'));
    return open >= 0 && close > open ? answer.mid(open, close - open + 1) : QString();
}

}

QJsonArray extractionMessages(const QString& personMessage) {
    return {
        QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                    {QStringLiteral("content"), QString::fromUtf8(kInstructions)}},
        QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                    {QStringLiteral("content"), QStringLiteral("Message: \"") + personMessage.trimmed() +
                                                    QStringLiteral("\"\nReply with the JSON only.")}},
    };
}

Extraction parseExtraction(const QString& answer) {
    Extraction out;
    const QString json = jsonPart(answer);
    if (json.isEmpty()) {
        out.error = QStringLiteral("no JSON in the answer");
        return out;
    }
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        out.error = QStringLiteral("invalid JSON: ") + error.errorString();
        return out;
    }
    const QJsonValue facts = doc.object().value(QStringLiteral("facts"));
    if (!facts.isArray()) {
        out.error = QStringLiteral("no facts list");
        return out;
    }
    out.ok = true;
    for (const QJsonValue& entry : facts.toArray()) {
        const QJsonObject o = entry.toObject();
        const QString op = o.value(QStringLiteral("op")).toString(QStringLiteral("add"));
        Proposal p;
        p.subject = o.value(QStringLiteral("subject")).toString();
        p.attribute = o.value(QStringLiteral("attribute")).toString();
        p.value = o.value(QStringLiteral("value")).toString();
        p.sentence = o.value(QStringLiteral("sentence")).toString();
        p.quote = o.value(QStringLiteral("quote")).toString();
        p.explicitRequest = o.value(QStringLiteral("explicit")).toBool();
        p.correction = op == QLatin1String("correct");
        const bool shaped = entry.isObject() && (op == QLatin1String("add") || p.correction) &&
                            !p.subject.isEmpty() && !p.attribute.isEmpty() && !p.value.isEmpty() &&
                            !p.sentence.isEmpty() && !p.quote.isEmpty();
        if (!shaped || out.proposals.size() >= kMaxProposals) {
            ++out.skipped;
            continue;
        }
        out.proposals.append(p);
    }
    return out;
}

bool asksToRemember(const QString& personMessage) {
    static const char* const kPhrases[] = {
        "recuerda", "recuerdalo", "recuerdame", "acuerdate", "apunta", "apuntate", "apuntalo", "anota", "anotalo",
        "no olvides", "no te olvides", "guarda en memoria", "guarda en tu memoria", "guardalo en memoria",
        "remember", "dont forget", "do not forget", "keep in mind", "make a note", "note that", "memorize",
        "memorise",
    };
    const QString text = QLatin1Char(' ') + normalize(personMessage) + QLatin1Char(' ');
    for (const char* phrase : kPhrases)
        if (text.contains(QLatin1Char(' ') + QLatin1String(phrase) + QLatin1Char(' ')))
            return true;
    return false;
}

}
