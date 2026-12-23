#include "hexcore/memory/extraction.hpp"

#include "hexcore/memory/person_requests.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace hexcore::memory {

namespace {

// En inglés, que es como mejor lo siguen los modelos. Corto a propósito: cada
// token que escribe cuenta (con el 26B, a 9 tok/s, el JSON de ocho campos
// tardaba 16-18 s). Solo lo que se valida contra el mensaje, copiado de él:
// sujeto, valor y cita; el atributo, en inglés, para la clave. Si pidió
// recordarlo lo decide el código (`asksToRemember`), no el modelo, y la
// frase que se guarda es literal (`literalSentence`). Pedir «en el idioma de
// la persona» no funcionó (el Qwen 3.5 9B contestaba en español a todo), así
// que nada se traduce. Los ejemplos, de otra persona y enteros (en Hexos, un
// ejemplo con «<marcadores>» se copiaba tal cual), en dos idiomas.
const char* kInstructions =
    "Extract durable personal facts that the PERSON states about themselves or about the people, pets, places "
    "and projects in their life. Reply with compact JSON only:\n"
    "{\"facts\":[{\"subject\":\"...\",\"attribute\":\"...\",\"value\":\"...\",\"quote\":\"...\"}]}\n"
    "Rules:\n"
    "- quote: copied exactly from the message, the shortest part that contains the subject and the value.\n"
    "- value: the fact itself (a name, a place, a job); its words appear in the quote.\n"
    "- subject: \"me\" for the person; otherwise the word exactly as written in the quote, not translated.\n"
    "- attribute: one or two English words (name, city, job, age).\n"
    "- Add \"correct\":true only when they say something changed or was wrong.\n"
    "- Skip questions, greetings, tasks, passing moods and plans for today. At most 3 facts; usually none: "
    "{\"facts\":[]}.\n"
    "Message: \"Mañana tengo examen. Recuerda que mi hermana Lucía vive en Oviedo.\"\n"
    "{\"facts\":[{\"subject\":\"hermana\",\"attribute\":\"city\",\"value\":\"Oviedo\","
    "\"quote\":\"mi hermana Lucía vive en Oviedo\"}]}\n"
    "Message: \"Remember that my dog is called Max. I'm no longer a plumber, now I'm an electrician.\"\n"
    "{\"facts\":[{\"subject\":\"dog\",\"attribute\":\"name\",\"value\":\"Max\",\"quote\":\"my dog is called Max\"},"
    "{\"subject\":\"me\",\"attribute\":\"job\",\"value\":\"electrician\",\"quote\":\"now I'm an electrician\","
    "\"correct\":true}]}";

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
        // `op` era el formato anterior; se sigue entendiendo.
        const QString op = o.value(QStringLiteral("op")).toString(QStringLiteral("add"));
        Proposal p;
        p.subject = o.value(QStringLiteral("subject")).toString();
        p.attribute = o.value(QStringLiteral("attribute")).toString();
        p.value = o.value(QStringLiteral("value")).toString();
        p.sentence = o.value(QStringLiteral("sentence")).toString();
        p.quote = o.value(QStringLiteral("quote")).toString();
        p.correction = o.value(QStringLiteral("correct")).toBool() || op == QLatin1String("correct");
        const bool shaped = entry.isObject() && (op == QLatin1String("add") || op == QLatin1String("correct")) &&
                            !p.subject.isEmpty() && !p.attribute.isEmpty() && !p.value.isEmpty() &&
                            !p.quote.isEmpty();
        if (!shaped || out.proposals.size() >= kMaxProposals) {
            ++out.skipped;
            continue;
        }
        out.proposals.append(p);
    }
    return out;
}

QString literalSentence(const Proposal& proposal, const QString& message) {
    const QString quote = proposal.quote.trimmed();
    if (subjectKey(proposal.subject) == QLatin1String("yo"))
        return quote;
    const QStringList quoteWords = words(normalize(quote));
    bool named = true;
    for (const QString& part : words(normalize(QString(proposal.subject).replace(QLatin1Char('_'), QLatin1Char(' ')))))
        named = named && quoteWords.contains(part);
    if (named)
        return quote;
    const QStringList parts = sentences(message);
    const int at = sentenceContaining(parts, quote);
    if (at < 0)
        return quote;
    const QString whole = parts.at(at).trimmed();
    return whole.size() <= kMaxSentence ? whole : quote;
}

bool asksToRemember(const QString& personMessage) {
    static const char* const kPhrases[] = {
        "recuerda", "recuerdalo", "recuerdame", "acuerdate", "apunta", "apuntate", "apuntalo", "anota", "anotalo",
        "no olvides", "no te olvides", "nunca olvides", "no lo olvides", "no se te olvide", "no se te olviden",
        "quiero que recuerdes", "necesito que recuerdes", "quiero que te acuerdes", "puedes recordar que",
        "podrias recordar que", "guarda en memoria", "guarda en tu memoria", "guarda en la memoria",
        "guardalo en memoria", "guardalo en tu memoria", "guardalo en la memoria",
        "remember", "dont forget", "do not forget", "make a note", "note that", "memorize", "memorise",
        "save to memory", "save to your memory", "save in your memory", "save it to memory",
        "save it to your memory", "save this to memory", "save this to your memory", "save that to memory",
        "save that to your memory",
    };
    const QString text = QLatin1Char(' ') + normalize(personMessage) + QLatin1Char(' ');
    for (const char* phrase : kPhrases)
        if (text.contains(QLatin1Char(' ') + QLatin1String(phrase) + QLatin1Char(' ')))
            return true;
    return asksInPassing(personMessage);
}

bool asksForDocument(const QString& personMessage) {
    static const char* const kPhrases[] = {
        "documento", "documentos", "archivo", "fichero", "pdf", "word", "docx", "txt", "markdown",
        "una nota", "la nota", "nueva nota", "nota nueva", "mis notas",
        "document", "documents", "file", "a note file", "new note", "my notes", "write a note",
    };
    const QString text = QLatin1Char(' ') + normalize(personMessage) + QLatin1Char(' ');
    for (const char* phrase : kPhrases)
        if (text.contains(QLatin1Char(' ') + QLatin1String(phrase) + QLatin1Char(' ')))
            return true;
    return false;
}

}
