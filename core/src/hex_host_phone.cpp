#include "hexcore/hex_host.hpp"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

namespace hexcore {

namespace {

const QStringList kThemes{QStringLiteral("graphite"), QStringLiteral("black"), QStringLiteral("light")};
const QStringList kAccents{QStringLiteral("mint"),  QStringLiteral("blue"), QStringLiteral("violet"),
                           QStringLiteral("amber"), QStringLiteral("rose"), QStringLiteral("neutral")};

// El nombre de un modelo: el del catálogo, o el fichero sin `.hnf` (como
// `modelName` de Main.qml).
QString nameOf(hexcore::ModelLibrary* models, const QString& file) {
    for (const QVariant& model : models->catalog()) {
        const QVariantMap m = model.toMap();
        for (const QVariant& variant : m.value(QStringLiteral("variants")).toList())
            if (variant.toMap().value(QStringLiteral("file")).toString().compare(file, Qt::CaseInsensitive) == 0)
                return m.value(QStringLiteral("name")).toString();
    }
    QString name = file;
    if (name.endsWith(QLatin1String(".hnf"), Qt::CaseInsensitive))
        name.chop(4);
    return name;
}

// Los modelos que se pueden elegir, de un tipo: {file, label} y, en este
// equipo, su ruta (que al móvil no se le da).
struct Choice {
    QString file;
    QString path;
};
QList<Choice> choices(hexcore::Settings& settings, hexcore::ModelLibrary* models, hexcore::EngineLink* link,
                      bool image) {
    QList<Choice> out;
    if (settings.remoteEngine()) {
        if (link)
            for (const QVariant& m : link->models()) {
                const QVariantMap map = m.toMap();
                if ((map.value(QStringLiteral("kind")).toString() == QLatin1String("image")) == image)
                    out.append({map.value(QStringLiteral("file")).toString(), {}});
            }
        return out;
    }
    for (const QVariant& m : models->installed()) {
        const QVariantMap map = m.toMap();
        if ((map.value(QStringLiteral("kind")).toString() == QLatin1String("image")) != image)
            continue;
        const QString path = map.value(QStringLiteral("path")).toString();
        out.append({QFileInfo(path).fileName(), path});
    }
    return out;
}

}

void wirePhoneOptions(hexcore::RemoteServer& remote, hexcore::ChatSession& chat, hexcore::Settings& settings,
                      hexcore::ModelLibrary* models, hexcore::EngineLink* link) {
    const auto list = [&settings, models, link](bool image) {
        QJsonArray out;
        for (const Choice& c : choices(settings, models, link, image))
            out.append(QJsonObject{{QStringLiteral("file"), c.file}, {QStringLiteral("label"), nameOf(models, c.file)}});
        return out;
    };
    const auto get = [&chat, &settings, list] {
        const bool far = settings.remoteEngine();
        return QJsonObject{
            {QStringLiteral("web"), settings.webAllowed()},
            {QStringLiteral("webAvailable"), chat.webAvailable()},
            {QStringLiteral("theme"), settings.theme()},
            {QStringLiteral("accent"), settings.accent()},
            {QStringLiteral("remoteEngine"), far},
            {QStringLiteral("chatModel"), far ? settings.remoteModel() : QFileInfo(settings.modelPath()).fileName()},
            {QStringLiteral("imageModel"),
             far ? settings.remoteImageModel() : QFileInfo(settings.imageModelPath()).fileName()},
            {QStringLiteral("textModels"), list(false)},
            {QStringLiteral("imageModels"), list(true)},
        };
    };
    const auto set = [&chat, &settings, models, link](const QString& key, const QJsonValue& value) {
        if (key == QLatin1String("thinking")) {
            const int level = value.toInt(-1);
            if (level < 0 || level > 3)
                return false;
            settings.setThinking(level);
            return true;
        }
        if (key == QLatin1String("web")) {
            settings.setWebAllowed(value.toBool());
            return true;
        }
        if (key == QLatin1String("theme") && kThemes.contains(value.toString())) {
            settings.setTheme(value.toString());
            return true;
        }
        if (key == QLatin1String("accent") && kAccents.contains(value.toString())) {
            settings.setAccent(value.toString());
            return true;
        }
        const bool image = key == QLatin1String("imageModel");
        if (!image && key != QLatin1String("chatModel"))
            return false;
        // Solo uno de la lista, por su nombre de fichero; nunca rutas.
        const QString file = value.toString();
        QString path;
        bool found = image && file.isEmpty();   // «Ninguno»
        for (const Choice& c : choices(settings, models, link, image))
            if (c.file == file) {
                found = true;
                path = c.path;
            }
        if (!found)
            return false;
        if (image) {
            if (chat.imageWorking())
                return false;
            if (settings.remoteEngine())
                settings.setRemoteImageModel(file);
            else
                settings.setImageModelPath(path);
            return true;
        }
        // A media respuesta no se recarga, como en la ventana.
        if (chat.state() == hexcore::ChatSession::State::Generating)
            return false;
        if (settings.remoteEngine()) {
            settings.setRemoteModel(file);
            return true;
        }
        if (settings.runtimePath().isEmpty())
            return false;
        settings.setEngine(settings.runtimePath(), path, settings.contextTokens());
        return true;
    };
    remote.setOptions(get, set);
    auto* r = &remote;
    const auto changed = [r] { r->optionsChanged(); };
    QObject::connect(&settings, &hexcore::Settings::thinkingChanged, r, changed);
    QObject::connect(&settings, &hexcore::Settings::webAllowedChanged, r, changed);
    QObject::connect(&settings, &hexcore::Settings::themeChanged, r, changed);
    QObject::connect(&settings, &hexcore::Settings::accentChanged, r, changed);
    QObject::connect(&settings, &hexcore::Settings::engineChanged, r, changed);
    QObject::connect(&settings, &hexcore::Settings::imageModelChanged, r, changed);
    QObject::connect(models, &hexcore::ModelLibrary::installedChanged, r, changed);
    QObject::connect(models, &hexcore::ModelLibrary::catalogChanged, r, changed);
    QObject::connect(&chat, &hexcore::ChatSession::webChanged, r, changed);
    if (link)
        QObject::connect(link, &hexcore::EngineLink::modelsChanged, r, changed);
}

}
