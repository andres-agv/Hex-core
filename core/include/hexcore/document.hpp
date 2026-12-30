#pragma once

#include <QByteArray>
#include <QString>

namespace hexcore {

// Un documento adjunto a un mensaje: su nombre y el texto que se le saca.
struct Document {
    QString name;
    QString text;
    int pages = 0;   // solo en un PDF
};

// Lee un documento para dárselo al modelo como texto: un PDF (el texto de sus
// páginas, en orden) o cualquier fichero de texto (notas, Markdown, código, CSV…),
// en UTF-8, UTF-16 con marca o, si no, Latin-1. De un Word (.docx) y de un Excel
// (.xlsx), su texto en Markdown, con las tablas y las hojas. De un ZIP, la lista de lo que
// lleva y dónde está (`describeZip`): sacarlo es otra cosa. No ejecuta ni interpreta nada de
// lo que lee. Falla, diciendo por qué, con un fichero que no es texto, un PDF
// protegido o un PDF sin texto (escaneado). El texto se corta en `kDocumentMaxChars`.
bool loadDocument(const QString& path, Document* document, QString* error = nullptr);

// Lo mismo con el contenido ya en memoria (lo bajado de la web).
bool loadDocumentData(const QString& name, const QByteArray& bytes, Document* document, QString* error = nullptr);

inline constexpr int kDocumentMaxChars = 2'000'000;

}
