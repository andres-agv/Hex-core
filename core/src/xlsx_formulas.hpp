#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Las fórmulas de un Excel que se va a escribir, siempre sin el «=». Interno.
namespace hexcore::detail {

// Como las guarda el fichero: en inglés y con comas.
QString inEnglish(QString formula);
// Lo que admite Excel de nombre de hoja: 31 letras, sin ciertos signos.
QString sheetName(QString name);
// Cuál es la hoja que el modelo llama así: «Hoja 1: Gastos» es también «Gastos» y
// «Hoja 1». Vacío si ninguna, o si podría ser más de una.
QString sheetCalled(const QString& name, const QStringList& sheets);
// La primera hoja que nombra y no está; vacío si están todas.
QString missingSheet(const QString& formula, const QStringList& sheets);
// Con el nombre de verdad de cada hoja y sus comillas:
// Ingresos y gastos!D2 → 'Ingresos y gastos'!D2.
QString quotedSheets(const QString& formula, const QStringList& sheets);
// Si Excel la va a entender y no sale del libro.
bool soundFormula(const QString& formula, const QStringList& sheets);
// Si se escribió como fórmula, esté bien o mal: usa una celda, una función o son
// solo cuentas. Un «==», un «=>» o un «= igual que» de una tabla no lo son.
bool meantAsFormula(const QString& formula);

// Lo que usa una fórmula: una celda, un trozo o columnas enteras. Desde 0.
struct Reference {
    int sheet = 0;
    int top = 0, left = 0, bottom = 0, right = 0;
    QString text;           // como está escrito
    bool counted = false;   // una celda sola con la que se echa una cuenta (B1-B7)
};
// `own` es la hoja de la fórmula.
QList<Reference> references(const QString& formula, int own, const QStringList& sheets);

// Una celda con fórmula; todo contado desde 0.
struct FormulaCell {
    int sheet = 0;
    int row = 0;
    int column = 0;
    QString formula;
};
// Las que, siguiendo lo que usan, acaban dependiendo de sí mismas.
QList<FormulaCell> circularCells(const QList<FormulaCell>& cells, const QStringList& sheets);

}
