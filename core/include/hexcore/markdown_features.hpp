#pragma once

// Las opciones de Markdown con las que Hex pinta y convierte texto: las de
// GitHub, sin HTML y sin cabecera de metadatos. Qt toma lo que va entre un
// «---» al principio y el siguiente «---» como cabecera (front matter) y no lo
// pinta: una respuesta que empezaba con una raya perdía todo lo de antes de la
// segunda (2026-12-21, un capítulo entero desapareció al acabar).

#include <QTextDocument>

namespace hexcore {

inline QTextDocument::MarkdownFeatures markdownFeatures() {
    // QTextMarkdownImporter::FeatureFrontMatter, que no es pública.
    constexpr int kFrontMatter = 0x100000;
    return QTextDocument::MarkdownFeatures((QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML) &
                                           ~kFrontMatter);
}

}
