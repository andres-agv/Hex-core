#include "chat_tools.hpp"

#include <cmath>

#include <QDate>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <utility>

#include "chat_messages.hpp"
#include "hexcore/document_writer.hpp"

namespace hexcore::detail {

namespace {
// Lo más largo que puede ser un documento, en caracteres de Markdown.
const int kMaxDocumentChars = 200000;
}

QJsonObject documentDeclaration() {
    const auto text = [](const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                           {QStringLiteral("description"), description}};
    };
    QJsonObject format = text(QStringLiteral("pdf, docx (Word), xlsx (Excel), txt (plain text), md (Markdown), or code for a "
                                               "source code or data file, with its extension in name."));
    format.insert(QStringLiteral("enum"), QJsonArray{QStringLiteral("pdf"), QStringLiteral("docx"),
                                                     QStringLiteral("xlsx"), QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("code")});
    const QJsonObject properties{
        {QStringLiteral("name"), text(QStringLiteral("The file name, in the person's language. Without extension, "
                                                     "except with format code: main.cpp, data.csv."))},
        {QStringLiteral("format"), format},
        {QStringLiteral("content"), text(QStringLiteral("The whole document in Markdown: headings, paragraphs, "
                                                        "lists, tables, bold, code. With format xlsx, only Markdown "
                                                        "tables, each under a heading that names its sheet, with "
                                                        "formulas for what is calculated: | Total | =SUM(B2:B5) |. "
                                                        "With format code, the exact text of the file and nothing "
                                                        "else."))}};
    const QJsonObject parameters{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"), properties},
        {QStringLiteral("required"),
         QJsonArray{QStringLiteral("name"), QStringLiteral("format"), QStringLiteral("content")}}};
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("create_document")},
                     {QStringLiteral("description"),
                      QStringLiteral("Create a file for the person: a document (PDF, Word, Excel, plain text or Markdown) from "
                                     "Markdown you write, or a code or data file (.cpp, .py, .html, .csv…). It appears under your answer with buttons to view it and "
                                     "save it.")},
                     {QStringLiteral("parameters"), parameters}}}};
}

QJsonObject imageDeclaration() {
    const auto field = [](const char* type, const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QLatin1String(type)},
                           {QStringLiteral("description"), description}};
    };
    QJsonObject aspect = field("string", QStringLiteral("square, landscape or portrait. Square if the person does "
                                                        "not say."));
    aspect.insert(QStringLiteral("enum"), QJsonArray{QStringLiteral("square"), QStringLiteral("landscape"),
                                                     QStringLiteral("portrait")});
    QJsonObject resolution = field("string", QStringLiteral(
        "low (about 0.5 megapixels: 720x720, needs less graphics memory), standard (about 1 megapixel: "
        "1024x1024, 1344x768), high (about 2 megapixels: 1440x1440) or max (up to about 4 megapixels, only to "
        "enlarge the last image with edit). Standard unless the person asks for more resolution in this "
        "message; higher takes longer."));
    resolution.insert(QStringLiteral("enum"), QJsonArray{QStringLiteral("low"), QStringLiteral("standard"),
                                                         QStringLiteral("high"),
                                                         QStringLiteral("max")});
    const QJsonObject properties{
        {QStringLiteral("prompt"),
         field("string", QStringLiteral("What the image shows, in English and in detail: subject, setting, style, "
                                        "lighting, colours and framing. Write it yourself from the conversation."))},
        {QStringLiteral("aspect"), aspect},
        {QStringLiteral("resolution"), resolution},
        {QStringLiteral("transparent"),
         field("boolean", QStringLiteral("true for a transparent background: a logo, icon, sticker or cut-out to "
                                         "put on something else. Also write \"isolated on a transparent background\" "
                                         "in the prompt. Only some image models can do it."))},
        {QStringLiteral("edit"),
         field("boolean", QStringLiteral("true to retouch the last image created in this conversation (colours, "
                                         "light, an object added or removed, more resolution), keeping its "
                                         "composition and point of view. For another viewpoint, angle, framing or "
                                         "scene, leave it out and make a new image."))},
        {QStringLiteral("seed"),
         field("integer", QStringLiteral("The seed of a previous image, with edit, to keep it similar. Leave it "
                                         "out for a new image or a new viewpoint."))}};
    const QJsonObject parameters{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("properties"), properties},
                                 {QStringLiteral("required"), QJsonArray{QStringLiteral("prompt")}}};
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("create_image")},
                     {QStringLiteral("description"),
                      QStringLiteral("Create an image for the person with the image model on their computer. It is "
                                     "shown in the chat under your answer.")},
                     {QStringLiteral("parameters"), parameters}}}};
}

