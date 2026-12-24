// Runtime de mentira para las pruebas: habla el mismo NDJSON que helios_runtime
// sin modelo ni GPU. Opciones: --protocol N, --bos TOKEN (o `null`), --ctx N, --reply TEXTO,
// --block N, --slow-start MS (tarda eso en estar listo), --die, --no-fit, --no-template, --no-vision, --noise, --think, --think-inline, --tools, --tools-null, --calls JSON,
// --lie TEXTO (contesta eso sin llamar hasta que el prompt diga que no llamó a create_image), --mute (acabado el
// guion de --calls, no dice nada hasta que el prompt diga que acabó sin contestar). Cada carácter cuenta como un token
// (con --chars-per-token N, cada N), y lo que no cabe en el contexto se rechaza con `context_full`. Con --block la respuesta de
// --reply sale en tramos de N caracteres que acaban en `max_tokens`, y un prompt que termina
// con el principio de esa respuesta la continúa. Igual las vueltas de --calls. Con --log FICHERO
// apunta en él una línea por turno pedido, con los tokens que recibe, y otra («reset») cada vez que se vacía. Con --drip MS la respuesta
// de --reply sale letra a letra, con MS milisegundos entre una y otra.
// Un turno sin preformatear se contesta con «eco: » y el último mensaje; si trae
// varios mensajes (una conversación reenviada entera), con «eco[N]: ».
// Un turno preformateado se contesta con «pre: » y el prompt recibido, para que
// las pruebas vean exactamente qué formateó el cliente.
// Imágenes: la plantilla pone «[img]» por cada una. Como el motor de verdad, se
// queda con el prompt del último turno: los «[img]» de la parte que coincide ya
// los tiene, y los demás tienen que venir como adjuntos, o es `image_marker_mismatch`.
// Un turno con adjunto añade a la cabecera de su respuesta «{ANCHOxALTO #rrggbb}»,
// con el color del primer píxel recibido. En el eco los «[img]» salen como «(img)».
// Pensamiento: con --think o --think-inline anuncia las marcas «<think>» y «</think>», y la
// plantilla, si se le pide pensar, añade al final «<effort=NIVEL>». Con --think además deja
// abierto el pensamiento («<think>» al final del prompt) y la respuesta empieza dentro de él;
// con --think-inline lo abre el propio modelo. En los dos casos razona
// «cavilo{tope=N abierto=si|no}» con lo que recibió en `generation`, y luego contesta lo de
// siempre. Si `generation` trae top_k, top_p o repetition_penalty, la cabecera del eco lleva
// «{muestreo t=T k=K p=P r=R}» (-1 o 0: no llegó). La marca que cierra sale partida en dos trozos. Un turno con «se repite» cierra el
// razonamiento, contesta «una respuesta», vuelve a escribir la marca de cierre y espera a que lo corten. En el eco «<think>» sale «(think)».
// Herramientas: con --tools anuncia la sintaxis `json` con las marcas «<tool_call>» y
// «<tool_response>», y la plantilla declara las herramientas que se le den («<tools>nombre;…»),
// las llamadas de los mensajes del modelo y las respuestas («<tool><tool_response>…»). Con
// --calls JSON, si el prompt declara herramientas, sigue ese guion: una vuelta por elemento,
// contadas por las llamadas que el prompt ya trae tras el último mensaje de la persona. Un
// elemento es una llamada ({"name", "arguments"}), una lista de ellas o un texto que se dice
// tal cual. Acabado el guion contesta lo de siempre; en el eco las marcas de las
// herramientas salen entre paréntesis («(tools)», «(tool_call)»). Si el turno no trae «<tool_response>»
// en `stop_tokens`, la vuelta acaba con un error `missing_stop`. Un texto del guion tras el que
// la app le recuerda los pasos del plan que quedan cuenta como dicho: sigue con el elemento siguiente.
// Modelo de imagen: si la ruta del modelo lleva «flux», anuncia `kind: image` y contesta
// peticiones `image` con progreso y un `image_result` de un solo color (sacado del prompt;
// con referencias, el rojo a 255) y semilla 42 si no se pide otra. Un prompt con «lento»
// espera la cancelación; con «sin vram» falla con `insufficient_vram`; con «derrame» avisa
// de `spilled_mib`; con «enorme» anuncia una imagen de 8 GiB que no manda. Un turno es `not_text_model`. Con «qwen-image» en la ruta, como
// Qwen-Image: sin referencias y con `native_pixels` de 1280x1280.
// Sesión auxiliar (turnos de fondo, la memoria): `session_open` de «aux» vale, salvo con
// --no-aux, que contesta `insufficient_vram`. Sus turnos no tocan el KV de la sesión 0 y
// se contestan con «fondo: » y el prompt, o con el texto de --aux-reply tal cual. Uno que
// acaba en «lento», o cualquiera con --aux-slow, espera la cancelación, como en la sesión 0.
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHash>
#include <QJsonObject>
#include <QRegularExpression>
#include <QThread>

