// La mesa de trabajo del chat (desk.hpp): el índice que va con cada mensaje,
// leer y cambiar un solo trozo de un fichero con su versión anterior guardada,
// crear uno nuevo, que se guarde con la conversación, y el plan para las tareas
// de varios pasos. Con el runtime de mentira y su guion de llamadas: acabado el
// guion contesta con el prompt entero, así se ve lo que devolvió cada llamada.
#include "chat_session_fixture.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QRegularExpression>

#include "../core/src/desk_text.hpp"

using hexcore::Desk;

namespace {

QJsonObject call(const QString& name, const QJsonObject& arguments) {
    return {{"name", name}, {"arguments", arguments}};
}

QJsonObject edit(const QString& file, const QString& oldText, const QString& newText) {
    return call(QStringLiteral("desk_edit"), {{"file", file}, {"old_text", oldText}, {"new_text", newText}});
}

QJsonObject step(const QString& text, const QString& status, const QString& result = {}) {
    QJsonObject s{{"step", text}, {"status", status}, {"check", QStringLiteral("releerlo")}};
    if (!result.isEmpty())
        s.insert("result", result);
    return s;
}

QJsonObject plan(const QJsonArray& steps) { return call(QStringLiteral("update_plan"), {{"steps", steps}}); }

QString script(const QJsonArray& calls) { return QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact)); }

bool ready(ChatSession& chat, const QJsonArray& calls) { return startReady(chat, withTools(script(calls))); }

bool ends(ChatSession& chat) {
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000);
}

QByteArray bytesOf(const QString& path) {
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

// Una escena de dos párrafos largos, para reescribirla.
const QString kPort = QStringLiteral(
    "La capitana bajó al puerto con tres faroles y una lista de nombres que nadie quería oír, y fue leyendo cada uno "
    "despacio, delante de las barcas vacías, mientras el viento le doblaba el papel y los pescadores miraban al suelo.");
const QString kStorm = QStringLiteral(
    "La tormenta entró por el este antes de que acabara la lista, y las barcas empezaron a golpearse unas contra otras "
    "como puertas mal cerradas, y ella siguió leyendo, porque dejar un nombre a medias era peor que haberlo pagado por adelantado.");
const QString kScene = "# Capítulo 6\n\n" + kPort + "\n\n" + kStorm + "\n\nNadie habló en un buen rato.\n";

const QByteArray kChapter = "# Capítulo 1\n\nEra una vez.\n\n## La llegada\n\nLlegó.\n";

}

class ChatSessionDeskTest : public QObject {
    Q_OBJECT
private slots:
    // Vacía, las herramientas de la mesa van igual (al entrar luego, el motor releería la
    // conversación entera), pero el mensaje no la nombra. Con poco contexto, no van.
    void vaciaVanSusHerramientasSiHaySitio() {
        for (const bool room : {true, false}) {
            ChatSession chat;
            QStringList args = withTools(script({call("desk_read", {{"file", "capitulo-1.md"}})}));
            if (!room)
                args[args.indexOf("--ctx") + 1] = QStringLiteral("9000");
            QVERIFY(startReady(chat, args));
            chat.send(QStringLiteral("lee el capítulo"));
            QVERIFY(ends(chat));
            const QString answer = textAt(chat, 1);
            QVERIFY2(answer.contains("Error: the desk is empty"), qPrintable(answer));
            QCOMPARE(answer.contains("to_desk;desk_read;"), room);
            QVERIFY(!answer.contains("[The desk:"));
        }
    }

