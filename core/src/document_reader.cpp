#include "document_reader.hpp"

#include "tool_rules.hpp"

#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "text_fold.hpp"

namespace hexcore::detail {

namespace {

// Cuánto se lee de una vez como mucho, y por debajo de cuánto no merece la pena.
const qsizetype kMaxRead = 10000;
const qsizetype kMinRead = 700;
// Lo que ocupa lo que se dice alrededor del texto.
const qsizetype kWrapping = 300;
// Al buscar: de qué tamaño son los trozos que se comparan, cuánto se da de más
// a cada lado del elegido y cuántos se dan.
const qsizetype kBlock = 700;
const qsizetype kAround = 150;
const int kMaxHits = 6;

const QLatin1String kReading("reading");

QString argument(const ToolCall& call, const char* name) {
    const QJsonValue value = call.arguments.value(QLatin1String(name));
    return (value.isDouble() ? QString::number(qint64(value.toDouble())) : value.toString()).trimmed();
}

// Un nombre de fichero dentro de una frase para el modelo.
QString quoted(const QString& name) {
    return QLatin1Char('"') + name.simplified().replace(QLatin1Char('"'), QLatin1Char('\'')) + QLatin1Char('"');
}

// Retrocede desde `end` hasta el último salto de línea o espacio, si lo hay
// cerca: no se parte una palabra, ni un carácter de dos unidades.
qsizetype cutAt(const QString& text, qsizetype start, qsizetype end) {
    if (end >= text.size())
        return text.size();
    const qsizetype least = start + (end - start) * 4 / 5;
    for (const QChar mark : {QLatin1Char('\n'), QLatin1Char(' ')}) {
        const qsizetype at = text.lastIndexOf(mark, end - 1);
        if (at >= least)
            return at + 1;
    }
    return text.at(end).isLowSurrogate() ? end - 1 : end;
}

}

void DocumentReader::add(const QString& name, const QString& text, qsizetype given) {
    const qsizetype start = qBound<qsizetype>(0, given, text.size());
    for (Paper& paper : m_documents)
        if (paper.name == name) {
            paper = {name, text, start, start};
            return;
        }
    m_documents.append({name, text, start, start});
}

void DocumentReader::resume(const QJsonArray& rounds) {
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QJsonObject reading = call[kReading].toObject();
            for (Paper& paper : m_documents)
                if (!reading.isEmpty() && paper.name == reading[QLatin1String("name")].toString())
                    paper.next = qBound<qsizetype>(0, qsizetype(reading[QLatin1String("next")].toDouble()), paper.text.size());
        }
}

bool DocumentReader::hasMore() const {
    return std::any_of(m_documents.cbegin(), m_documents.cend(), [](const Paper& p) { return p.given < p.text.size(); });
}

QJsonArray DocumentReader::declarations() const {
    const auto param = [](const char* type, const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QLatin1String(type)}, {QStringLiteral("description"), description}};
    };
    const QJsonObject properties{
        {QStringLiteral("name"), param("string", QStringLiteral("Name of the document. Not needed if there is only one."))},
        {QStringLiteral("search"),
         param("string", QStringLiteral("Words to find inside it, in the language of the document. Returns the passages "
                                        "that match best, with their positions."))},
        {QStringLiteral("from"),
         param("integer", QStringLiteral("Position to read from, as given by this tool. Without it, reading goes on "
                                         "where it stopped."))}};
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("read_document")},
                     {QStringLiteral("description"),
                      QStringLiteral("Read more of a document the person attached to this conversation, or search inside "
                                     "it. With no arguments it goes on reading where it stopped.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"), properties},
                                  {QStringLiteral("required"), QJsonArray{}}}}}}}};
}

