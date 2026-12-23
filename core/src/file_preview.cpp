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
        {"hxx", "cpp"}, {"ipp", "cpp"}, {"ino", "cpp"}, {"cu", "cpp"}, {"glsl", "cpp"}, {"hlsl", "cpp"},
        {"kts", "kotlin"}, {"pyw", "python"}, {"pyi", "python"}, {"cjs", "javascript"}, {"mts", "typescript"},
        {"sass", "css"}, {"less", "css"}, {"xsl", "xml"}, {"xsd", "xml"}, {"xaml", "xml"}, {"csproj", "xml"},
        {"plist", "xml"}, {"jsonl", "json"}, {"geojson", "json"}, {"webmanifest", "json"}, {"ipynb", "json"},
        {"properties", "ini"}, {"editorconfig", "ini"}, {"psm1", "powershell"}, {"sty", "latex"},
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
// Los demás que son texto: código sin colores, datos y ficheros de un proyecto.
const QStringList kPlain{"txt", "log", "csv", "tsv", "text", "nfo", "srt", "vtt", "env", "gitignore", "gitattributes",
                         "dockerignore", "vue", "svelte", "astro", "dart", "scala", "groovy", "gradle", "zig", "nim",
                         "hs", "ml", "clj", "ex", "exs", "erl", "jl", "f90", "pas", "vb", "vbs", "ahk", "asm", "s",
                         "m", "mm", "sol", "v", "sv", "vhd", "lisp", "el", "scm", "vim", "fish", "awk", "sed", "mk",
                         "pro", "pri", "tf", "hcl", "nix", "proto", "graphql", "prisma", "rst", "adoc", "bib", "ics",
                         "vcf", "gpx", "kml", "po", "service", "desktop", "reg", "lock", "sln", "vert", "frag",
                         "tscn", "tres", "godot", "gcode", "scad", "obj", "ejs", "hbs", "twig", "jinja", "http"};
// Los que se conocen por el nombre entero, sin extensión.
const QStringList kNamed{"makefile", "dockerfile", "procfile", "jenkinsfile", "gemfile", "rakefile", "vagrantfile",
                         "license", "readme", "changelog"};
// Lo que se ejecuta al abrirlo con el equipo.
const QStringList kRunnable{"exe", "msi", "bat", "cmd", "com", "scr", "ps1", "vbs", "js", "jse", "wsf", "hta", "lnk",
                            "jar", "appimage", "sh", "deb", "rpm", "apk", "dmg", "pkg", "reg", "ahk", "desktop"};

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

QString FilePreview::suffixFor(const QString& language) {
    static const QHash<QString, QString> suffixes = {
        {"python", "py"}, {"py", "py"}, {"python3", "py"}, {"c", "c"}, {"cpp", "cpp"}, {"c++", "cpp"},
        {"cc", "cpp"}, {"h", "h"}, {"hpp", "hpp"}, {"arduino", "ino"}, {"ino", "ino"}, {"cs", "cs"},
        {"csharp", "cs"}, {"c#", "cs"}, {"java", "java"}, {"kotlin", "kt"}, {"kt", "kt"}, {"swift", "swift"},
        {"js", "js"}, {"javascript", "js"}, {"jsx", "jsx"}, {"mjs", "mjs"}, {"ts", "ts"}, {"typescript", "ts"},
        {"tsx", "tsx"}, {"go", "go"}, {"golang", "go"}, {"rust", "rs"}, {"rs", "rs"}, {"php", "php"},
        {"dart", "dart"}, {"glsl", "glsl"}, {"hlsl", "hlsl"}, {"cuda", "cu"}, {"cu", "cu"}, {"scala", "scala"},
        {"qml", "qml"}, {"zig", "zig"}, {"bash", "sh"}, {"sh", "sh"}, {"shell", "sh"}, {"zsh", "zsh"},
        {"powershell", "ps1"}, {"ps1", "ps1"}, {"pwsh", "ps1"}, {"bat", "bat"}, {"cmd", "cmd"}, {"batch", "bat"},
        {"ruby", "rb"}, {"rb", "rb"}, {"yaml", "yaml"}, {"yml", "yml"}, {"toml", "toml"}, {"ini", "ini"},
        {"r", "r"}, {"perl", "pl"}, {"lua", "lua"}, {"sql", "sql"}, {"html", "html"}, {"htm", "html"},
        {"xml", "xml"}, {"svg", "svg"}, {"vue", "vue"}, {"css", "css"}, {"scss", "scss"}, {"json", "json"},
        {"markdown", "md"}, {"md", "md"}, {"csv", "csv"}, {"gdscript", "gd"}, {"cmake", "cmake"},
        {"dockerfile", "Dockerfile"}, {"makefile", "mk"}, {"haskell", "hs"}, {"diff", "diff"}};
    return suffixes.value(language.toLower(), QStringLiteral("txt"));
}

bool FilePreview::isText(const QString& name) {
    const QFileInfo info(name);
    const QString suffix = info.suffix().toLower();
    return !language(name).isEmpty() || kPlain.contains(suffix) || suffix == QLatin1String("html") ||
           suffix == QLatin1String("htm") || suffix == QLatin1String("md") || suffix == QLatin1String("markdown") ||
           kNamed.contains(info.fileName().toLower());
}

bool FilePreview::runnable(const QString& path) {
    return kRunnable.contains(QFileInfo(path).suffix().toLower());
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
