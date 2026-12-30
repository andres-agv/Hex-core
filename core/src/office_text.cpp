#include "office_text.hpp"

#include <QFileInfo>
#include <QUrl>
#include <QXmlStreamReader>

#include "hexcore/document.hpp"

namespace hexcore::detail {

namespace {
// Lo más que se descomprime de una pieza: más es una bomba o un libro de datos
// que no cabría en ninguna conversación.
const qint64 kMaxPart = 96 * 1024 * 1024;

QString folderOf(const QString& part) {
    return part.section(QLatin1Char('/'), 0, -2);
}

// Una pieza nombrada desde otra: «../media/a.png», «/word/styles.xml».
QString resolved(const QString& from, const QString& target) {
    QStringList parts = target.startsWith(QLatin1Char('/')) ? QStringList()
                                                            : folderOf(from).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& step : target.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (step == QLatin1String("..")) {
            if (!parts.isEmpty())
                parts.removeLast();
        } else if (step != QLatin1String(".")) {
            parts.append(step);
        }
    }
    return parts.join(QLatin1Char('/'));
}
}

bool isOfficeName(const QString& name) {
    static const QStringList known{QStringLiteral("docx"), QStringLiteral("docm"), QStringLiteral("dotx"),
                                   QStringLiteral("dotm"), QStringLiteral("xlsx"), QStringLiteral("xlsm"),
                                   QStringLiteral("xltx"), QStringLiteral("xltm")};
    return known.contains(QFileInfo(name).suffix().toLower());
}

bool isOldOffice(const QByteArray& start) {
    return start.startsWith(QByteArray("\xD0\xCF\x11\xE0", 4));
}

QString attribute(const QXmlStreamReader& xml, const char* name) {
    // Sin mirar el espacio de nombres: hay dos (el de siempre y el «estricto»).
    for (const QXmlStreamAttribute& a : xml.attributes())
        if (a.name() == QLatin1String(name))
            return a.value().toString();
    return {};
}

QString cellText(QString text) {
    text.replace(QLatin1Char('|'), QLatin1String("\\|"));
    return text.simplified();
}

bool OfficePackage::open(const QString& path, QString* why) {
    if (!m_zip.open(path)) {
        *why = m_zip.error();
        return false;
    }
    for (int i = 0; i < m_zip.entries().size(); ++i)
        m_parts.insert(m_zip.entries().at(i).name.toCaseFolded(), i);
    return true;
}

QByteArray OfficePackage::part(const QString& name) {
    const int at = m_parts.value(name.toCaseFolded(), -1);
    return at < 0 ? QByteArray() : m_zip.read(m_zip.entries().at(at), kMaxPart);
}

QHash<QString, OfficePackage::Link> OfficePackage::links(const QString& name) {
    QHash<QString, Link> out;
    const QString folder = folderOf(name);
    QXmlStreamReader xml(part((folder.isEmpty() ? QString() : folder + QLatin1Char('/')) + QStringLiteral("_rels/") +
                              name.section(QLatin1Char('/'), -1) + QStringLiteral(".rels")));
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("Relationship"))
            continue;
        Link link;
        link.type = attribute(xml, "Type").section(QLatin1Char('/'), -1);
        link.outside = attribute(xml, "TargetMode") == QLatin1String("External");
        const QString target = attribute(xml, "Target");
        link.target = link.outside ? target : resolved(name, QUrl::fromPercentEncoding(target.toUtf8()));
        out.insert(attribute(xml, "Id"), link);
    }
    return out;
}

QString OfficePackage::mainPart() {
    for (const Link& link : links(QString()))
        if (link.type == QLatin1String("officeDocument"))
            return link.target;
    return {};
}

QString officeText(const QString& path, QString* why) {
    OfficePackage package;
    if (!package.open(path, why))
        return {};
    const QString main = package.mainPart();
    // Qué es lo dice lo de dentro y no la extensión.
    QXmlStreamReader xml(package.part(main));
    if (!xml.readNextStartElement()) {
        *why = QStringLiteral("it is damaged");
        return {};
    }
    const QString text = xml.name() == QLatin1String("document")   ? docxText(package, main)
                         : xml.name() == QLatin1String("workbook") ? xlsxText(package, main)
                                                                   : QString();
    return text.left(kDocumentMaxChars);
}

}
