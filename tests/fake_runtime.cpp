// Runtime de mentira para las pruebas: habla el mismo NDJSON que helios_runtime
// sin modelo ni GPU. Opciones: --protocol N, --arch NOMBRE, --die, --no-template, --noise.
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

QJsonObject state() {
    return {{"cache_position_before", 0}, {"cache_position", 0}, {"max_seq_len", 4096}};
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
    const int archAt = args.indexOf("--arch");
    const QString architecture = archAt >= 0 ? args.value(archAt + 1) : QStringLiteral("fake");

    std::cerr << "cargando modelo de mentira\n" << std::flush;
    if (args.contains("--noise"))
        std::cout << "esto no es JSON\n" << std::flush;
    emitEvent({{"type", "ready"}, {"protocol", protocol},
               {"model", QJsonObject{{"architecture", architecture}, {"max_seq_len", 4096},
                                     {"multimodal", true}, {"vision_dropped", false},
                                     {"vision_adapter", QJsonValue()},
                                     {"chat_template_bytes", hasTemplate ? int(qstrlen(kTemplate)) : 0}}}});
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
            const QString text = request.value("messages").toArray().last().toObject()
                                     .value("content").toString();
            const QJsonObject generation = request.value("generation").toObject();
            const bool preformatted = generation.value("preformatted").toBool();
            if (preformatted && (!generation.value("reuse_prefix").toBool() ||
                                 generation.value("close_turn").toBool(true))) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "bad_preformatted"},
                           {"message", "preformateado sin reuse_prefix o con close_turn"},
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
            } else {
                for (const QString& piece : {QString(preformatted ? "pre: " : "eco: "), text}) {
                    emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", piece}});
                    visible += piece;
                }
            }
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