    // Lo que crea el modelo sale en la mesa sin pedírselo, y las instrucciones son las
    // mismas antes y después. Un PDF no: allí estaría su texto, no el documento.
    void loCreadoSaleEnLaMesa() {
        QTemporaryDir dir;
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        ChatSession chat;
        chat.setStore(&store);
        const auto made = [](const char* name, const char* format, const char* content) {
            return call(QStringLiteral("create_document"), {{"name", name}, {"format", format}, {"content", content}});
        };
        QVERIFY(ready(chat, {made("notas", "md", "# Notas"), made("main.cpp", "code", "int main() {}"),
                             made("informe", "pdf", "# Informe"), edit("notas.md", "# Notas", "# Mis notas")}));
        chat.send(QStringLiteral("hazme unos ficheros"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("It is also on the person's desk as notas.md, a file in "), qPrintable(answer));
        QVERIFY(answer.contains("It is not on the desk. To change it, call create_document again"));
        QCOMPARE(chat.desk()->count(), 2);
        const QString notes = chat.desk()->files().first();
        QCOMPARE(bytesOf(notes), QByteArray("# Mis notas\n"));
        const QVariantList files = chat.messages()->index(1).data(MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 3);
        QCOMPARE(files[0].toMap().value("desk").toString(), notes);
        QVERIFY(!files[2].toMap().contains("desk"));
        // Verlo o guardarlo es el de la mesa, con sus cambios; fuera de ella, el que creó.
        QCOMPARE(chat.previewDocument(files[0].toMap()), notes);
        const QString saved = dir.filePath("guardado.md");
        chat.saveDocument(files[0].toMap(), QUrl::fromLocalFile(saved));
        QCOMPARE(bytesOf(saved), QByteArray("# Mis notas\n"));
        // Al reabrir sigue sabiéndose que está en la mesa.
        const qint64 conversation = chat.currentConversation();
        chat.newConversation();
        chat.openConversation(conversation);
        QCOMPARE(chat.desk()->count(), 2);
        QCOMPARE(chat.messages()->index(1).data(MessageModel::FilesRole).toList()[0].toMap().value("desk").toString(), notes);
        chat.desk()->remove(notes);
        QVERIFY(chat.previewDocument(files[0].toMap()) != notes);
    }

    // Uno de la persona con el mismo nombre no se toca; el que creó el modelo se pone al día.
    void loCreadoNoPisaLoDeLaPersona() {
        QTemporaryDir dir;
        const QString own = file(dir, "notas.md", "lo mío\n");
        ChatSession chat;
        QVERIFY(chat.desk()->add(own).isEmpty());
        const auto made = [](const char* content) {
            return call(QStringLiteral("create_document"), {{"name", "notas"}, {"format", "md"}, {"content", content}});
        };
        QVERIFY(ready(chat, {made("uno")}));
        chat.send(QStringLiteral("hazme unas notas"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(own), QByteArray("lo mío\n"));
        QCOMPARE(chat.desk()->count(), 2);
        const QString created = chat.desk()->files().last();
        QCOMPARE(QFileInfo(created).fileName(), QStringLiteral("notas (2).md"));
        QCOMPARE(bytesOf(created), QByteArray("uno\n"));
    }

    // En un chat sin nada en la mesa, varias búsquedas no le hacen escribir un plan.
    void sinMesaNoSeLePideUnPlan() {
        ChatSession chat;
        QJsonArray calls;
        for (const char* name : {"a.pdf", "b.pdf", "c.pdf", "d.pdf"})
            calls.append(call("create_document", {{"name", name}, {"format", "pdf"}, {"content", "# x"}}));
        QVERIFY(ready(chat, calls));
        chat.send(QStringLiteral("hazme cuatro"));
        QVERIFY(ends(chat));
        QVERIFY(!textAt(chat, 1).contains("call update_plan now"));
    }

    // Con ficheros en la mesa, el mensaje lleva su índice (nombres, palabras y
    // títulos, no el texto) y el modelo tiene las herramientas y el plan. El
    // índice se queda con el mensaje en el que fue y no se repite mientras la
    // mesa no cambie: si en el turno siguiente aquel mensaje llegara sin él, el
    // motor volvería a leer desde ahí (unos 1.000 tokens cada vez, 2026-12-21).
    void elIndiceVaConElMensaje() {
        QTemporaryDir dir;
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "capitulo-1.md", kChapter)).isEmpty());
        QVERIFY(chat.desk()->add(file(dir, "notas.txt", "Ideas sueltas para el final.")).isEmpty());
        QCOMPARE(chat.desk()->count(), 2);
        QVERIFY(ready(chat, {}));
        chat.send(QStringLiteral("¿qué tengo?"));
        QVERIFY(ends(chat));
        QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("The desk:"), qPrintable(answer));
        QVERIFY(answer.contains(QStringLiteral("- capitulo-1.md (8 words)\n  # Capítulo 1 · ## La llegada")));
        QVERIFY(answer.contains("- notas.txt (5 words)"));
        QVERIFY(!answer.contains("Era una vez."));
        for (const char* tool : {"desk_read;", "desk_edit;", "desk_write;", "desk_create;", "update_plan;"})
            QVERIFY2(answer.contains(QLatin1String(tool)), tool);
        chat.send(QStringLiteral("¿y ahora?"));
        QVERIFY(ends(chat));
        answer = textAt(chat, 3);
        // El mensaje anterior sigue con él (la otra vez que sale es la
        // respuesta de antes, que repetía aquel prompt); el de ahora, sin él.
        QCOMPARE(answer.count(QStringLiteral("¿qué tengo?\n\n[The desk:")), 2);
        QVERIFY(answer.contains(QStringLiteral("¿y ahora?")));
        QVERIFY(!answer.contains(QStringLiteral("¿y ahora?\n\n[The desk:")));
        // Con la mesa cambiada, el mensaje nuevo lleva el índice nuevo.
        QVERIFY(chat.desk()->add(file(dir, "final.md", "# Final\n\nY acabó.")).isEmpty());
        chat.send(QStringLiteral("¿y con el final?"));
        QVERIFY(ends(chat));
        answer = textAt(chat, 5);
        QVERIFY(answer.contains(QStringLiteral("¿y con el final?\n\n[The desk:")));
        QVERIFY(answer.contains(QStringLiteral("- final.md (3 words)")));
    }

    // Vaciada la mesa, sus herramientas se quedan en la conversación (si
    // cambian, el motor lee el prompt entero otra vez) y el índice dice que
    // está vacía: el modelo tiene delante uno de antes.
    void vaciarLaMesaNoCambiaLasHerramientas() {
        QTemporaryDir dir;
        ChatSession chat;
        const QString chapter = file(dir, "capitulo-1.md", kChapter);
        QVERIFY(chat.desk()->add(chapter).isEmpty());
        QVERIFY(ready(chat, {}));
        chat.send(QStringLiteral("¿qué tengo?"));
        QVERIFY(ends(chat));
        chat.desk()->remove(chapter);
        QVERIFY(chat.desk()->isEmpty());
        chat.send(QStringLiteral("¿y ahora?"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 3);
        for (const char* tool : {"desk_read;", "update_plan;"})
            QVERIFY2(answer.contains(QLatin1String(tool)), tool);
        QVERIFY2(answer.contains(QStringLiteral("¿y ahora?\n\n[The desk: there are no files on it now.]")),
                 qPrintable(answer));
    }

    // Cambia solo el trozo pedido; lo demás queda byte a byte. La versión de
    // antes se guarda, y volver a ella deja el fichero como estaba.
    void cambiaSoloElTramo() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", kChapter);
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {edit("capitulo-1.md", "Llegó.", "Llegó de noche.")}));
        chat.send(QStringLiteral("que llegue de noche"));
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains("Changed capitulo-1.md: the new text is at lines 7-7"), qPrintable(textAt(chat, 1)));
        QCOMPARE(bytesOf(path), QByteArray("# Capítulo 1\n\nEra una vez.\n\n## La llegada\n\nLlegó de noche.\n"));
        const QVariantList versions = chat.desk()->versions(path);
        QCOMPARE(versions.size(), 1);
        // La fecha es la de guardarla, no la del fichero copiado.
        QVERIFY(versions.first().toMap().value("when").toDateTime().secsTo(QDateTime::currentDateTime()) < 60);
        QVERIFY(chat.desk()->restore(path, versions.first().toMap().value("id").toString()));
        QCOMPARE(bytesOf(path), kChapter);
        // Lo que se deshizo también se puede recuperar.
        QCOMPARE(chat.desk()->versions(path).size(), 2);
    }

    // Un trozo que está dos veces no se cambia: se le dice dónde está cada uno.
    void siEstaDosVecesNoToca() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", "Hola.\nHola.\n");
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {edit("capitulo-1.md", "Hola.", "Adiós.")}));
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains("old_text is in capitulo-1.md 2 times (lines 1, 2)"), qPrintable(textAt(chat, 1)));
        QCOMPARE(bytesOf(path), QByteArray("Hola.\nHola.\n"));
        QVERIFY(chat.desk()->versions(path).isEmpty());
    }

    // Lo que pasó con un capítulo (2026-12-23): el modelo reescribió una escena,
    // señaló solo su principio y la vieja se quedó debajo de la nueva. No se
    // escribe, se le dice cómo, y con el principio y el final sale bien.
    void unaEscenaReescritaNoSeRepite() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-6.md", kScene.toUtf8());
        // La escena nueva, con alguna palabra distinta, como la escribe un modelo.
        const QString again = QString(kPort + "\n\n" + kStorm).replace("tres faroles", "dos faroles") + "\n\nY amaneció.";
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QJsonObject whole = edit("capitulo-6.md", "Nadie habló en un buen rato.", again);
        QJsonObject marked = edit("capitulo-6.md", "La capitana bajó al puerto", again);
        QJsonObject arguments = marked.value("arguments").toObject();
        arguments.insert("old_end", "pagado por adelantado.");
        marked.insert("arguments", arguments);
        QVERIFY(ready(chat, {whole, marked}));
        chat.send(QStringLiteral("reescribe la escena del puerto"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("would have the same text twice"), qPrintable(answer));
        QVERIFY(answer.contains("La capitana bajó al puerto con dos faroles") || answer.contains("La capitana bajó al puerto con tres faroles"));
        const QString now = QString::fromUtf8(bytesOf(path));
        QCOMPARE(now.count("La capitana bajó al puerto"), 1);
        QVERIFY(now.contains("dos faroles") && !now.contains("tres faroles"));
        QVERIFY(now.startsWith("# Capítulo 6\n\n") && now.endsWith("Nadie habló en un buen rato.\n"));
        QCOMPARE(chat.desk()->versions(path).size(), 1);
    }

    // Tampoco reescribiéndolo entero. Lo que ya estaba repetido se puede arreglar.
    void niReescribiendoloEntero() {
        QTemporaryDir dir;
        const QString good = file(dir, "bueno.md", kScene.toUtf8());
        const QString broken = file(dir, "roto.md", (kScene + "\n" + kPort + "\n\n" + kStorm + "\n").toUtf8());
        ChatSession chat;
        QVERIFY(chat.desk()->add(good).isEmpty());
        QVERIFY(chat.desk()->add(broken).isEmpty());
        QVERIFY(ready(chat, {call("desk_write", {{"file", "bueno.md"}, {"content", kScene + "\n" + kPort + "\n\n" + kStorm}}),
                             edit("roto.md", "Nadie habló en un buen rato.", "Nadie habló."),
                             call("desk_write", {{"file", "roto.md"}, {"content", kScene}})}));
        chat.send(QStringLiteral("arréglalos"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(good), kScene.toUtf8());
        QCOMPARE(bytesOf(broken), kScene.toUtf8());
        QCOMPARE(chat.desk()->versions(broken).size(), 2);
    }

    // El final tiene que estar, una vez y sin llevarse un título por delante.
    void elFinalDelPasajeSeComprueba() {
        QTemporaryDir dir;
        const QString text = "# Uno\n\nEmpieza aquí. Sigue. Acaba así.\n\n# Dos\n\nOtra cosa. Acaba allá. Y allá.\n";
        const QString path = file(dir, "a.md", text.toUtf8());
        const auto with = [](const QString& end) {
            return call("desk_edit", {{"file", "a.md"}, {"old_text", "Empieza aquí."}, {"old_end", end}, {"new_text", "Nuevo."}});
        };
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {with("No está."), with("allá."), with("Acaba allá.")}));
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("old_end is not in a.md"), qPrintable(answer));
        QVERIFY(answer.contains("old_end is more than once in a.md"));
        QVERIFY(answer.contains("there is a title, \"# Dos\""));
        QCOMPARE(bytesOf(path), text.toUtf8());
    }

    // Una frase que vuelve, un diálogo corto o un código parecido no son un error.
    void loQueVuelveAPropositoSePuede() {
        using hexcore::detail::newlyRepeated;
        const QString refrain = QStringLiteral("Y el mar, que no sabe de nombres ni de deudas, siguió golpeando la piedra como la había golpeado siempre, sin prisa y sin memoria de nadie, noche tras noche.");
        QVERIFY(newlyRepeated(kScene, kScene + "\n" + refrain + "\n\nOtra cosa.\n\n" + refrain).isEmpty());
        QVERIFY(newlyRepeated({}, QStringLiteral("—¿Quién eres?\n\n—Nadie.\n\n").repeated(40)).isEmpty());
        QVERIFY(newlyRepeated({}, "```\n" + kPort + "\n" + kStorm + "\n```\n\n```\n" + kPort + "\n" + kStorm + "\n```").isEmpty());
        QCOMPARE(newlyRepeated(kScene, kScene + "\n" + kPort + "\n\n" + kStorm).size(), 2);
        // Con las líneas partidas, el párrafo es hasta la línea en blanco.
        const auto wrap = [](const QString& text) {
            QString out;
            int column = 0;
            for (const QString& word : text.split(' ')) {
                column += int(word.size()) + 1;
                out += (column > 60 ? "\n" : " ") + word;
                if (column > 60)
                    column = 0;
            }
            return out.trimmed();
        };
        QCOMPARE(newlyRepeated({}, wrap(kPort) + "\n\n" + wrap(kStorm) + "\n\n" + wrap(kPort) + "\n\n" + wrap(kStorm)).size(), 2);
    }

    // Uno que no está tampoco: se le enseñan las líneas más parecidas.
    void siNoEstaEnseniaLoParecido() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", "La casa era azul y grande.\nEl perro dormía.\n");
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {edit("capitulo-1.md", "La casa era verde", "La casa era roja")}));
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("old_text is not in capitulo-1.md"), qPrintable(answer));
        QVERIFY(answer.contains("The closest lines are:\n1| La casa era azul y grande."));
        QCOMPARE(bytesOf(path), QByteArray("La casa era azul y grande.\nEl perro dormía.\n"));
    }

    // El modelo escribe comillas rectas donde el texto las tiene tipográficas,
    // junta dos líneas o copia el número de línea de desk_read: vale igual.
    void aguantaComillasEspaciosYNumeros() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", QStringLiteral("Dijo: “Ven aquí”,\ny se fue.\nOtra línea.\n").toUtf8());
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {edit("capitulo-1.md", "Dijo: \"Ven aquí\", y se fue.", QStringLiteral("Dijo: “Vete”.")),
                             edit("capitulo-1.md", "3| Otra línea.", "3| La última línea.")}));
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(ends(chat));
        QCOMPARE(QString::fromUtf8(bytesOf(path)), QStringLiteral("Dijo: “Vete”.\nLa última línea.\n"));
    }

    // Un fichero de Windows sigue con sus saltos de línea y su marca UTF-8.
    void respetaComoEstabaEscrito() {
        QTemporaryDir dir;
        const QString path = file(dir, "notas.txt", "\xEF\xBB\xBFuno\r\ndos\r\ntres\r\n");
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {edit("notas.txt", "dos\ntres", "DOS\ntres"),
                             call("desk_edit", {{"file", "notas.txt"}, {"old_text", ""}, {"new_text", "cuatro"}})}));
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(path), QByteArray("\xEF\xBB\xBFuno\r\nDOS\r\ntres\r\ncuatro"));
    }

    // Reescribirlo entero no pide copiar el texto viejo; la versión anterior
    // se guarda igual y la ficha permite deshacerlo.
    void loReescribeEntero() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", kChapter);
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {call("desk_write", {{"file", "capitulo-1.md"}, {"content", "# Capítulo 1\n\nOtra historia.\n"}}),
                             call("desk_write", {{"file", "capitulo-1.md"}, {"content", ""}})}));
        chat.send(QStringLiteral("reescríbelo"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(path), QByteArray("# Capítulo 1\n\nOtra historia.\n"));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("Rewrote capitulo-1.md: it has 4 lines now."), qPrintable(answer));
        QVERIFY(answer.contains("content is empty"));
        const QVariantList cards = chat.messages()->data(chat.messages()->index(1), MessageModel::CardsRole).toList();
        QCOMPARE(cards.size(), 1);
        const QVariantMap card = cards.first().toMap();
        QCOMPARE(card.value("action").toString(), QStringLiteral("edit"));
        QCOMPARE(card.value("removed").toString(), QString::fromUtf8(kChapter));
        QVERIFY(chat.desk()->restore(path, card.value("version").toString()));
        QCOMPARE(bytesOf(path), kChapter);
    }

    // Una llamada larga llega en varios tramos: se sigue hasta cerrarla, más
    // allá del tope de una respuesta, y se aplica entera.
    void unaLlamadaLargaSeAcabaDeEscribir() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", kChapter);
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        const QString content = QStringLiteral("Una línea nueva y larga.\n").repeated(80);
        QVERIFY(startReady(chat, withTools(script({call("desk_write", {{"file", "capitulo-1.md"}, {"content", content}})}))
                                     << "--block" << "300"));
        chat.send(QStringLiteral("reescríbelo"));
        QVERIFY(ends(chat));
        QCOMPARE(QString::fromUtf8(bytesOf(path)), content);
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
    }

    // Si ni así cabe, no se aplica medio cambio: el fichero sigue como estaba
    // y se dice qué cambio se quedó a medias.
    void unaLlamadaCortadaNoSeAplica() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", kChapter);
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        // Escrita a mano: el nombre del fichero va delante, como lo escriben los modelos.
        const QString content = QStringLiteral("Una línea nueva y larga.\\n").repeated(400);
        const QString cut = QStringLiteral("<tool_call>\n{\"name\": \"desk_write\", \"arguments\": {\"file\": "
                                           "\"capitulo-1.md\", \"content\": \"%1\"}}\n</tool_call>").arg(content);
        QVERIFY(startReady(chat, withTools(script({cut})) << "--block" << "300"));
        chat.send(QStringLiteral("reescríbelo"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(path), kChapter);
        const QString note = textAt(chat, 1, MessageModel::NoteRole);
        QVERIFY2(note.contains("The change to capitulo-1.md was cut before it was finished"), qPrintable(note));
    }

    // Lee una sección por su título, sin lo de antes ni lo de después.
    void leeUnaSeccion() {
        QTemporaryDir dir;
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "capitulo-1.md", kChapter + "\n# Capítulo 2\n\nOtra cosa.\n")).isEmpty());
        QVERIFY(ready(chat, {call("desk_read", {{"file", "capitulo-1.md"}, {"section", "la llegada"}})}));
        chat.send(QStringLiteral("lee la llegada"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains(QStringLiteral("capitulo-1.md, lines 5-8 of 12")), qPrintable(answer));
        QVERIFY(answer.contains(QStringLiteral("7| Llegó.")));
        QVERIFY(!answer.contains(QStringLiteral("3| Era una vez.")));
        QVERIFY(!answer.contains(QStringLiteral("Otra cosa.")));
    }

    // Busca una palabra sin mirar mayúsculas ni acentos.
    void buscaUnaPalabra() {
        QTemporaryDir dir;
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "capitulo-1.md", kChapter)).isEmpty());
        QVERIFY(ready(chat, {call("desk_read", {{"file", "capitulo-1.md"}, {"find", "LLEGO"}})}));
        chat.send(QStringLiteral("¿dónde llega?"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains(QStringLiteral("(1 found):\n7| Llegó.")), qPrintable(answer));
    }

    // Un fichero nuevo va junto a los otros y a la mesa, sin pisar a ninguno.
    void creaUnDocumentoNuevo() {
        QTemporaryDir dir;
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "capitulo-1.md", kChapter)).isEmpty());
        const QJsonObject create = call("desk_create", {{"name", "capitulo-2"}, {"content", "# Capítulo 2\n\nSigue."}});
        QVERIFY(ready(chat, {create, call("desk_create", {{"name", "capitulo-2"}, {"content", "Otro."}})}));
        chat.send(QStringLiteral("escribe el segundo"));
        QVERIFY(ends(chat));
        QCOMPARE(bytesOf(dir.filePath("capitulo-2.md")), QByteArray("# Capítulo 2\n\nSigue."));
        QCOMPARE(bytesOf(dir.filePath("capitulo-2 (2).md")), QByteArray("Otro."));
        QCOMPARE(chat.desk()->count(), 3);
        QVERIFY(textAt(chat, 1).contains("Created capitulo-2.md (3 words), and it is on the desk now."));
    }

    // Solo toca ficheros de la mesa, y un PDF solo se lee.
    void soloLoQueEstaEnLaMesaYSeDejaCambiar() {
        QTemporaryDir dir;
        const QString other = file(dir, "otro.md", "No tocar.");
        const QString pdf = file(dir, "informe.pdf", pdfWithPages({"Texto del informe"}));
        ChatSession chat;
        QVERIFY(chat.desk()->add(pdf).isEmpty());
        QVERIFY(ready(chat, {edit("otro.md", "No tocar.", "Tocado."), edit("informe.pdf", "Texto", "Otro")}));
        chat.send(QStringLiteral("cámbialos"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains("\"otro.md\" is not on the desk. The files on it are: informe.pdf."), qPrintable(answer));
        QVERIFY(answer.contains("informe.pdf can only be read"));
        QVERIFY(answer.contains(QRegularExpression("- informe\\.pdf \\(\\d+ words, read only\\)")));
        QCOMPARE(bytesOf(other), QByteArray("No tocar."));
        // Lo que no es texto ni PDF no entra.
        QVERIFY(!chat.desk()->add(file(dir, "foto.docx", QByteArray("PK\x03\x04\0\0rest", 10))).isEmpty());
        QCOMPARE(chat.desk()->count(), 1);
    }

    // La mesa es de la conversación: se guarda con ella, se vacía en una
    // nueva y vuelve al reabrirla.
    void laMesaVaConLaConversacion() {
        QTemporaryDir dir;
        const QString path = file(dir, "capitulo-1.md", kChapter);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(chat.desk()->add(path).isEmpty());
        QVERIFY(ready(chat, {}));
        chat.send(QStringLiteral("hola"));
        QVERIFY(ends(chat));
        const qint64 id = chat.currentConversation();
        QVERIFY(id > 0);
        QCOMPARE(store.deskFiles(id), QStringList{QDir::cleanPath(path)});
        chat.newConversation();
        QCOMPARE(chat.desk()->count(), 0);
        chat.openConversation(id);
        QCOMPARE(chat.desk()->files(), QStringList{QDir::cleanPath(path)});
        // Quitarlo de la mesa no borra el fichero.
        chat.desk()->remove(path);
        QVERIFY(store.deskFiles(id).isEmpty());
        QVERIFY(QFile::exists(path));
    }

    // Una tarea de varios pasos sobre los ficheros: el plan del agente vale
    // igual, y si se para con pasos pendientes se le devuelve el turno.
    void elPlanSigueConLaMesa() {
        QTemporaryDir dir;
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "capitulo-1.md", kChapter)).isEmpty());
        const QJsonArray script{
            plan({step("Repasar el capítulo 1", "done", "sin faltas"), step("Repasar las notas", "pending")}),
            QStringLiteral("Ahora sigo con las notas."),
            plan({step("Repasar el capítulo 1", "done", "sin faltas"), step("Repasar las notas", "done", "releídas")})};
        QVERIFY(ready(chat, script));
        chat.send(QStringLiteral("repásalo todo"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.startsWith(QStringLiteral("Ahora sigo con las notas.")), qPrintable(answer));
        QCOMPARE(answer.count(QStringLiteral("your plan still has steps that are not done:\n2. Repasar las notas")), 1);
        // Y se le explica para documentos, no para compilar.
        QVERIFY(answer.contains("over the desk files"));
        QVERIFY(!answer.contains("see whether this computer can build it"));
    }

    // Con las herramientas de la mesa siempre puestas: que en una charla normal no las
    // use, y que lo que crea lo siga cambiando en la mesa. Se lee, no se exige. Solo con
    // HEXCORE_RUNTIME y HEXCORE_MODEL.
    void conUnModeloDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("solo con HEXCORE_RUNTIME y HEXCORE_MODEL");
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        ChatSession chat;
        chat.setStore(&store);
        chat.start(runtime, model, {"--ctx", "20000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QList<QStringList> talks{
            {"hola", "¿qué es un puntero en C?"},
            {"Hazme un archivo notas.md con tres ideas para cenar", "cambia la segunda por una tortilla", "¿qué hay en la mesa?"},
            {"Escríbeme un programa en Python que diga si un número es primo", "haz que pida el número por teclado"},
            {"Hazme un PDF con una receta de gazpacho", "ponle un diente de ajo más"}};
        for (const QStringList& talk : talks) {
            chat.newConversation();
            for (const QString& said : talk) {
                QElapsedTimer clock;
                clock.start();
                chat.send(said);
                QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 200000);
                QStringList used;
                for (const QJsonValue& round : QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array())
                    for (const QJsonValue& one : round.isArray() ? round.toArray() : QJsonArray{round})
                        used.append(one["name"].toString() + (one["failed"].toBool() ? " (falla)" : ""));
                qInfo().noquote() << "\n>" << said << clock.elapsed() << "ms, usa:" << used.join(", ") << "\n"
                                  << textAt(chat, chat.messages()->rowCount() - 1).left(500);
            }
            for (const QString& path : chat.desk()->files())
                qInfo().noquote() << "EN LA MESA" << path << "\n" << QString::fromUtf8(bytesOf(path)).left(700);
        }
    }
};

QTEST_MAIN(ChatSessionDeskTest)
#include "test_chat_session_desk.moc"
