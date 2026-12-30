#include "builtin_tools.hpp"

#include "chat_tools.hpp"
#include "hexcore/memory/memory_hooks.hpp"

namespace hexcore::detail {

namespace {
// Intentos fallidos de crear un documento en un mismo mensaje: con más, un
// modelo pequeño lo reintenta cada vez un poco peor.
const int kMaxDocumentFailures = 3;
}

QJsonArray DocumentTool::declarations() const {
    return {documentDeclaration()};
}

QString DocumentTool::instructions() const {
    return documentInstructions();
}

ToolActivity DocumentTool::writing() const {
    return {tr("Writing the document…"), QStringLiteral("document")};
}

ToolActivity DocumentTool::preparing(const ToolCall& partial) const {
    const QString name = partial.arguments.value(QLatin1String("name")).toString().trimmed();
    return name.isEmpty() ? writing() : ToolActivity{tr("Writing %1…").arg(name), QStringLiteral("document")};
}

ToolActivity DocumentTool::running(const ToolCall&) const {
    return {tr("Creating the document…"), QStringLiteral("document")};
}

ToolActivity DocumentTool::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("document")};
}

QString DocumentTool::unavailable() const {
    return QStringLiteral("Error: documents cannot be created in this message. Answer without them.");
}

bool DocumentTool::repeatable(const ToolCall& call) const {
    return !m_uncorrected.isEmpty() && call.arguments.value(QLatin1String("content")).toString() == m_uncorrected;
}

void DocumentTool::run(const ToolCall& call, const ToolContext& context) {
    // Pidió recordar algo y no un documento: lo guarda la memoria. El modelo a
    // veces creaba además un documento con ello.
    if (context.memory && context.memory->keepsMessage(context.userText)) {
        ToolResult result = resultFor(call);
        result.declined = true;
        result.text = QStringLiteral(
            "Not created: Hex's memory keeps what the person asked you to remember, so no document is "
            "needed. Do not call create_document for it. Just acknowledge it in one short sentence, in "
            "the language they are writing in.");
        emit finished(result);
        return;
    }
    if (m_failures >= kMaxDocumentFailures) {
        emit finished(failure(call, QStringLiteral("Error: the document could not be created after %1 tries. Do "
                                                   "not try again: tell the person in one sentence what went "
                                                   "wrong, according to the last error, and ask whether to retry.")
                                        .arg(kMaxDocumentFailures)));
        return;
    }
    // A la tercera, o si insiste con lo mismo, se queda como está y que lo diga.
    ToolResult result = createDocument(call, repeatable(call) || m_wrong >= 2);
    const bool wrong = result.extra.value(QStringLiteral("document"))[QLatin1String("wrong")].toBool();
    m_wrong = wrong ? m_wrong + 1 : m_wrong;
    m_uncorrected = wrong ? call.arguments.value(QLatin1String("content")).toString() : QString();
    result.callId = call.id;
    result.name = call.name;
    if (result.failed)
        ++m_failures;
    emit finished(result);
}

QJsonArray ImageTool::declarations() const {
    return {imageDeclaration()};
}

QString ImageTool::instructions() const {
    return imageInstructions();
}

ToolActivity ImageTool::writing() const {
    return {tr("Preparing the image…"), QStringLiteral("image")};
}

ToolActivity ImageTool::running(const ToolCall&) const {
    return {tr("Preparing the image…"), QStringLiteral("image")};
}

// Tras una imagen, el logo de Hex hasta que empiece a contestar.
ToolActivity ImageTool::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("image")};
}

QString ImageTool::unavailable() const {
    return QStringLiteral("Error: no image model is set up. Tell the person they can choose one in Settings.");
}

void ImageTool::run(const ToolCall& call, const ToolContext&) {
    const QString refused = m_start(call);
    if (!refused.isEmpty())
        emit finished(failure(call, refused));
}

}