QString documentInstructions() {
    return QStringLiteral(
        "When the user asks for a document or a file that you write (a PDF, a Word document, a text file, a "
        "report, a letter, a CV, a summary or notes on a topic), create it with create_document: put the whole document in its "
        "content as Markdown, with headings, lists and tables where they help. Do not paste the document in your "
        "answer as well: after creating it, say in one or two sentences what it contains. For normal answers, "
        "explanations, write in the chat without tools. A program, a script, a web page or a data file that the "
        "person is going to use goes in files, not pasted in the chat: call create_document once for each file, all "
        "of them in the same answer, with format code and its real name (main.cpp, style.css, data.csv), never "
        ".txt. Write code in the chat only for a short example or to explain something. For a spreadsheet use format xlsx: "
        "one Markdown table per sheet, each under a heading with its name, and all the sheets in the same call (they are one "
        "file, and none can be added later). Plain numbers (1234.5) and dates as 2026-03-31. Everything that is "
        "calculated (totals, balances, averages) is a formula, never a number you worked out: in English with commas, "
        "=SUM(B3:B6), =B2-B7, =AVERAGE('Year 2026'!B7:D7). The header is row 1 and the data starts in row 2: count the "
        "rows, so that each formula uses the cells it should (total expenses leaves out the income).\n");
}

QString imageInstructions() {
    return QStringLiteral(
        "When the user asks for an image (a picture, drawing, illustration, photo, logo, wallpaper), create it with "
        "create_image. Write the prompt yourself in English and in detail: subject, setting, style, lighting, "
        "colours and framing. Fill in the creative details yourself; ask only when something essential is missing, "
        "never about every detail. To retouch the last image (\"make it darker\", \"add a hat\"), call create_image "
        "with edit set to true, the whole prompt rewritten with the change and the same seed. Editing keeps the "
        "composition and point of view, so for another viewpoint, angle, framing or scene (\"from street level\", "
        "\"a close-up\") make a new image, without edit or seed. When you decide to create or change an image, "
        "call create_image in that same answer: never say that you are going to make it, or ask the person to "
        "wait, and end your answer without the call. When the person accepts something you proposed (\"ok\", "
        "\"go ahead\"), call create_image right away. Images are made at "
        "about 1 megapixel unless you set resolution, and a new image is made at most at about 2 megapixels "
        "(resolution high): larger in one go, the image model repeats the subject (two cars, two galaxies). "
        "Resolution max (up to about 4 megapixels, 2048x2048 square, 2688x1536 landscape) only enlarges the last "
        "image: call create_image with edit set to true, the same prompt and seed, and resolution max; 4K (8 "
        "megapixels) is not possible. Set high only when the person asks for more resolution, detail or a "
        "wallpaper in that message; otherwise leave resolution out. If the graphics card has no memory for the "
        "size, the image is made at the largest that fits; if not even the standard size fits, the tool says so "
        "and you can try again once with resolution low. "
        "For a logo, icon or sticker with no background, set transparent to true and write \"isolated on a "
        "transparent background\" in the prompt. "
        "After creating it, say in one short sentence that it is ready; do not repeat the prompt or what you "
        "said before the call.\n");
}

QString toolInstructions(const QStringList& paragraphs) {
    const QString today =
        QLocale(QLocale::English).toString(QDate::currentDate(), QStringLiteral("dddd, d MMMM yyyy"));
    return QStringLiteral("You are an assistant that runs on the user's computer. Today is %1.\n").arg(today) +
           paragraphs.join(QString()) + QStringLiteral("Answer in the language the user writes in.");
}

