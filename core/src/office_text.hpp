#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>

#include "zip_reader.hpp"

class QXmlStreamReader;

// El texto de un Word (.docx) y de un Excel (.xlsx), en Markdown: por dentro son
// XML en un ZIP, así que no hace falta tener Office. Nada de lo que traen se
// ejecuta: ni macros, ni enlaces a otros ficheros. Interno.
namespace hexcore::detail {

// Si por el nombre es uno de los que se leen (docx, xlsx y sus plantillas y
// versiones con macros).
bool isOfficeName(const QString& name);
// Los de antes de 2007 y los que llevan contraseña: por dentro no son un ZIP.
bool isOldOffice(const QByteArray& start);

// Las piezas de un documento de Office y cómo se nombran unas a otras.
class OfficePackage {
public:
    struct Link {
        QString type;     // el final de su tipo: «styles», «worksheet», «hyperlink»…
        QString target;   // la pieza (o la dirección, si es de fuera)
        bool outside = false;
    };

    bool open(const QString& path, QString* why);
    bool has(const QString& part) const { return m_parts.contains(part.toCaseFolded()); }
    // Una pieza descomprimida; vacía si no está o pasa de lo que se lee.
    QByteArray part(const QString& name);
    // La principal: word/document.xml, xl/workbook.xml o como la llame.
    QString mainPart();
    // A qué se refiere cada rId de una pieza.
    QHash<QString, Link> links(const QString& part);

private:
    ZipReader m_zip;
    QHash<QString, int> m_parts;
};

// `path` es el fichero en disco. Vacío, con el porqué, si no se pudo leer.
QString officeText(const QString& path, QString* why);

QString docxText(OfficePackage& package, const QString& main);
QString xlsxText(OfficePackage& package, const QString& main);

// Lo que comparten los dos lectores.
QString attribute(const QXmlStreamReader& xml, const char* name);
// Un texto dentro de una celda de una tabla de Markdown.
QString cellText(QString text);

}
