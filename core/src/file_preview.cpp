#include "hexcore/file_preview.hpp"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringDecoder>

namespace hexcore {

namespace {

const QHash<QString, QString>& languages() {
    static const QHash<QString, QString> map{
        {"c", "c"}, {"h", "c"}, {"cpp", "cpp"}, {"cc", "cpp"}, {"cxx", "cpp"}, {"hpp", "cpp"}, {"hh", "cpp"},
        {"cs", "csharp"}, {"java", "java"}, {"kt", "kotlin"}, {"go", "go"}, {"rs", "rust"}, {"swift", "swift"},
        {"py", "python"}, {"rb", "ruby"}, {"php", "php"}, {"lua", "lua"}, {"pl", "perl"}, {"r", "r"},
        {"js", "javascript"}, {"mjs", "javascript"}, {"jsx", "javascript"}, {"ts", "typescript"}, {"tsx", "typescript"},
        {"qml", "qml"}, {"css", "css"}, {"scss", "css"}, {"xml", "xml"}, {"svg", "xml"}, {"json", "json"},
        {"yaml", "yaml"}, {"yml", "yaml"}, {"toml", "toml"}, {"ini", "ini"}, {"cfg", "ini"}, {"conf", "ini"},
        {"sh", "bash"}, {"bash", "bash"}, {"zsh", "bash"}, {"ps1", "powershell"}, {"bat", "bat"}, {"cmd", "bat"},
        {"sql", "sql"}, {"cmake", "cmake"}, {"dockerfile", "dockerfile"}, {"gd", "gdscript"}, {"tex", "latex"},
        {"diff", "diff"}, {"patch", "diff"}};
    return map;
}

const QStringList kImages{"png", "jpg", "jpeg", "gif", "bmp", "webp"};
const QStringList kPlain{"txt", "log", "csv", "tsv", "text", "nfo", "srt", "env", "gitignore"};

// Sin bytes nulos en lo primero que se lee: texto.
bool looksLikeText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(8192);
    return !head.contains('\0');
}

}

QString FilePreview::kind(const QString& path) {
    const QFileInfo info(path);
    if (!info.isFile())
        return QStringLiteral("none");
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("pdf"))
        return QStringLiteral("pdf");
    if (kImages.contains(suffix))
        return QStringLiteral("image");
    if (suffix == QLatin1String("html") || suffix == QLatin1String("htm"))
        return QStringLiteral("html");
    if (suffix == QLatin1String("md") || suffix == QLatin1String("markdown"))
        return QStringLiteral("markdown");
    if (!language(path).isEmpty())
        return looksLikeText(path) ? QStringLiteral("code") : QStringLiteral("none");
    if (kPlain.contains(suffix) || suffix.isEmpty())
        return looksLikeText(path) ? QStringLiteral("text") : QStringLiteral("none");
    return QStringLiteral("none");
}

QString FilePreview::language(const QString& path) {
    const QFileInfo info(path);
    const QString name = info.fileName().toLower();
    if (name == QLatin1String("cmakelists.txt"))
        return QStringLiteral("cmake");
    if (name == QLatin1String("dockerfile") || name == QLatin1String("makefile"))
        return name;
    return languages().value(info.suffix().toLower());
}

QVariantMap FilePreview::text(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {{QStringLiteral("text"), QString()}, {QStringLiteral("truncated"), false},
                {QStringLiteral("error"), file.errorString()}};
    QByteArray bytes = file.read(kMaxText + 1);
    const bool truncated = bytes.size() > kMaxText;
    if (truncated) {
        bytes.truncate(kMaxText);
        // Sin partir la última línea (ni un carácter de varios bytes).
        const qsizetype end = bytes.lastIndexOf('\n');
        if (end > 0)
            bytes.truncate(end);
    }
    // UTF-8, o UTF-16 si trae su marca; lo que no sea válido sale como «?».
    QStringDecoder decoder(QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8));
    QString text = decoder(bytes);
    if (text.startsWith(QChar(0xfeff)))
        text.remove(0, 1);
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    return {{QStringLiteral("text"), text}, {QStringLiteral("truncated"), truncated}, {QStringLiteral("error"), QString()}};
}

QString FilePreview::title(const QString& path) {
    return QFileInfo(path).fileName();
}

}
