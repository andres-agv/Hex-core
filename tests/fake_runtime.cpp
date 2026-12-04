// Runtime de mentira para las pruebas: habla el mismo NDJSON que helios_runtime
// sin modelo ni GPU. Opciones: --protocol N, --bos TOKEN (o `null`), --ctx N, --reply TEXTO,
// --die, --no-template, --noise. Cada carácter cuenta como un token, y lo que no
// cabe en el contexto se rechaza con `context_full`.
// Un turno sin preformatear se contesta con «eco: » y el último mensaje; si trae
// varios mensajes (una conversación reenviada entera), con «eco[N]: ».
// Un turno preformateado se contesta con «pre: » y el prompt recibido, para que
// las pruebas vean exactamente qué formateó el cliente.
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>
#include <string>

namespace {

const char* kTemplate = "{{ bos_token }}{% for m in messages %}<{{ m.role }}>{{ m.content }}\n{% endfor %}ñ";

void emitEvent(const QJsonObject& event) {
    std::cout << QJsonDocument(event).toJson(QJsonDocument::Compact).constData() << "\n" << std::flush;
}

int g_position = 0;
int g_maxSeqLen = 4096;

QJsonObject state() {
    return {{"cache_position_before", 0}, {"cache_position", g_position}, {"max_seq_len", g_maxSeqLen}};
}

bool readRequest(QJsonObject& request) {
    std::string line;
    if (!std::getline(std::cin, line))
        return false;
    request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
    return true;
}

}

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.contains("--die")) {
        std::cerr << "no puedo cargar el modelo\n";
        return 3;
    }
    const int at = args.indexOf("--protocol");
    const int protocol = at >= 0 ? args.value(at + 1).toInt() : 2;
    const bool hasTemplate = !args.contains("--no-template");
    // Sin --bos hace de motor antiguo, que no anuncia los tokens de la plantilla.
    const int bosAt = args.indexOf("--bos");
    const int ctxAt = args.indexOf("--ctx");
    if (ctxAt >= 0 && args.value(ctxAt + 1).toInt() > 0)
        g_maxSeqLen = args.value(ctxAt + 1).toInt();
    const int replyAt = args.indexOf("--reply");
    const QString fixedReply = replyAt >= 0 ? args.value(replyAt + 1) : QString();

    std::cerr << "cargando modelo de mentira\n" << std::flush;
    if (args.contains("--noise"))
        std::cout << "esto no es JSON\n" << std::flush;
    QJsonObject model{{"architecture", "fake"}, {"max_seq_len", g_maxSeqLen},
                      {"multimodal", true}, {"vision_dropped", false},
                      {"vision_adapter", QJsonValue()},
                      {"chat_template_bytes", hasTemplate ? int(qstrlen(kTemplate)) : 0}};
    if (bosAt >= 0) {
        const QString bos = args.value(bosAt + 1);
        model.insert("bos_token", bos == "null" ? QJsonValue() : QJsonValue(bos));
        model.insert("eos_token", "<eos>");
    }
    emitEvent({{"type", "ready"}, {"protocol", protocol}, {"model", model}});
    emitEvent({{"type", "session_opened"}, {"session", "0"}});

    QJsonObject request;
    while (readRequest(request)) {
        const QString type = request.value("type").toString();
        const QString id = request.value("request_id").toString();
        if (type == "shutdown") {
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            return 0;
        }
        if (type == "reset") {
            g_position = 0;
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "chat_template") {
            if (hasTemplate)
                emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true},
                           {"chat_template", QString::fromUtf8(kTemplate)}, {"model_state", state()}});
            else
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "no_chat_template"},
                           {"message", "este HNF no trae plantilla de chat"}, {"model_state", state()}});
            continue;
        }
        if (type == "turn") {
            const QJsonArray messages = request.value("messages").toArray();
            const QString text = messages.last().toObject().value("content").toString();
            qsizetype received = 0;
            for (const QJsonValue& m : messages)
                received += m.toObject().value("content").toString().size();
            const QJsonObject generation = request.value("generation").toObject();
            const bool preformatted = generation.value("preformatted").toBool();
            if (preformatted && (!generation.value("reuse_prefix").toBool() ||
                                 generation.value("close_turn").toBool(true))) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "bad_preformatted"},
                           {"message", "preformateado sin reuse_prefix o con close_turn"},
                           {"model_state", state()}});
                continue;
            }
            if ((preformatted ? 0 : g_position) + received + 8 >= g_maxSeqLen) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "context_full"},
                           {"message", "el turno no cabe en el contexto restante"},
                           {"model_state", state()}});
                continue;
            }
            if (generation.value("prefill_progress").toBool())
                emitEvent({{"type", "turn_started"}, {"request_id", id}});
            QString finish = "eos";
            QString visible;
            if (text == "lento" || (preformatted && text.endsWith(QStringLiteral("<user>lento\nñ")))) {
                // Se queda «generando» hasta que llega la cancelación.
                QJsonObject next;
                // Un `shutdown` aquí hace de motor que muere a media respuesta.
                if (!readRequest(next) || next.value("type").toString() == "shutdown")
                    return 0;
                const bool mine = next.value("type").toString() == "cancel" &&
                                  next.value("target").toString() == id;
                emitEvent({{"type", "result"}, {"request_id", next.value("request_id")},
                           {"ok", mine}, {"model_state", state()}});
                finish = mine ? "cancelled" : "eos";
            } else if (!fixedReply.isEmpty()) {
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", fixedReply}});
                visible = fixedReply;
            } else {
                const QString head = preformatted ? QStringLiteral("pre: ")
                                     : messages.size() > 1 ? QStringLiteral("eco[%1]: ").arg(messages.size())
                                     : QStringLiteral("eco: ");
                for (const QString& piece : {head, text}) {
                    emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", piece}});
                    visible += piece;
                }
            }
            g_position = int((preformatted ? 0 : g_position) + received + visible.size());
            emitEvent({{"type", "completed"}, {"request_id", id}, {"visible_text", visible},
                       {"finish_reason", finish},
                       {"usage", QJsonObject{{"prefill_tokens", 4}, {"prefill_reused", preformatted ? 7 : 0},
                                             {"generated_tokens", 2}}},
                       {"model_state", state()}});
            continue;
        }
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_type"},
                   {"message", "petición desconocida"}, {"model_state", state()}});
    }
    return 0;
}
