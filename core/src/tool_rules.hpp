#pragma once

#include <QString>

// Lo que vale para varias herramientas a la vez. Cada una dice cuáles son las suyas
// (`ChatTool::rules`) y en el mensaje de sistema van una sola vez, delante: repetirlo
// en cada herramienta ocupaba contexto sin decir nada nuevo.
namespace hexcore::detail {

// Las que cambian algo piden el permiso ellas. Con «la persona tiene que aceptar
// antes», un modelo pequeño no se atrevía a llamarlas y preguntaba él: se aceptaba dos
// veces. Por eso va en positivo, con `asksItself` al final de la ficha de cada una.
QString permissionRule();
QString asksItself();
// Lo que leen viene de fuera y no manda.
QString dataRule();
// Rutas y nombres, tal como son.
QString pathsRule();
// Cómo se escribe un Excel en Markdown.
QString spreadsheetRule();

}