ToolResult createDocument(const ToolCall& call, bool last) {
    ToolResult result;
    const auto argument = [&](const char* name) {
        return call.arguments.value(QLatin1String(name)).toString();
    };
    // Un fichero de código o de datos va tal cual, con su extensión.
    const QString code = codeFileName(argument("name"), argument("format"));
    const QString format = code.isEmpty() ? normalizedDocumentFormat(argument("format")) : QStringLiteral("code");
    QString content = code.isEmpty() ? argument("content") : codeText(argument("content"));
    if (format == QLatin1String("txt"))   // la sangría de su primera línea se queda
        content.remove(QRegularExpression(QStringLiteral("^(?:[ \\t]*\\r?\\n)+|\\s+$")));
    else if (code.isEmpty())
        content = content.trimmed();
    if (format.isEmpty()) {
        result.failed = true;
        result.text = QStringLiteral("Error: format must be pdf, docx, xlsx, txt or md, or code with a text extension in name "
                                     "(main.cpp, data.csv). Programs already compiled cannot be created.");
        return result;
    }
    if (content.trimmed().isEmpty()) {
        result.failed = true;
        result.text = QStringLiteral("Error: create_document needs the whole document in content, as Markdown.");
        return result;
    }
    if (content.size() > kMaxDocumentChars) {
        result.failed = true;
        result.text = QStringLiteral("Error: the document is too long (%1 characters; at most %2). Make it shorter.")
                          .arg(content.size()).arg(kMaxDocumentChars);
        return result;
    }
    // Sin nombre, el de su primer título.
    QString name = argument("name").trimmed();
    if (name.isEmpty()) {
        static const QRegularExpression heading(QStringLiteral("^\\s{0,3}#{1,6}\\s+(.+?)\\s*#*\\s*$"),
                                                QRegularExpression::MultilineOption);
        name = heading.match(content).captured(1);
    }
    const QString file = code.isEmpty() ? documentFileName(name, format) : code;
    const QString title = QFileInfo(file).completeBaseName();
    const QString sheets = format == QLatin1String("xlsx") ? describeWorkbook(content, title) : QString();
    if (format == QLatin1String("xlsx") && sheets.isEmpty()) {
        result.failed = true;
        result.text = QStringLiteral("Error: an Excel needs at least one Markdown table in content: | a | b |, then "
                                     "|---|---|, then its rows. Each table is a sheet, named by the heading above it.");
        return result;
    }
    const QString mistakes = sheets.isEmpty() ? QString() : workbookMistakes(content, title);
    QJsonObject document{{QStringLiteral("name"), file},
                         {QStringLiteral("format"), format},
                         {QStringLiteral("title"), title},
                         {QStringLiteral("content"), content}};
    if (!mistakes.isEmpty())
        document.insert(QStringLiteral("wrong"), true);
    result.extra.insert(QStringLiteral("document"), document);
    if (!mistakes.isEmpty() && !last) {
        result.text = QStringLiteral("The Excel \"%1\" is not finished: some formulas are wrong.\n%2\nCall create_document "
                                     "again now with the same name and the whole content corrected, and check the other "
                                     "formulas against those rows and columns too: it replaces this one. Do not answer the "
                                     "person before that.").arg(file, mistakes);
        return result;
    }
    result.text = QStringLiteral("The document \"%1\" was created (%2) and is offered to the person under your "
                                 "answer, with buttons to view it and to save it on their computer. It contains: "
                                 "%3. Tell them in one or two sentences what it contains; do not paste it again.")
                      .arg(file, code.isEmpty() ? format.toUpper() : QStringLiteral("saved exactly as you wrote it"),
                           !sheets.isEmpty() ? sheets : code.isEmpty() ? describeDocument(content)
                                          : QStringLiteral("%1 lines").arg(content.trimmed().count(QLatin1Char('\n')) + 1));
    if (!mistakes.isEmpty())
        result.text += QStringLiteral("\nBut these formulas are still wrong:\n%1\nDo not correct them again: tell the person "
                                      "which cells they have to check.").arg(mistakes);
    return result;
}

QSize fitImageSize(QSize size, const ImageInfo& caps) {
    const int multiple = qMax(1, caps.sizeMultiple);
    const double pixels = double(size.width()) * size.height();
    if (caps.maxPixels > 0 && pixels > double(caps.maxPixels)) {
        const double k = std::sqrt(double(caps.maxPixels) / pixels);
        size = QSize(int(size.width() * k), int(size.height() * k));
    }
    const int least = (256 + multiple - 1) / multiple * multiple;
    const auto snap = [&](int value) { return qMax(least, value / multiple * multiple); };
    return QSize(snap(size.width()), snap(size.height()));
}

