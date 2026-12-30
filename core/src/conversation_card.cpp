#include "conversation_card.hpp"

#include <QJsonDocument>
#include <QSet>

#include <utility>

#include "chat_messages.hpp"
#include "hexcore/thinking.hpp"
#include "hexcore/tool_calls.hpp"

namespace hexcore::detail {

namespace {
// Menos que esto no resume nada: «claro», «entendido».
const int kShortestCard = 40;

// Lo que se le quita a un texto en medio de un resumen se dice.
const char* const kCut = " [… cut …]";

// Medidos en tres recortes seguidos (2026-12-29): al cambiarlos, medir otra vez.
const char* const kFirst =
    R"([La aplicación va a quitar los mensajes más antiguos para hacer sitio. Escribe ahora la ficha de la conversación: será lo único que recuerdes de ellos. No contestes a nada más.]
Usa estos apartados y deja fuera el que esté vacío:
## Qué estamos haciendo
## Cómo quiere la persona que le hable y que escriba
## Decisiones que valen ahora (si algo cambió, solo lo último y, entre paréntesis, lo que había antes)
## Lo descartado y por qué
## Datos exactos (nombres, direcciones, teléfonos, precios, fechas, referencias: copiados tal cual)
## Pendiente (de quién y para cuándo)
Frases cortas. No inventes ni supongas. No resumas los textos largos que tú escribiste: di solo de qué iban en una línea.)";
// Va detrás de la primera cuando ya hay una ficha.
const char* const kUpdate =
    "\nYa hay una ficha al principio: actualízala con lo hablado después. Conserva lo que siga valiendo, cambia lo que "
    "haya cambiado y quita de pendientes lo hecho.";
const char* const kShorter = "\nMuy breve: 400 palabras como mucho en total.";

// Lo mismo para quien no escribe en español: con la petición en español la ficha
// salía en español aunque se pidiera en otro idioma, y desde ahí el modelo
// contestaba en español a quien le escribía en inglés (Qwen 3.5 9B, 2026-12-30).
const char* const kFirstAny =
    R"([The application is about to remove the oldest messages to make room. Write the card of this conversation now: it will be the only thing you remember of them. Do not answer anything else.]
Write it in the language the person writes in, headings included. Use these sections and leave out any that is empty:
## What we are doing
## How the person wants me to speak and write
## Decisions that hold now (if something changed, only the latest and, in brackets, what it was before)
## What was discarded and why
## Exact data (names, addresses, phone numbers, prices, dates, references: copied literally)
## Pending (whose and by when)
Short sentences. Do not invent or assume anything. Do not sum up the long texts you wrote: just say in one line what they were about.)";
const char* const kUpdateAny =
    "\nThere is already a card at the beginning: bring it up to date with what was said after it. Keep what still holds, "
    "change what has changed and take what is done out of the pending section.";
const char* const kShorterAny = "\nVery brief: at most 400 words in total.";
}

bool writesSpanish(const QJsonArray& history) {
    // Palabras corrientes que casi no salen en los otros idiomas.
    static const QSet<QString> spanish = {
        QStringLiteral("el"), QStringLiteral("los"), QStringLiteral("las"), QStringLiteral("y"), QStringLiteral("una"),
        QStringLiteral("del"), QStringLiteral("con"), QStringLiteral("pero"), QStringLiteral("más"), QStringLiteral("esto"),
        QStringLiteral("eso"), QStringLiteral("está"), QStringLiteral("hay"), QStringLiteral("muy"), QStringLiteral("cómo"),
        QStringLiteral("qué"), QStringLiteral("hola"), QStringLiteral("gracias"), QStringLiteral("ahora"), QStringLiteral("quiero")};
    static const QSet<QString> others = {
        QStringLiteral("the"), QStringLiteral("and"), QStringLiteral("of"), QStringLiteral("to"), QStringLiteral("is"),
        QStringLiteral("it"), QStringLiteral("my"), QStringLiteral("you"), QStringLiteral("what"), QStringLiteral("this"),
        QStringLiteral("não"), QStringLiteral("uma"), QStringLiteral("os"), QStringLiteral("com"), QStringLiteral("você"),
        QStringLiteral("é"), QStringLiteral("le"), QStringLiteral("les"), QStringLiteral("et"), QStringLiteral("des"),
        QStringLiteral("est"), QStringLiteral("che"), QStringLiteral("il"), QStringLiteral("di"), QStringLiteral("per"),
        QStringLiteral("amb"), QStringLiteral("els"), QStringLiteral("und"), QStringLiteral("der"), QStringLiteral("die"),
        QStringLiteral("ist")};
    int yes = 0, no = 0;
    for (const QJsonValue& message : history) {
        if (message[QLatin1String("role")].toString() != QLatin1String("user"))
            continue;
        // De cada mensaje, el principio: detrás suele ir lo pegado.
        const QString text = message[QLatin1String("content")].toString().left(400).toLower();
        QString word;
        for (qsizetype i = 0; i <= text.size(); ++i) {
            if (i < text.size() && text.at(i).isLetter()) {
                word += text.at(i);
                continue;
            }
            yes += spanish.contains(word);
            no += others.contains(word);
            word.clear();
        }
        yes += int(text.count(QChar(0x00BF)) + text.count(QChar(0x00F1)));  // ¿ y ñ
    }
    return yes > no;
}