#include <iostream>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

const char* kTemplate =
    "{{ bos_token }}{% if tools %}<tools>{% for t in tools %}{{ t.function.name }};{% endfor %}</tools>{% endif %}"
    "{% for m in messages %}<{{ m.role }}>"
    "{% if m.reasoning_content %}<think>{{ m.reasoning_content }}</think>{% endif %}"
    "{% if m.tool_calls %}{% for c in m.tool_calls %}<tool_call>{\"name\": \"{{ c.function.name }}\", "
    "\"arguments\": {{ c.function.arguments | tojson }}}</tool_call>{% endfor %}{% endif %}"
    "{% if m.role == 'tool' %}<tool_response>{{ m.content }}</tool_response>"
    "{% elif m.content is string %}{{ m.content }}"
    "{% else %}{% for p in m.content %}{% if p.type == 'image' %}[img]{% else %}{{ p.text }}{% endif %}{% endfor %}"
    // El salto de línea va como expresión: suelto detrás de un bloque se lo come trim_blocks.
    "{% endif %}{{ '\n' }}{% endfor %}ñ";
const char* kThinkTail = "{% if enable_thinking %}<effort={{ reasoning_effort }}><think>{{ '\n' }}{% endif %}";
const char* kThinkInlineTail = "{% if enable_thinking %}<effort={{ reasoning_effort }}>{% endif %}";
const QString kThinkOpen = QStringLiteral("<think>");

// Las vueltas de herramientas que el prompt ya trae tras el último mensaje de
// la persona: cada mensaje del modelo con llamadas, lleve o no delante lo que
// razonó.
int roundsDone(const QString& prompt) {
    static const QRegularExpression round(QStringLiteral("<assistant>(<think>.*?</think>)?<tool_call>"),
                                          QRegularExpression::DotMatchesEverythingOption);
    int count = 0;
    auto found = round.globalMatch(prompt.mid(prompt.lastIndexOf(QStringLiteral("<user>"))));
    while (found.hasNext()) {
        found.next();
        ++count;
    }
    return count;
}
// Una llamada en JSON con el nombre delante, como la escriben los modelos.
QString named(const QJsonObject& call) {
    QJsonObject rest = call;
    const QString name = rest.take(QStringLiteral("name")).toString();
    const QString body = QString::fromUtf8(QJsonDocument(rest).toJson(QJsonDocument::Compact)).mid(1);
    return QStringLiteral("{\"name\":\"") + name + (rest.isEmpty() ? QStringLiteral("\"") : QStringLiteral("\",")) + body;
}

// Por dónde va el guion de --calls: las vueltas hechas y, si la app ya le ha
// devuelto el turno por acabar con pasos del plan sin hacer, un texto del guion
// (lo que dijo al pararse) que ya se dijo.
int scriptRound(const QString& prompt) {
    const QString turn = prompt.mid(prompt.lastIndexOf(QStringLiteral("<user>")));
    // Las vueltas que la app ya no le da (no cabían) también están hechas; en
    // los guiones que llegan a eso cada vuelta es una llamada.
    static const QRegularExpression folded(QStringLiteral("removed my first (\\d+) tool calls"));
    const QRegularExpressionMatch removed = folded.match(turn);
    return roundsDone(prompt) + (turn.contains(QStringLiteral("your plan still has steps")) ? 1 : 0) +
           (removed.hasMatch() ? removed.captured(1).toInt() : 0);
}
const QString kThinkClose = QStringLiteral("</think>");
const QString kMarker = QStringLiteral("[img]");

void emitEvent(const QJsonObject& event) {
    std::cout << QJsonDocument(event).toJson(QJsonDocument::Compact).constData() << "\n" << std::flush;
}

int g_position = 0;
QString g_kv;                          // el prompt preformateado que «tiene procesado»
QHash<QString, QString> g_attachments;   // id -> descripción de lo recibido
int g_maxSeqLen = 4096;

QJsonObject state() {
    return {{"cache_position_before", 0}, {"cache_position", g_position}, {"max_seq_len", g_maxSeqLen}};
}

bool readRequest(QJsonObject& request) {
    std::string line;
    // Tras los bytes de un adjunto puede venir un salto de línea suelto.
    do {
        if (!std::getline(std::cin, line))
            return false;
    } while (line.empty() || line == "\r");
    request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
    return true;
}

}