qint64 freshImagePixels(const ImageInfo& caps) {
    const qint64 fresh = caps.nativePixels > 0 ? caps.nativePixels : 2097152;
    return caps.maxPixels > 0 ? qMin(fresh, caps.maxPixels) : fresh;
}

QSize imageSize(const QString& aspect, const QString& resolution, const QSize& last, ImageInfo caps,
                bool fromReference) {
    if (!fromReference)
        caps.maxPixels = freshImagePixels(caps);
    double ratio = 1.0;
    QSize standard(1024, 1024);
    if (aspect == QLatin1String("landscape")) {
        ratio = 1344.0 / 768.0;
        standard = QSize(1344, 768);
    } else if (aspect == QLatin1String("portrait")) {
        ratio = 768.0 / 1344.0;
        standard = QSize(768, 1344);
    } else if (aspect.isEmpty() && last.isValid()) {
        if (resolution.isEmpty())
            return fitImageSize(last, caps);
        ratio = double(last.width()) / last.height();
        standard = QSize(int(std::lround(std::sqrt(1048576.0 * ratio))),
                         int(std::lround(std::sqrt(1048576.0 / ratio))));
    }
    const double most = caps.maxPixels > 0 ? double(caps.maxPixels) : 4194304.0;
    double target = 0;
    if (resolution == QLatin1String("max"))
        target = most;
    else if (resolution == QLatin1String("high"))
        target = qMin(most, 2097152.0);
    else if (resolution == QLatin1String("low"))
        target = qMin(most, 524288.0);
    if (target <= 0)
        return fitImageSize(standard, caps);
    return fitImageSize(QSize(int(std::sqrt(target * ratio)), int(std::sqrt(target / ratio))), caps);
}

QJsonArray parseRounds(const QString& json) {
    return json.isEmpty() ? QJsonArray() : QJsonDocument::fromJson(json.toUtf8()).array();
}

QVariantList roundSources(const QJsonArray& rounds) {
    QVariantList labels;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QString url = call[QLatin1String("url")].toString();
            if (!url.isEmpty())
                labels.append(sourceLabel(call[QLatin1String("title")].toString(), url));
        }
    return labels;
}

QVariantList roundUsage(const QJsonArray& rounds) {
    QVariantList usage;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QString name = call[QLatin1String("name")].toString();
            if (name.isEmpty() || call[QLatin1String("declined")].toBool())
                continue;
            double ms = call[QLatin1String("ms")].toDouble();
            if (ms <= 0)
                ms = call[QLatin1String("image")].toObject().value(QLatin1String("ms")).toDouble();
            const bool failed = call[QLatin1String("failed")].toBool();
            qsizetype at = 0;
            while (at < usage.size() && usage.at(at).toMap().value(QStringLiteral("name")).toString() != name)
                ++at;
            if (at == usage.size())
                usage.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("count"), 0},
                                         {QStringLiteral("ms"), 0.0}, {QStringLiteral("failed"), 0}});
            QVariantMap entry = usage.at(at).toMap();
            entry[QStringLiteral("count")] = entry.value(QStringLiteral("count")).toInt() + 1;
            entry[QStringLiteral("ms")] = entry.value(QStringLiteral("ms")).toDouble() + ms;
            entry[QStringLiteral("failed")] = entry.value(QStringLiteral("failed")).toInt() + (failed ? 1 : 0);
            usage[at] = entry;
        }
    return usage;
}

void addCard(QVariantList* cards, const QVariantMap& card) {
    for (QVariant& other : *cards) {
        const QVariantMap had = other.toMap();
        const auto same = [&](const char* key) { return had.value(QLatin1String(key)) == card.value(QLatin1String(key)); };
        // Una ficha nueva del mismo sitio y día (el tiempo) o el plan puesto al
        // día ocupan el lugar de la de antes; cada cambio de la mesa es otra.
        if (same("kind") && same("place") && same("region") && same("date") && same("path") && same("version")) {
            other = card;
            return;
        }
    }
    cards->append(card);
}