QString cardRequest(bool spanish, bool update, bool shorter) {
    // En Windows el texto en crudo puede traer los saltos de línea del fichero.
    QString text = QString::fromUtf8(spanish ? kFirst : kFirstAny).remove(QLatin1Char('\r'));
    if (update)
        text += QString::fromUtf8(spanish ? kUpdate : kUpdateAny);
    if (shorter)
        text += QString::fromUtf8(spanish ? kShorter : kShorterAny);
    return text;
}

QString cardNote(const QString& card) {
    return QStringLiteral("The earlier messages of this conversation are no longer shown. These are your own notes "
                          "about them: go on from here as if you remembered them, without mentioning the notes.\n"
                          "<conversation_notes>\n") +
           card + QStringLiteral("\n</conversation_notes>");
}

QJsonArray shortenedTo(QJsonArray messages, qsizetype chars) {
    const QString cut = QString::fromUtf8(kCut);
    const auto total = [&] {
        qsizetype sum = 0;
        for (const QJsonValue& message : std::as_const(messages))
            sum += message[QLatin1String("content")].toString().size() +
                   QJsonDocument(message[QLatin1String("tool_calls")].toArray()).toJson(QJsonDocument::Compact).size() + 16;
        return sum;
    };
    // Los documentos van dentro del texto desde aquí: se cortan con él.
    messages = forTemplate(withoutImages(messages));
    for (const int most : {8000, 4000, 2000, 1000, 500, 200, 80}) {
        if (total() <= chars)
            break;
        for (qsizetype i = 0; i < messages.size(); ++i) {
            QJsonObject message = messages.at(i).toObject();
            message.remove(QStringLiteral("reasoning_content"));
            if (const QString text = message.value(QStringLiteral("content")).toString(); text.size() > most + cut.size())
                message.insert(QStringLiteral("content"), text.left(most) + cut);
            // También los argumentos: un documento entero puede ir en ellos.
            QJsonArray calls = message.value(QStringLiteral("tool_calls")).toArray();
            for (qsizetype c = 0; c < calls.size(); ++c) {
                QJsonObject call = calls.at(c).toObject();
                QJsonObject function = call.value(QStringLiteral("function")).toObject();
                QJsonObject arguments = function.value(QStringLiteral("arguments")).toObject();
                for (auto it = arguments.begin(); it != arguments.end(); ++it)
                    if (it.value().isString() ? it.value().toString().size() > most + cut.size()
                                              : QJsonDocument(QJsonArray{it.value()}).toJson(QJsonDocument::Compact).size() > most)
                        it.value() = it.value().toString().left(most) + cut;
                function.insert(QStringLiteral("arguments"), arguments);
                call.insert(QStringLiteral("function"), function);
                calls.replace(c, call);
            }
            if (!calls.isEmpty())
                message.insert(QStringLiteral("tool_calls"), calls);
            messages.replace(i, message);
        }
    }
    return messages;
}

QJsonArray withoutImages(QJsonArray messages) {
    for (qsizetype i = 0; i < messages.size(); ++i) {
        QJsonObject message = messages.at(i).toObject();
        const qsizetype images = message.take(QStringLiteral("images")).toArray().size();
        if (images == 0)
            continue;
        message.insert(QStringLiteral("content"),
                       QStringLiteral("[%1 image(s) attached]\n").arg(images) +
                           message.value(QStringLiteral("content")).toString());
        messages.replace(i, message);
    }
    return messages;
}

CardTurn::CardTurn(RuntimeClient& runtime, QObject* parent) : QObject(parent), m_runtime(runtime) {
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // Se canceló antes de que el motor lo activara: la cancelación se envía ahora.
        if (m_cancelled.removeOne(id))
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this, [this](const QString& id, const QJsonObject& event) {
        m_cancelled.removeOne(id);
        if (m_id.isEmpty() || id != m_id)
            return;
        m_id.clear();
        // Cortada por largo o por el contexto no vale: le faltaría el final.
        const QString reason = event.value(QStringLiteral("finish_reason")).toString();
        const ModelInfo& model = m_runtime.model();
        const ThinkingSplit parts = splitThinking(event.value(QStringLiteral("visible_text")).toString(), model.thinkOpen,
                                                  model.thinkClose, m_startsOpen, true);
        QString card = parts.answer;
        bool valid = (reason == QLatin1String("eos") || reason == QLatin1String("stop")) && !parts.open;
        if (model.tools.usable()) {
            // Se puso a usar una herramienta en vez de escribirla.
            const ToolCallScan scan = scanToolCalls(card, model.tools, true);
            valid = valid && scan.calls.isEmpty() && scan.unreadable == 0;
            card = scan.text;
        }
        card = card.trimmed();
        emit finished(valid && card.size() >= kShortestCard ? card : QString());
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this, [this](const QString& id) {
        m_cancelled.removeOne(id);
        if (m_id.isEmpty() || id != m_id)
            return;
        m_id.clear();
        emit finished({});
    });
}

void CardTurn::run(const QString& prompt, const QJsonObject& generation, bool startsOpen) {
    m_startsOpen = startsOpen;
    m_id = m_runtime.sendTurn({chatMessage(QStringLiteral("user"), prompt)}, generation);
}

void CardTurn::drop(bool cancelInEngine) {
    if (m_id.isEmpty())
        return;
    const QString id = std::exchange(m_id, {});
    if (cancelInEngine && m_runtime.state() == RuntimeClient::State::Ready) {
        // Si aún no estaba activo, el motor lo rechaza: se repite al activarse.
        m_runtime.cancel(id);
        m_cancelled.append(id);
    } else
        m_cancelled.clear();
}

}