// La vuelta del guion usa herramientas que el prompt declara: un modelo no
// llama a lo que no se le ofrece (sin web, a la web).
bool declared(const QString& text, const QJsonValue& step) {
    const qsizetype open = text.indexOf(QStringLiteral("<tools>"));
    const qsizetype close = text.indexOf(QStringLiteral("</tools>"), open);
    const QString tools = text.mid(open, close - open);
    for (const QJsonValue& call : step.isArray() ? step.toArray() : QJsonArray{step})
        if (call.isObject()) {
            // Las que no existen se llaman igual: así se prueba qué pasa entonces.
            const QString name = call.toObject().value("name").toString();
            const bool known = name.startsWith(QLatin1String("web_")) || name == QLatin1String("create_document") ||
                               name == QLatin1String("create_image");
            if (known && !tools.contains(name + QLatin1Char(';')))
                return false;
        }
    return true;
}

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
#ifdef _WIN32
    // Los adjuntos son bytes crudos: sin esto Windows los altera al leerlos.
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    const QStringList args = app.arguments();
    const int modelAt = args.indexOf("--model");
    // Un modelo de imagen: FLUX (sin alfa) o alpha-image (con fondo transparente).
    const bool alphaModel = modelAt >= 0 && args.value(modelAt + 1).contains(QLatin1String("alpha-image"), Qt::CaseInsensitive);
    const bool qwenModel = modelAt >= 0 && args.value(modelAt + 1).contains(QLatin1String("qwen-image"), Qt::CaseInsensitive);
    const bool imageModel = alphaModel || qwenModel ||
        (modelAt >= 0 && args.value(modelAt + 1).contains(QLatin1String("flux"), Qt::CaseInsensitive));
    if (args.contains("--die")) {
        std::cerr << "no puedo cargar el modelo\n";
        return 3;
    }
    // Como el motor de verdad cuando el modelo no le cabe.
    if (args.contains("--no-fit")) {
        std::cerr << "[modelo] plan: capas 4106 MiB\n"
                     "[runtime] no pude cargar el modelo: no cabe una ventana de 4096 tokens\n";
        return 1;
    }
    const int at = args.indexOf("--protocol");
    const int protocol = at >= 0 ? args.value(at + 1).toInt() : 2;
    const bool hasTemplate = !args.contains("--no-template");
    // Sin --bos hace de motor antiguo, que no anuncia los tokens de la plantilla.
    const int bosAt = args.indexOf("--bos");
    const int ctxAt = args.indexOf("--ctx");
    if (ctxAt >= 0 && args.value(ctxAt + 1).toInt() > 0)
        g_maxSeqLen = args.value(ctxAt + 1).toInt();
    const int charsAt = args.indexOf("--chars-per-token");
    const int perToken = charsAt >= 0 ? qMax(1, args.value(charsAt + 1).toInt()) : 1;
    // Con --tokens-per-second N, la velocidad que dice al acabar cada turno (sin ella, 0: no se enseña).
    const int speedAt = args.indexOf("--tokens-per-second");
    const double speed = speedAt >= 0 ? args.value(speedAt + 1).toDouble() : 0;
    const int replyAt = args.indexOf("--reply");
    const QString fixedReply = replyAt >= 0 ? args.value(replyAt + 1) : QString();
    const int lieAt = args.indexOf("--lie");
    const QString lie = lieAt >= 0 ? args.value(lieAt + 1) : QString();
    const bool mute = args.contains("--mute");
    const int callsAt = args.indexOf("--calls");
    const QJsonArray script = callsAt >= 0 ? QJsonDocument::fromJson(args.value(callsAt + 1).toUtf8()).array()
                                           : QJsonArray();
    const int dripAt = args.indexOf("--drip");
    const int drip = dripAt >= 0 ? args.value(dripAt + 1).toInt() : -1;
    const int logAt = args.indexOf("--log");
    const QString logPath = logAt >= 0 ? args.value(logAt + 1) : QString();
    const int blockAt = args.indexOf("--block");
    const int block = blockAt >= 0 ? args.value(blockAt + 1).toInt() : 0;

    const bool thinkInline = args.contains("--think-inline");
    const bool thinks = thinkInline || args.contains("--think");
    const QString chatTemplate = QString::fromUtf8(kTemplate) +
                                 QString::fromUtf8(!thinks ? "" : thinkInline ? kThinkInlineTail : kThinkTail);

    std::cerr << "cargando modelo de mentira\n" << std::flush;
    if (args.contains("--noise"))
        std::cout << "esto no es JSON\n" << std::flush;
    QJsonObject model{{"architecture", "fake"}, {"max_seq_len", g_maxSeqLen},
                      {"multimodal", !args.contains("--no-vision")}, {"vision_dropped", false},
                      {"vision_adapter", QJsonValue()},
                      {"chat_template_bytes", hasTemplate ? int(chatTemplate.toUtf8().size()) : 0}};
    if (thinks)
        model.insert("thinking", QJsonObject{{"open", kThinkOpen}, {"close", kThinkClose}});
    // `--sampling`: el modelo trae el muestreo de su fabricante, como los HNF nuevos.
    if (args.contains("--sampling"))
        model.insert("sampling", QJsonObject{{"from_model", true}, {"temperature", 1}, {"top_k", 20}, {"top_p", 0.95},
                                             {"no_thinking", QJsonObject{{"temperature", 0.6}, {"top_k", 20}}}});
    if (args.contains("--tools"))
        model.insert("tools", QJsonObject{{"syntax", "json"},
                                          {"call", QJsonObject{{"open", "<tool_call>"}, {"close", "</tool_call>"}}},
                                          {"response", QJsonObject{{"open", "<tool_response>"},
                                                                   {"close", "</tool_response>"}}}});
    else if (args.contains("--tools-null"))
        model.insert("tools", QJsonValue());
    if (imageModel) {
        model = {{"kind", "image"}, {"architecture", "flux2"},
                 {"image", QJsonObject{{"default_width", 1024}, {"default_height", 1024}, {"size_multiple", 16},
                                       {"max_pixels", 4194304}, {"default_steps", 4}, {"steps_fixed", false},
                                       {"references", !qwenModel}, {"alpha", alphaModel}}}};
        if (qwenModel) {
            QJsonObject image = model.value("image").toObject();
            image.insert("native_pixels", 1638400);
            model.insert("image", image);
        }
#ifdef _WIN32
        // Los píxeles salen tal cual: sin esto Windows mete un \r delante de cada \n.
        _setmode(_fileno(stdout), _O_BINARY);
#endif
    } else {
        model.insert("kind", "text");
    }
    if (bosAt >= 0 && !imageModel) {
        const QString bos = args.value(bosAt + 1);
        model.insert("bos_token", bos == "null" ? QJsonValue() : QJsonValue(bos));
        model.insert("eos_token", "<eos>");
    }
    const int slowAt = args.indexOf("--slow-start");
    if (slowAt >= 0)
        QThread::msleep(args.value(slowAt + 1).toULong());
    emitEvent({{"type", "ready"}, {"protocol", protocol}, {"model", model}});
    emitEvent({{"type", "session_opened"}, {"session", "0"}});

    bool auxOpen = false;
    QJsonObject request;
    while (readRequest(request)) {
        const QString type = request.value("type").toString();
        const QString id = request.value("request_id").toString();
        if (type == "shutdown") {
            // `--shutdown-log F`: deja en F la despedida tal cual llegó.
            const int logAt = args.indexOf("--shutdown-log");
            QFile log(logAt >= 0 ? args.value(logAt + 1) : QString());
            if (logAt >= 0 && log.open(QIODevice::WriteOnly))
                log.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
            log.close();
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            return 0;
        }
        if (type == "reset" && request.value("session").toString("0") != "0") {
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "session_open") {
            if (args.contains("--no-aux")) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "insufficient_vram"},
                           {"message", "no cabe otra sesión"}, {"model_state", state()}});
                continue;
            }
            auxOpen = true;
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "turn" && request.value("session").toString("0") != "0") {
            const QJsonArray messages = request.value("messages").toArray();
            const QString text = messages.last().toObject().value("content").toString();
            if (!auxOpen) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_session"},
                           {"message", "esa sesión no existe"}, {"model_state", state()}});
                continue;
            }
            if (request.value("generation").toObject().value("prefill_progress").toBool())
                emitEvent({{"type", "turn_started"}, {"request_id", id}});
            QString finish = "eos";
            QString visible;
            if (args.contains("--aux-slow") || text.endsWith(QStringLiteral("lento\nñ"))) {
                QJsonObject next;
                if (!readRequest(next) || next.value("type").toString() == "shutdown")
                    return 0;
                const bool mine = next.value("type").toString() == "cancel" &&
                                  next.value("target").toString() == id;
                emitEvent({{"type", "result"}, {"request_id", next.value("request_id")},
                           {"ok", mine}, {"model_state", state()}});
                finish = mine ? "cancelled" : "eos";
            } else {
                const int replyAt = args.indexOf("--aux-reply");
                visible = replyAt >= 0 ? args.value(replyAt + 1) : QStringLiteral("fondo: ") + text;
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible}});
            }
            emitEvent({{"type", "completed"}, {"request_id", id}, {"visible_text", visible},
                       {"finish_reason", finish},
                       {"usage", QJsonObject{{"prefill_tokens", 4}, {"prefill_reused", 0}, {"generated_tokens", 2}}},
                       {"timings", QJsonObject{{"tokens_per_second", speed}}},
                       {"model_state", state()}});
            continue;
        }
        if (type == "reset") {
            if (!logPath.isEmpty()) {
                QFile log(logPath);
                if (log.open(QIODevice::Append | QIODevice::Text))
                    log.write("reset\n");
            }
            g_position = 0;
            g_kv.clear();
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "attachment") {
            const qint64 bytes = request.value("bytes").toInteger();
            const int width = request.value("width").toInt(), height = request.value("height").toInt();
            const qint64 stride = request.value("stride").toInteger();
            const qint64 limit = 64 * 1024 * 1024;
            std::string data(size_t(bytes < 0 ? 0 : bytes > limit ? limit : bytes), '\0');
            std::cin.read(data.data(), std::streamsize(data.size()));
            // rgb8 o rgba8 (este, con su alfa: se anota "alfa" para que se vea en las pruebas).
            const QString kind = request.value("kind").toString();
            const int channels = kind == "rgba8" ? 4 : 3;
            const bool ok = (kind == "rgb8" || kind == "rgba8") && width > 0 && height > 0 &&
                            stride >= channels * qint64(width) && bytes == stride * height &&
                            std::cin.gcount() == std::streamsize(bytes);
            if (!ok) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "invalid_attachment"},
                           {"message", "geometría RGB8 incoherente o payload incompleto"}, {"model_state", state()}});
                continue;
            }
            g_attachments.insert(id, QStringLiteral("%1x%2 #%3%4").arg(width).arg(height).arg(
                QString::fromLatin1(QByteArray(data.data(), 3).toHex()), channels == 4 ? QStringLiteral(" alfa") : QString()));
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "attachment_drop") {
            g_attachments.remove(request.value("attachment_id").toString());
            emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true}, {"model_state", state()}});
            continue;
        }
        if (type == "chat_template") {
            if (hasTemplate)
                emitEvent({{"type", "result"}, {"request_id", id}, {"ok", true},
                           {"chat_template", chatTemplate}, {"model_state", state()}});
            else
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "no_chat_template"},
                           {"message", "este HNF no trae plantilla de chat"}, {"model_state", state()}});
            continue;
        }
        if (type == "image") {
            const QString prompt = request.value("prompt").toString();
            const int width = request.value("width").toInt(1024), height = request.value("height").toInt(1024);
            if (!imageModel) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_type"},
                           {"message", "este modelo no hace imágenes"}, {"model_state", state()}});
                continue;
            }
            if (prompt.trimmed().isEmpty() || width < 256 || height < 256 || width % 16 || height % 16) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", prompt.trimmed().isEmpty() ? "bad_request" : "invalid_size"},
                           {"message", "petición de imagen no válida"}, {"model_state", state()}});
                continue;
            }
            const QJsonArray attachmentIds = request.value("attachment_ids").toArray();
            bool unknown = false;
            for (const QJsonValue& a : attachmentIds)
                unknown = unknown || !g_attachments.contains(a.toString());
            if (unknown) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_attachment"},
                           {"message", "adjunto inexistente o ya consumido"}, {"model_state", state()}});
                continue;
            }
            // Un motor roto o falso: dice que vienen 8 GiB y no manda nada.
            if (prompt.contains(QLatin1String("enorme"))) {
                emitEvent({{"type", "image_result"}, {"request_id", id}, {"width", width}, {"height", height},
                           {"kind", "rgb8"}, {"stride", width * 3}, {"bytes", qint64(8) << 30}});
                continue;
            }
            // "tarjeta de 8 gigas": como una de 8 GB, no pasa de 2,5 MP.
            if (prompt.contains(QLatin1String("sin vram")) ||
                (prompt.contains(QLatin1String("tarjeta de 8 gigas")) && qint64(width) * height > 2500000) ||
                (prompt.contains(QLatin1String("tarjeta de 2 gigas")) && qint64(width) * height > 600000)) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "insufficient_vram"},
                           {"message", "no cabe: faltan 900 MiB de VRAM"}, {"model_state", state()}});
                continue;
            }
            const int steps = request.value("steps").toInt(4) > 0 ? request.value("steps").toInt(4) : 4;
            emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "encode"}, {"step", 0}, {"steps", steps}});
            if (prompt.contains(QLatin1String("lento"))) {
                QJsonObject next;
                if (!readRequest(next) || next.value("type").toString() == "shutdown")
                    return 0;
                const bool mine = next.value("type").toString() == "cancel" && next.value("target").toString() == id;
                emitEvent({{"type", "result"}, {"request_id", next.value("request_id")}, {"ok", mine}, {"model_state", state()}});
                if (mine) {
                    emitEvent({{"type", "error"}, {"request_id", id}, {"code", "cancelled"},
                               {"message", "cancelada"}, {"model_state", state()}});
                    continue;
                }
            }
            for (int step = 1; step <= steps; ++step)
                emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "denoise"}, {"step", step}, {"steps", steps}});
            emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "decode"}, {"step", steps}, {"steps", steps}});
            bool alphaReference = false;
            for (const QJsonValue& a : attachmentIds)
                alphaReference = alphaReference || g_attachments.take(a.toString()).endsWith(QLatin1String(" alfa"));
            const uint hash = qHash(prompt);
            const char r = attachmentIds.isEmpty() ? char(hash & 0xff) : char(0xff);
            // Con una referencia con alfa, el verde a 0x77 (para verlo en las pruebas).
            const char g = alphaReference ? char(0x77) : char((hash >> 8) & 0xff), b = char((hash >> 16) & 0xff);
            // Con `alpha`, RGBA; si el prompt pide "transparent", la mitad izquierda, vacía.
            const bool alpha = alphaModel && request.value("alpha").toBool();
            const bool clear = alpha && (prompt.contains(QLatin1String("transparent")) || alphaReference);
            const int channels = alpha ? 4 : 3;
            std::string pixels(size_t(width) * height * channels, '\0');
            for (size_t i = 0; i < pixels.size(); i += channels) {
                pixels[i] = r;
                pixels[i + 1] = g;
                pixels[i + 2] = b;
                if (alpha)
                    pixels[i + 3] = clear && (i / channels) % width < size_t(width / 2) ? char(0) : char(0xff);
            }
            const QJsonValue seed = request.contains("seed") ? request.value("seed") : QJsonValue(42);
            emitEvent({{"type", "image_result"}, {"request_id", id}, {"width", width}, {"height", height},
                       {"kind", alpha ? "rgba8" : "rgb8"}, {"stride", width * channels},
                       {"bytes", qint64(pixels.size())}, {"transparent", clear},
                       {"seed", seed}, {"steps", steps}, {"references", int(attachmentIds.size())},
                       {"timings", QJsonObject{{"encode_ms", 10}, {"reference_ms", 0}, {"denoise_ms", 100},
                                               {"decode_ms", 20}, {"total_ms", 1500}}},
                       {"loads", 1}, {"spilled_mib", prompt.contains(QLatin1String("derrame")) ? 512 : 0}});
            std::cout.write(pixels.data(), std::streamsize(pixels.size()));
            std::cout << "\n" << std::flush;
            continue;
        }
        if (type == "turn" && imageModel) {
            emitEvent({{"type", "error"}, {"request_id", id}, {"code", "not_text_model"},
                       {"message", "este modelo es de imagen"}, {"model_state", state()}});
            continue;
        }
        if (type == "turn") {
            const QJsonArray messages = request.value("messages").toArray();
            const QString text = messages.last().toObject().value("content").toString();
            qsizetype received = 0;
            for (const QJsonValue& m : messages)
                received += m.toObject().value("content").toString().size();
            received /= perToken;
            if (!logPath.isEmpty()) {
                QFile log(logPath);
                if (log.open(QIODevice::Append | QIODevice::Text))
                    log.write(QStringLiteral("turno %1\n").arg(received).toUtf8());
            }
            const QJsonObject generation = request.value("generation").toObject();
            const bool preformatted = generation.value("preformatted").toBool();
            if (preformatted && (!generation.value("reuse_prefix").toBool() ||
                                 generation.value("close_turn").toBool(true))) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "bad_preformatted"},
                           {"message", "preformateado sin reuse_prefix o con close_turn"},
                           {"model_state", state()}});
                continue;
            }
            QStringList attached;
            bool unknown = false;
            const QJsonArray attachmentIds = request.value("attachment_ids").toArray();
            for (const QJsonValue& a : attachmentIds) {
                unknown = unknown || !g_attachments.contains(a.toString());
                attached.append(g_attachments.value(a.toString()));
            }
            if (unknown) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_attachment"},
                           {"message", "adjunto inexistente o ya consumido"}, {"model_state", state()}});
                continue;
            }
            if (preformatted) {
                qsizetype common = 0;
                while (common < text.size() && common < g_kv.size() && text.at(common) == g_kv.at(common))
                    ++common;
                const qsizetype pending = text.count(kMarker) - text.left(common).count(kMarker);
                if (pending != attached.size()) {
                    emitEvent({{"type", "error"}, {"request_id", id}, {"code", "image_marker_mismatch"},
                               {"message", QStringLiteral("el prompt trae %1 marcadores de imagen que no están ya en el contexto y el turno %2 adjuntos")
                                               .arg(pending).arg(attached.size())},
                               {"model_state", state()}});
                    continue;
                }
            }
            if ((preformatted ? 0 : g_position) + received + 8 >= g_maxSeqLen) {
                emitEvent({{"type", "error"}, {"request_id", id}, {"code", "context_full"},
                           {"message", "el turno no cabe en el contexto restante"},
                           {"model_state", state()}});
                continue;
            }
            if (generation.value("prefill_progress").toBool())
                emitEvent({{"type", "turn_started"}, {"request_id", id}});
            // `--prefill N`: tiene N tokens que leer, y lo cuenta a medio camino.
            if (const int at = args.indexOf("--prefill"); at >= 0)
                emitEvent({{"type", "prefill_progress"}, {"request_id", id}, {"processed_tokens", args.value(at + 1).toInt() / 2},
                           {"total_tokens", args.value(at + 1).toInt()}, {"ms", 1}});
            QString finish = "eos";
            QString visible;
            // Un turno de un solo token (el que devuelve una imagen al motor) nunca es lento.
            const bool oneToken = generation.value("max_visible_tokens").toInt(1024) == 1;
            if (thinks && text.contains(QStringLiteral("se repite"))) {
                // Cierra el razonamiento, contesta y vuelve a «cerrarlo»: se queda
                // ahí hasta que lo cortan (y si no lo cortan, contesta otra vez).
                visible = QStringLiteral("cavilo</think>\n\nuna respuesta </think>");
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible}});
                QJsonObject next;
                if (!readRequest(next) || next.value("type").toString() == "shutdown")
                    return 0;
                const bool mine = next.value("type").toString() == "cancel" &&
                                  next.value("target").toString() == id;
                emitEvent({{"type", "result"}, {"request_id", next.value("request_id")},
                           {"ok", mine}, {"model_state", state()}});
                finish = mine ? "cancelled" : "eos";
            } else if (!oneToken && (text == "lento" || (preformatted && text.endsWith(QStringLiteral("lento\nñ"))))) {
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
            } else if (!lie.isEmpty() && preformatted && text.contains(QStringLiteral("<tools>")) &&
                       !text.contains(QStringLiteral("did not call create_image"))) {
                // Dice que la imagen está hecha sin pedirla.
                visible = lie;
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible}});
                finish = "stop";
            } else if (preformatted && text.contains(QStringLiteral("<tools>")) &&
                       scriptRound(text) < script.size() && declared(text, script.at(scriptRound(text)))) {
                // La vuelta siguiente del guion.
                const int round = scriptRound(text);
                const QJsonValue step = script.at(round);
                const QJsonArray calls = step.isArray() ? step.toArray() : QJsonArray{step};
                // Si el prompt deja el pensamiento abierto, razona antes de llamar.
                if (thinks && text.endsWith(kThinkOpen + QLatin1Char('\n')))
                    visible = QStringLiteral("cavilo{tope=%1}</think>\n\n")
                                  .arg(generation.value("max_thinking_tokens").toInt());
                for (const QJsonValue& call : calls)
                    visible += call.isString() ? call.toString()
                                               : QStringLiteral("<tool_call>\n") +
                                                     named(call.toObject()) +
                                                     QStringLiteral("\n</tool_call>");
                // Con --block, en tramos: si el prompt acaba con el principio de la
                // vuelta, se sigue desde ahí.
                bool cut = false;
                if (block > 0) {
                    qsizetype said = visible.size() - 1;
                    for (; said > 0 && !text.endsWith(visible.left(said)); --said) {}
                    visible = visible.mid(qMax<qsizetype>(said, 0));
                    cut = visible.size() > block;
                    if (cut)
                        visible.truncate(block);
                }
                // Partido en dos, como llega del motor.
                // Con --drip, despacio: primero lo que piensa y luego la llamada a medias.
                const qsizetype early = drip > 0 ? 4 : 0;
                if (early > 0) {
                    emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible.left(early)}});
                    QThread::msleep(drip);
                }
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible.mid(early, visible.size() / 2 - early)}});
                if (drip > 0)
                    QThread::msleep(drip);
                emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible.mid(visible.size() / 2)}});
                if (!generation.value("stop_tokens").toArray().contains(QJsonValue(QStringLiteral("<tool_response>")))) {
                    emitEvent({{"type", "error"}, {"request_id", id}, {"code", "missing_stop"},
                               {"message", "una vuelta con herramientas sin <tool_response> en stop_tokens"},
                               {"model_state", state()}});
                    continue;
                }
                finish = cut ? "max_tokens" : "stop";
            } else if (mute && preformatted && text.contains(QStringLiteral("<tool_response>")) &&
                       !text.contains(QStringLiteral("stopped without answering"))) {
                // Tras las herramientas acaba sin decir nada.
            } else if (!fixedReply.isEmpty()) {
                // Si el prompt acaba con el principio de la respuesta, se sigue desde ahí
                // (una respuesta cortada que el cliente manda continuar).
                qsizetype said = 0;
                if (preformatted && block > 0)
                    for (said = fixedReply.size() - 1; said > 0 && !text.endsWith(fixedReply.left(said)); --said) {}
                visible = fixedReply.mid(said);
                if (block > 0 && visible.size() > block) {
                    visible.truncate(block);
                    finish = "max_tokens";
                }
                // Lo que no cabe en el contexto no se llega a decir.
                const qsizetype room = g_maxSeqLen - (preformatted ? 0 : g_position) - received;
                if (visible.size() > room) {
                    visible.truncate(qMax<qsizetype>(room, 0));
                    finish = "context_full";
                }
                if (drip < 0) {
                    emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", visible}});
                } else {
                    for (const QChar letter : std::as_const(visible)) {
                        emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", QString(letter)}});
                        QThread::msleep(drip);
                    }
                }
            } else {
                QString head = preformatted ? QStringLiteral("pre")
                               : messages.size() > 1 ? QStringLiteral("eco[%1]").arg(messages.size())
                               : QStringLiteral("eco");
                if (!attached.isEmpty())
                    head += QLatin1Char('{') + attached.join(QStringLiteral(", ")) + QLatin1Char('}');
                // El muestreo, si llega algo más que la temperatura.
                if (generation.contains("top_k") || generation.contains("top_p") ||
                    generation.contains("repetition_penalty"))
                    head += QStringLiteral("{muestreo t=%1 k=%2 p=%3 r=%4}")
                                .arg(generation.value("temperature").toDouble(-1))
                                .arg(generation.value("top_k").toInt())
                                .arg(generation.value("top_p").toDouble())
                                .arg(generation.value("repetition_penalty").toDouble());
                head += QStringLiteral(": ");
                QStringList pieces;
                // Si se le pidió pensar, razona antes de contestar.
                const bool opened = text.endsWith(kThinkOpen + QLatin1Char('\n'));
                if (preformatted && thinks && (opened || text.endsWith(QLatin1Char('>')))) {
                    const QString thought = QStringLiteral("cavilo{tope=%1 abierto=%2}")
                        .arg(generation.value("max_thinking_tokens").toInt())
                        .arg(generation.value("thinking_open").toBool() ? "si" : "no");
                    if (!opened)
                        pieces << QStringLiteral("<thi") << QStringLiteral("nk>");
                    pieces << thought << QStringLiteral("</thi") << QStringLiteral("nk>\n\n");
                }
                // El eco no repite los marcadores: contarían como otra imagen u otro pensamiento.
                // Ni las marcas de las herramientas: serían otra llamada.
                pieces << head << QString(text).replace(kMarker, QStringLiteral("(img)"))
                                                .replace(kThinkOpen, QStringLiteral("(think)"))
                                                .replace(QStringLiteral("</think>"), QStringLiteral("(/think)"))
                                                .replace(QStringLiteral("<tools>"), QStringLiteral("(tools)"))
                                                .replace(QStringLiteral("<tool_call>"), QStringLiteral("(tool_call)"))
                                                .replace(QStringLiteral("</tool_call>"), QStringLiteral("(/tool_call)"))
                                                .replace(QStringLiteral("<tool_response>"), QStringLiteral("(tool_response)"))
                                                .replace(QStringLiteral("</tool_response>"), QStringLiteral("(/tool_response)"));
                for (const QString& piece : std::as_const(pieces)) {
                    emitEvent({{"type", "text_delta"}, {"request_id", id}, {"text", piece}});
                    visible += piece;
                }
            }
            g_position = int((preformatted ? 0 : g_position) + received + visible.size() / perToken);
            if (finish != "cancelled") {
                // Un adjunto usado se consume; el prompt procesado es lo que queda en el KV.
                for (const QJsonValue& a : attachmentIds)
                    g_attachments.remove(a.toString());
                g_kv = preformatted ? text : QString();
            }
            emitEvent({{"type", "completed"}, {"request_id", id}, {"visible_text", visible},
                       {"finish_reason", finish},
                       {"usage", QJsonObject{{"prefill_tokens", 4}, {"prefill_reused", preformatted ? 7 : 0},
                                             {"generated_tokens", 2}}},
                       {"timings", QJsonObject{{"tokens_per_second", speed}}},
                       {"model_state", state()}});
            continue;
        }
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_type"},
                   {"message", "petición desconocida"}, {"model_state", state()}});
    }
    return 0;
}