// Sin nada que cambie al leer (por dónde va): cambiaría el principio del prompt
// y el motor lo reprocesaría entero en cada mensaje.
QString DocumentReader::instructions() const {
    QStringList list;
    for (const Paper& paper : m_documents)
        list.append(QStringLiteral("%1 (%2 characters, the first %3 given with their message)")
                        .arg(quoted(paper.name)).arg(paper.text.size()).arg(paper.given));
    return QStringLiteral(
               "The person attached to this conversation: %1. You only know what was given and what you read with "
               "read_document. When they ask you to read more, or about something that is not in what you have, use "
               "read_document, not the web: search for the words the document would use, in its own language, or go on "
               "reading where you stopped. A long document does not fit whole: read the parts that matter and say "
               "which part you read.\n")
        .arg(list.join(QStringLiteral("; ")));
}

QStringList DocumentReader::rules() const {
    return {dataRule()};
}

ToolActivity DocumentReader::writing() const {
    return {tr("Looking at the document…"), QStringLiteral("document")};
}

ToolActivity DocumentReader::running(const ToolCall& call) const {
    const QString wanted = argument(call, "search");
    return {wanted.isEmpty() ? tr("Reading the document…") : tr("Searching the document: %1").arg(wanted.simplified().left(80)),
            QStringLiteral("document")};
}

ToolActivity DocumentReader::afterwards() const {
    return {tr("Reading the document…"), QStringLiteral("document")};
}

QString DocumentReader::unavailable() const {
    return QStringLiteral("Error: there is no attached document with more to read in this conversation. Answer with "
                          "what you have.");
}

// Seguir leyendo es la misma llamada y otro trozo.
bool DocumentReader::repeatable(const ToolCall& call) const {
    return argument(call, "search").isEmpty() && argument(call, "from").isEmpty();
}

DocumentReader::Paper* DocumentReader::find(const ToolCall& call, QString* why) {
    const QString name = argument(call, "name");
    if (m_documents.size() == 1)
        return &m_documents.first();
    for (Paper& paper : m_documents)
        if (paper.name.compare(name, Qt::CaseInsensitive) == 0)
            return &paper;
    if (!name.isEmpty())
        for (Paper& paper : m_documents)
            if (paper.name.contains(name, Qt::CaseInsensitive))
                return &paper;
    QStringList names;
    for (const Paper& paper : std::as_const(m_documents))
        names.append(quoted(paper.name));
    *why = names.isEmpty() ? unavailable()
                           : QStringLiteral("Error: say which document in name. They are: %1.").arg(names.join(QStringLiteral(", ")));
    return nullptr;
}

void DocumentReader::run(const ToolCall& call, const ToolContext& context) {
    QString why;
    Paper* paper = find(call, &why);
    if (!paper) {
        emit finished(failure(call, why));
        return;
    }
    const qsizetype room = qMin<qsizetype>(context.room - kWrapping, kMaxRead);
    if (room < kMinRead) {
        emit finished(failure(call, QStringLiteral("Error: there is no room left in the conversation to read more. "
                                                   "Answer now with what you have.")));
        return;
    }
    const QString wanted = argument(call, "search");
    if (wanted.isEmpty())
        read(call, *paper, room);
    else
        search(call, *paper, wanted, room);
}

void DocumentReader::read(const ToolCall& call, Paper& paper, qsizetype room) {
    const QString asked = argument(call, "from");
    bool number = false;
    qsizetype start = asked.toLongLong(&number);
    if (asked.isEmpty())
        start = paper.next;
    else if (!number || start < 0) {
        emit finished(failure(call, QStringLiteral("Error: from must be a position given by this tool, or 0 for the beginning.")));
        return;
    }
    if (start >= paper.text.size()) {
        emit finished(failure(call, QStringLiteral("The end of %1 has been reached: it has %2 characters. Use from=0 to start "
                                                   "again, or search.").arg(quoted(paper.name)).arg(paper.text.size())));
        return;
    }
    if (paper.text.at(start).isLowSurrogate())
        --start;
    const qsizetype end = cutAt(paper.text, start, start + room);
    paper.next = end;
    ToolResult result = resultFor(call);
    result.extra.insert(kReading, QJsonObject{{QStringLiteral("name"), paper.name}, {QStringLiteral("next"), double(end)}});
    result.text = QStringLiteral("%1, characters %2 to %3 of %4:\n\n%5\n\n%6")
                      .arg(quoted(paper.name)).arg(start).arg(end).arg(paper.text.size())
                      .arg(paper.text.mid(start, end - start).trimmed(),
                           end < paper.text.size()
                               ? QStringLiteral("[It continues: go on with read_document and from=%1.]").arg(end)
                               : QStringLiteral("[End of the document.]"));
    emit finished(result);
}