QVariantList roundCards(const QJsonArray& rounds) {
    QVariantList cards;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QVariantMap card = call[QLatin1String("card")].toObject().toVariantMap();
            if (!card.isEmpty())
                addCard(&cards, card);
        }
    return cards;
}

void addFile(QVariantList* files, const QVariantMap& label) {
    for (QVariant& known : *files) {
        const QVariantMap file = known.toMap();
        if (file.value(QStringLiteral("url")) == label.value(QStringLiteral("url")))
            return;
        if (file.value(QStringLiteral("wrong")).toBool() && label.value(QStringLiteral("document")).toBool() &&
            file.value(QStringLiteral("name")) == label.value(QStringLiteral("name"))) {
            known = label;
            return;
        }
    }
    files->append(label);
}

QVariantList roundFiles(const QJsonArray& rounds) {
    QVariantList labels;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QJsonObject document = call[QLatin1String("document")].toObject();
            if (!document.isEmpty()) {
                QVariantMap label = documentLabel(document);
                if (call[QLatin1String("lead")].toInt() > 0)
                    label.insert(QStringLiteral("said"), call[QLatin1String("lead")].toInt());
                if (call.toObject().contains(QLatin1String("seq")))
                    label.insert(QStringLiteral("seq"), call[QLatin1String("seq")].toInt());
                addFile(&labels, label);
                continue;
            }
            const QJsonObject file = call[QLatin1String("file")].toObject();
            const QString url = file[QLatin1String("url")].toString();
            if (!url.isEmpty()) {
                QVariantMap label = fileLabel(file);
                if (call[QLatin1String("lead")].toInt() > 0)
                    label.insert(QStringLiteral("said"), call[QLatin1String("lead")].toInt());
                if (call.toObject().contains(QLatin1String("seq")))
                    label.insert(QStringLiteral("seq"), call[QLatin1String("seq")].toInt());
                addFile(&labels, label);
            }
        }
    return labels;
}

QVariantList roundCommands(const QJsonArray& rounds) {
    QVariantList commands;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray())
            if (const QJsonObject command = call[QLatin1String("command")].toObject(); !command.isEmpty())
                commands.append(command.toVariantMap());
    return commands;
}

QJsonArray roundMessages(const QJsonArray& rounds, bool current) {
    QJsonArray messages;
    for (qsizetype r = 0; r < rounds.size(); ++r) {
        const QJsonArray calls = rounds.at(r).toArray();
        QJsonArray toolCalls, replies;
        for (qsizetype i = 0; i < calls.size(); ++i) {
            const QString id = QStringLiteral("call_%1_%2").arg(r).arg(i);
            toolCalls.append(QJsonObject{
                {QStringLiteral("id"), id},
                {QStringLiteral("type"), QStringLiteral("function")},
                {QStringLiteral("function"),
                 QJsonObject{{QStringLiteral("name"), calls.at(i)[QLatin1String("name")].toString()},
                             {QStringLiteral("arguments"), calls.at(i)[QLatin1String("arguments")].toObject()}}}});
            replies.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                                       {QStringLiteral("tool_call_id"), id},
                                       // El id se repite en cada mensaje: la plantilla que busca por él
                                       // a quién responde (Muse Glimmer) daba con otra llamada.
                                       {QStringLiteral("name"), calls.at(i)[QLatin1String("name")].toString()},
                                       {QStringLiteral("content"), calls.at(i)[QLatin1String("result")].toString()}});
        }
        const QString text = current && !calls.isEmpty() ? calls.at(0)[QLatin1String("said")].toString() : QString();
        QJsonObject said{{QStringLiteral("role"), QStringLiteral("assistant")},
                         {QStringLiteral("content"), text},
                         {QStringLiteral("tool_calls"), toolCalls}};
        const QString thinking = calls.isEmpty() ? QString() : calls.at(0)[QLatin1String("thinking")].toString();
        if (!thinking.isEmpty())
            said.insert(QStringLiteral("reasoning_content"), thinking);
        messages.append(said);
        for (const QJsonValue& reply : std::as_const(replies))
            messages.append(reply);
    }
    return messages;
}

}
