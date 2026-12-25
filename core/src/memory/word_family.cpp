#include "word_family.hpp"

#include <QHash>
#include <QStringList>

namespace hexcore::memory {

namespace {

// «cocinar» y «cocina», «trabajar» y «trabajo»: `verb` en infinitivo.
bool fromVerb(const QString& verb, const QString& word) {
    static const QStringList kEndings = {QStringLiteral("ar"), QStringLiteral("er"), QStringLiteral("ir")};
    return verb.size() >= 7 && kEndings.contains(verb.last(2)) && word.size() <= verb.size() &&
           word.startsWith(QStringView(verb).chopped(2));
}

// «multa» y «multado», «compra» y «comprar»: `word` es `base` y un final de
// verbo. Con las de cuatro letras no, que «casado» no es de «casa».
bool conjugates(const QString& base, const QString& word) {
    static const QStringList kEndings = {
        QStringLiteral("r"),  QStringLiteral("n"),  QStringLiteral("do"),  QStringLiteral("da"),  QStringLiteral("ba"),
        QStringLiteral("ban"), QStringLiteral("ndo"), QStringLiteral("mo"), QStringLiteral("ron"), QStringLiteral("me"),
        QStringLiteral("te"), QStringLiteral("se"), QStringLiteral("rme"), QStringLiteral("rse"), QStringLiteral("rte"),
        QStringLiteral("ing"), QStringLiteral("ed")};
    return base.size() >= 5 && word.startsWith(base) && kEndings.contains(word.mid(base.size()));
}

struct Stem {
    QString text;
    bool english = false;
};

// Lo que queda de una forma de verbo sin su final; vacío si no lo parece o si
// queda tan poco que valdría para cualquiera («casado» y «casa»).
Stem verbStem(const QString& word) {
    static const QStringList kEnglish = {QStringLiteral("ing"), QStringLiteral("ed")};
    // De más larga a más corta. Sin la ese final, que ya no la traen («amos»).
    static const QStringList kSpanish = {
        QStringLiteral("acione"), QStringLiteral("adora"), QStringLiteral("acion"), QStringLiteral("iendo"),
        QStringLiteral("ando"),   QStringLiteral("endo"),  QStringLiteral("ador"),  QStringLiteral("aba"),
        QStringLiteral("ado"),    QStringLiteral("ada"),   QStringLiteral("ido"),   QStringLiteral("ida"),
        QStringLiteral("amo"),    QStringLiteral("emo"),   QStringLiteral("imo"),   QStringLiteral("ar"),
        QStringLiteral("er"),     QStringLiteral("ir")};
    // «programming» y «programmer», de «program».
    const auto undoubled = [](QString stem) {
        if (stem.size() >= 2 && stem.back() == stem.at(stem.size() - 2) && stem.back() != QLatin1Char('l'))
            stem.chop(1);
        return stem;
    };
    for (const QString& ending : kEnglish)
        if (word.endsWith(ending) && word.size() - ending.size() >= 4)
            return {undoubled(word.chopped(ending.size())), true};
    for (const QString& ending : kSpanish)
        if (word.endsWith(ending))
            return word.size() - ending.size() >= 5
                       ? Stem{undoubled(word.chopped(ending.size())), ending == QLatin1String("er")} : Stem{};
    return {};
}

bool endsStem(const Stem& stem, const QString& word) {
    static const QStringList kEndings = {QStringLiteral("a"), QStringLiteral("e"), QStringLiteral("o"),
                                         QStringLiteral("an"), QStringLiteral("en")};
    if (stem.text.isEmpty() || !word.startsWith(stem.text))
        return false;
    const QString rest = word.mid(stem.text.size());
    return rest.isEmpty() ? stem.english : kEndings.contains(rest);
}

// Pocos, estrechos (el perro no es el gato) y de los que se habla a diario: lo
// que no esté, lo encuentra `recall`. Sin palabras de dos sentidos («bajo»,
// «planta», «cuento»). No es sitio para crecer: si un día hace falta entender
// cualquier tema, lo suyo es un modelo pequeño de embeddings, no más listas.
// Un bit por tema: «veterinario» es de los dos animales.
quint32 themesOf(const QString& word) {
    static const QHash<QString, quint32> kThemes = [] {
        const char* const lists[] = {
            "programar programacion programador codigo app aplicacion software script firmware kernel compilar compilador "
            "arduino esp32 raspberry python java javascript rust cuda cpp opengl sql github backend frontend "
            "program programming programmer code coding coder developer debugging compiler",
            "cocinar cocina receta cenar cenado cenando cena comida almuerzo horno hornear pan cook cooking recipe dinner lunch bake "
            "baking bread",
            "perro perra perrito cachorro chucho mascota veterinario dog puppy pet vet",
            "gato gata gatito mascota veterinario cat kitten pet vet",
            "coche furgoneta moto camion carro mecanico car van motorbike truck mechanic",
            "musica cancion guitarra piano violin jazz concierto music song guitar concert",
            "correr corriendo corrido maraton running",
            "ciclismo bici bicicleta bike cycling",
            "entrenar gimnasio gym training",
            "novela libro capitulo relato escritor novel book chapter writer",
            "videojuego consola gaming videogame",
            "jardin huerto regar garden gardening",
        };
        QHash<QString, quint32> out;
        quint32 theme = 1;
        for (const char* list : lists) {
            for (const QString& name : QString::fromLatin1(list).split(QLatin1Char(' '), Qt::SkipEmptyParts))
                out[name] |= theme;
            theme <<= 1;
        }
        return out;
    }();
    if (const quint32 theme = kThemes.value(word); theme != 0)
        return theme;
    // «programado» no está, pero sí «programar»; «aplicacione», «aplicacion».
    if (const quint32 theme = kThemes.value(word.endsWith(QLatin1Char('e')) ? word.chopped(1) : word); theme != 0)
        return theme;
    const Stem stem = verbStem(word);
    return stem.text.isEmpty() ? 0 : kThemes.value(stem.text + QLatin1String("ar"));
}

}

bool sameWord(const QString& one, const QString& other) {
    // «canción» y «canciones», que sin la ese es «cancione».
    return one == other || one + QLatin1Char('e') == other || other + QLatin1Char('e') == one ||
           fromVerb(one, other) || fromVerb(other, one);
}

bool sameRoot(const QString& one, const QString& other) {
    if (sameWord(one, other) || conjugates(one, other) || conjugates(other, one))
        return true;
    const Stem mine = verbStem(one), theirs = verbStem(other);
    return (!mine.text.isEmpty() && mine.text == theirs.text) || endsStem(mine, other) || endsStem(theirs, one);
}

bool sameFamily(const QString& one, const QString& other) {
    return sameRoot(one, other) || (themesOf(one) & themesOf(other)) != 0;
}

}