// Se parte en trozos y gana el que tiene más palabras de las pedidas, contando
// más las que salen en pocos trozos; la frase tal cual, por delante de todo.
void DocumentReader::search(const ToolCall& call, const Paper& paper, const QString& wanted, qsizetype room) {
    QList<qsizetype> origin;
    const QString text = fold(paper.text, &origin);
    static const QRegularExpression gap(QStringLiteral("[^\\p{L}\\p{N}]+"), QRegularExpression::UseUnicodePropertiesOption);
    const QStringList all = fold(wanted).split(gap, Qt::SkipEmptyParts);
    QStringList words;
    for (QString word : all) {
        if (word.size() < 3 && all.size() > 1)
            continue;
        // Un plural también vale por su singular.
        if (word.size() > 4 && word.endsWith(QLatin1Char('s')))
            word.chop(1);
        if (!words.contains(word))
            words.append(word);
    }
    const QString phrase = all.size() > 1 ? fold(wanted).simplified() : QString();
    struct Block {
        qsizetype at = 0;
        double score = 0;
    };
    const int count = int((text.size() + kBlock - 1) / kBlock);
    QList<Block> blocks(count);
    for (int i = 0; i < count; ++i)
        blocks[i].at = i * kBlock;
    for (const QString& word : std::as_const(words)) {
        QSet<int> in;
        for (qsizetype at = text.indexOf(word); at >= 0; at = text.indexOf(word, at + word.size()))
            in.insert(int(at / kBlock));
        const double weight = in.isEmpty() ? 0 : std::log(1.0 + double(count) / double(in.size()));
        for (const int i : std::as_const(in))
            blocks[i].score += weight;
    }
    if (!phrase.isEmpty())
        for (qsizetype at = text.indexOf(phrase); at >= 0; at = text.indexOf(phrase, at + phrase.size()))
            blocks[int(at / kBlock)].score += 100;
    blocks.removeIf([](const Block& b) { return b.score <= 0; });
    if (blocks.isEmpty()) {
        emit finished(failure(call, QStringLiteral("Nothing found in %1 for \"%2\". Try other words, the ones the document "
                                                   "would use and in its own language.").arg(quoted(paper.name), wanted.left(200))));
        return;
    }
    const int found = int(blocks.size());
    std::stable_sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.score > b.score; });
    const qsizetype each = kBlock + 2 * kAround;
    blocks.resize(qMin<qsizetype>(blocks.size(), qBound<qsizetype>(1, room / (each + 40), qsizetype(kMaxHits))));
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.at < b.at; });
    ToolResult result = resultFor(call);
    result.text = QStringLiteral("%1, %2 characters. Passages for \"%3\" (%4 of %5 that match):\n")
                      .arg(quoted(paper.name)).arg(paper.text.size()).arg(wanted.left(200)).arg(blocks.size()).arg(found);
    qsizetype last = 0;
    for (const Block& block : std::as_const(blocks)) {
        // Del texto sin acentos al de verdad; dos seguidos no repiten lo común.
        const qsizetype from = qMax(last, origin.at(qMax<qsizetype>(0, block.at - kAround)));
        const qsizetype to = origin.at(qMin(text.size() - 1, block.at + kBlock + kAround)) + 1;
        qsizetype start = from;
        if (start > 0 && start > last) {
            const qsizetype space = paper.text.indexOf(QLatin1Char(' '), start);
            if (space >= 0 && space < start + 40)
                start = space + 1;
        }
        const qsizetype end = cutAt(paper.text, start, qMin(to, start + room));
        last = end;
        result.text += QStringLiteral("\n[characters %1 to %2]\n%3\n").arg(start).arg(end).arg(paper.text.mid(start, end - start).trimmed());
    }
    result.text += QStringLiteral("\n[To read on from one of them, use read_document with from set to its position.]");
    emit finished(result);
}

}
