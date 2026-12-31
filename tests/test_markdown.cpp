// Cómo se parte y se colorea lo que escribe el modelo.
#include <QGuiApplication>
#include <QJSEngine>
#include <QClipboard>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

#include "markdown.hpp"

using hexui::Markdown;

class MarkdownTest : public QObject {
    Q_OBJECT

    static QVariantMap at(const QVariantList& pieces, int i) { return pieces.value(i).toMap(); }

private slots:
    // Texto, código, texto: tres trozos en orden, el código tal cual.
    void partePorLosBloquesDeCodigo() {
        const QVariantList pieces = Markdown::pieces(QStringLiteral(
            "Así:\n\n```python\ndef hola():\n    return 'hola'\n```\n\nY ya está."));
        QCOMPARE(pieces.size(), 3);
        QCOMPARE(at(pieces, 0).value("code").toBool(), false);
        QVERIFY(at(pieces, 0).value("html").toString().contains("Así:"));
        QCOMPARE(at(pieces, 1).value("code").toBool(), true);
        QCOMPARE(at(pieces, 1).value("language").toString(), QStringLiteral("python"));
        QCOMPARE(at(pieces, 1).value("text").toString(), QStringLiteral("def hola():\n    return 'hola'"));
        QVERIFY(at(pieces, 2).value("html").toString().contains("Y ya está."));
    }

    // Una respuesta que empieza con una raya no pierde lo que va hasta la
    // siguiente: no es una cabecera de metadatos (front matter).
    void unaRayaAlPrincipioNoEsCabecera() {
        const QVariantList pieces = Markdown::pieces(QStringLiteral(
            "---\n\n**Cinco días después**\n\nEl pozo.\n\n---\n\nAhí lo tienes."));
        QString html;
        for (const QVariant& piece : pieces)
            html += piece.toMap().value("html").toString();
        QVERIFY2(html.contains(QStringLiteral("Cinco días después")), qPrintable(html));
        QVERIFY(html.contains(QStringLiteral("El pozo.")));
        QVERIFY(html.contains(QStringLiteral("Ahí lo tienes.")));
    }

    // Una tabla sale como tabla, limpia: sin rejilla, aire en las celdas y
    // una raya fina entre filas (una fila de un píxel con fondo).
    void unaTablaSaleLimpia() {
        const QString html = Markdown::toHtml(QStringLiteral(
            "Lo que ocupa:\n\n| Carpeta | Tamaño |\n|---|---|\n| modelos | 105.8 GB |\n| Steam | 97.0 GB |\n\nY ya."));
        QVERIFY2(html.contains(QStringLiteral("<table")), qPrintable(html));
        QVERIFY(html.contains(QStringLiteral("border=\"0\"")));
        QVERIFY(html.contains(QStringLiteral("padding-top:9")));
        QVERIFY(html.contains(QStringLiteral("105.8 GB")));
        // Tres filas y dos rayas entre ellas.
        QCOMPARE(html.count(QStringLiteral("<tr>")), 5);
        QCOMPARE(html.count(QStringLiteral("-qt-line-height-type: fixed")), 4);
        QVERIFY(html.contains(QStringLiteral("Y ya.")));
        // Mientras sale, lo de dentro de la tabla no se desvanece: se vería toda gris.
        const QString coming = Markdown::toHtml(QStringLiteral(
            "Lo que ocupa:\n\n| Carpeta | Tamaño |\n|---|---|\n| modelos | 105.8 GB |\n| Steam | 97.0 GB |"),
            false, {}, QStringLiteral("#ffffff"));
        QVERIFY2(!coming.contains(QStringLiteral("rgba(255,255,255")), qPrintable(coming));
        // Fuera de una tabla, sí.
        QVERIFY(Markdown::toHtml(QStringLiteral("Lo que ocupa"), false, {}, QStringLiteral("#ffffff"))
                    .contains(QStringLiteral("rgba(255,255,255")));
    }

    // Las rutas de Windows conservan sus barras aunque detrás venga un signo.
    void lasRutasConservanSusBarras() {
        const QString html = Markdown::toHtml(QStringLiteral(
            "Mira C:\\Users\\ana\\.cache\\wsl\\{656a}\\_viejo y `C:\\Users\\ana\\.cache`.\n\n"
            "| Ruta | Tamaño |\n|---|---|\n| C:\\datos\\(copia)\\x | 2 GB |\n| C:\\User Data\\<cada perfil>\\Cache | 1 GB |\n\nUn \\*asterisco\\* suelto."));
        QVERIFY2(html.contains(QStringLiteral("C:\\Users\\ana\\.cache\\wsl\\{656a}\\_viejo y")), qPrintable(html));
        // En código en línea ya eran literales: no se doblan.
        QVERIFY(html.contains(QStringLiteral("C:\\Users\\ana\\.cache</span>")) ||
                html.contains(QStringLiteral("C:\\Users\\ana\\.cache<")));
        QVERIFY(!html.contains(QStringLiteral("\\\\.cache")));
        const QString plain = QString(html).remove(QChar(0x200b));
        QVERIFY(plain.contains(QStringLiteral("C:\\datos\\(copia)\\x")));
        // Tampoco se pierde delante de un símbolo como <.
        QVERIFY2(plain.contains(QStringLiteral("C:\\User Data\\&lt;cada perfil&gt;\\Cache")), qPrintable(html));
        // En la tabla, tras cada barra puede cortarse la línea; fuera, no hace falta.
        QVERIFY2(html.contains(QStringLiteral("C:\\\u200bdatos\\\u200b(copia)\\\u200bx")), qPrintable(html));
        // Fuera de una ruta, el escape de Markdown sigue valiendo.
        QVERIFY(html.contains(QStringLiteral("*asterisco* suelto")));
    }

    // Una ruta larga en una celda estrecha se parte por sus barras, no por
    // mitad de un nombre.
    void lasRutasDeUnaTablaSeCortanPorLasBarras() {
        const QString html = Markdown::toHtml(QStringLiteral(
            "| Qué | Ruta |\n|---|---|\n| Restos | `C:\\Users\\asus\\AppData\\Local\\SquirrelTemp\\packages` |\n"));
        QTextDocument document;
        document.setHtml(html);
        document.setTextWidth(260);
        (void)document.size();   // hasta que no se pide, no se reparte en líneas
        int lines = 0;
        for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
            if (!block.text().contains(QStringLiteral("Squirrel")))
                continue;
            const QTextLayout* layout = block.layout();
            lines = layout->lineCount();
            for (int i = 0; i + 1 < lines; ++i) {
                const QTextLine line = layout->lineAt(i);
                const QString text = block.text().mid(line.textStart(), line.textLength());
                QVERIFY2(text.endsWith(QStringLiteral("\\\u200b")), qPrintable(text));
            }
        }
        QVERIFY2(lines > 1, "la ruta no llegó a partirse: la prueba no prueba nada");
    }

    // Mientras sale la respuesta, una última línea que solo es el principio de
    // una marca espera a tener contenido: a medias sería otra cosa.
    void laMarcaAMediasEspera() {
        const QString before = QStringLiteral("Para ponerlo en marcha:\n\n");
        for (const char* half : {"-", "- ", "*", "1", "1.", "12. ", "#", "## ", ">", "--", "---", "* * *", "==", "`", "``", "~~", "  "})
            QCOMPARE(Markdown::settled(before + QLatin1String(half)), before);
        // Con contenido, o ya cerrada, se pinta.
        for (const char* whole : {"- Un", "1. Conecta", "## Lo", "> cita", "---\n", "```", "```py", "1977 fue", "**Tres", "a"})
            QCOMPARE(Markdown::settled(before + QLatin1String(whole)), before + QLatin1String(whole));
        // También si es lo único que hay.
        QCOMPARE(Markdown::settled(QStringLiteral("-")), QString());
        QCOMPARE(Markdown::settled(QStringLiteral("Hola")), QStringLiteral("Hola"));
        QCOMPARE(Markdown::settled(QString()), QString());
    }

    // Mientras sale la respuesta, las últimas letras van desvanecidas; lo de
    // antes y lo ya terminado, enteros. Un bloque de código no se toca.
    void loUltimoSaleDesvanecido() {
        const QString text = QStringLiteral("Una frase bastante larga para que el principio quede entero y el final no.");
        const QString whole = Markdown::toHtml(text);
        const QString fading = Markdown::toHtml(text, false, {}, QStringLiteral("#e8e8e8"));
        QVERIFY(!whole.contains(QLatin1String("rgba(")));
        QVERIFY(fading.contains(QLatin1String("rgba(232,232,232")));
        // El principio no lleva color propio.
        QVERIFY(fading.indexOf(QLatin1String("Una frase")) < fading.indexOf(QLatin1String("rgba(")));
        const QVariantList pieces = Markdown::pieces(QStringLiteral("Primero.\n\n```\nint x;\n```\n\nY al final esto."),
                                                     false, {}, QStringLiteral("#e8e8e8"));
        QCOMPARE(pieces.size(), 3);
        QVERIFY(!at(pieces, 0).value("html").toString().contains(QLatin1String("rgba(")));
        QVERIFY(!at(pieces, 1).value("html").toString().contains(QLatin1String("rgba(")));
        QVERIFY(at(pieces, 2).value("html").toString().contains(QLatin1String("rgba(")));
        // Si lo último es código, nada se desvanece.
        const QVariantList code = Markdown::pieces(QStringLiteral("Mira:\n\n```\nint x;"), false, {}, QStringLiteral("#e8e8e8"));
        QVERIFY(!at(code, 0).value("html").toString().contains(QLatin1String("rgba(")));
    }

    // Mientras llega la respuesta se pide una y otra vez el texto entero: lo
    // ya cerrado (el texto de antes y el bloque con su valla) no se vuelve a
    // pintar, solo lo último.
    void loCerradoNoSeVuelveAPintar() {
        const QString closed = QStringLiteral("Un programa de la prueba 7f3a:\n\n```cpp\nint unico_7f3a = 1;\n```\n\n");
        const QString fade = QStringLiteral("#e8e8e8");
        const QVariantList first = Markdown::pieces(closed + QStringLiteral("Y sigue"), false, {}, fade);
        QCOMPARE(first.size(), 3);
        const int before = Markdown::rendered();
        const QVariantList second = Markdown::pieces(closed + QStringLiteral("Y sigue con más"), false, {}, fade);
        QCOMPARE(Markdown::rendered() - before, 1);   // solo el final
        QCOMPARE(at(second, 0), at(first, 0));
        QCOMPARE(at(second, 1), at(first, 1));
        QVERIFY(at(second, 2).value("html") != at(first, 2).value("html"));
        // Otro tema son otros colores: no vale lo guardado.
        const int themed = Markdown::rendered();
        const QVariantList light = Markdown::pieces(closed + QStringLiteral("Y sigue con más"), true, {}, fade);
        QCOMPARE(Markdown::rendered() - themed, 3);
        QVERIFY(at(light, 1).value("html") != at(first, 1).value("html"));
        // Un bloque aún sin cerrar cambia con cada línea: se pinta cada vez.
        const QString open = QStringLiteral("```cpp\nint a_7f3a;");
        Markdown::pieces(open, false);
        const int again = Markdown::rendered();
        Markdown::pieces(open, false);
        QCOMPARE(Markdown::rendered() - again, 1);
    }

    // Sin texto alrededor, solo el código; sin lenguaje, vacío.
    void soloCodigoSinLenguaje() {
        const QVariantList pieces = Markdown::pieces(QStringLiteral("```\nint x = 1;\n```"));
        QCOMPARE(pieces.size(), 1);
        QCOMPARE(at(pieces, 0).value("language").toString(), QString());
        QCOMPARE(at(pieces, 0).value("text").toString(), QStringLiteral("int x = 1;"));
    }

    // Mientras sale la respuesta el bloque aún no se ha cerrado: ya es código, y
    // media valla de cierre no se cuela en él.
    void unBloqueSinCerrarYaEsCodigo() {
        QVariantList pieces = Markdown::pieces(QStringLiteral("Mira:\n```js\nlet a = 1;\n"));
        QCOMPARE(pieces.size(), 2);
        QCOMPARE(at(pieces, 1).value("text").toString(), QStringLiteral("let a = 1;"));
        pieces = Markdown::pieces(QStringLiteral("Mira:\n```js\nlet a = 1;\n``"));
        QCOMPARE(at(pieces, 1).value("text").toString(), QStringLiteral("let a = 1;"));
    }

    // Un bloque dentro de una lista: sin la sangría de la lista.
    void unBloqueEnUnaListaPierdeLaSangria() {
        const QVariantList pieces = Markdown::pieces(QStringLiteral(
            "1. Instala:\n   ```bash\n   pip install x\n     --user\n   ```\n2. Listo"));
        QCOMPARE(pieces.size(), 3);
        QCOMPARE(at(pieces, 1).value("text").toString(), QStringLiteral("pip install x\n  --user"));
    }

    // Las palabras clave, las cadenas, los números y los comentarios llevan su
    // color; lo de dentro de una cadena o un comentario no se colorea aparte, y
    // lo que va entre ángulos se ve tal cual.
    void colorea() {
        const QString html = Markdown::highlight(
            QStringLiteral("#include <cstdio>\nint main() { // if\n    return printf(\"if 1\") + 42;\n}"),
            QStringLiteral("cpp"));
        QVERIFY(html.contains(QStringLiteral("color:#d39bb0;\">#include &lt;cstdio&gt;</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#86c3d6;\">int</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#dcc08f;\">main</span>")));
        QVERIFY(html.contains(QStringLiteral("font-style:italic;\">// if</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#c3a6e0;\">return</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#a7cc8e;\">\"if 1\"</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#e0a37f;\">42</span>")));
        // Una línea por párrafo, con los espacios del principio.
        QCOMPARE(html.count(QStringLiteral("<p ")), 4);
        QVERIFY(html.contains(QStringLiteral(">    <span")));
    }

    void coloreaPython() {
        const QString html = Markdown::highlight(
            QStringLiteral("@dataclass\nclass A:\n    \"\"\"Doc\nmás\"\"\"\n    x = None  # nada"), QStringLiteral("py"));
        QVERIFY(html.contains(QStringLiteral(">@dataclass</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#c3a6e0;\">class</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#a7cc8e;\">\"\"\"Doc</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#a7cc8e;\">más\"\"\"</span>")));
        QVERIFY(html.contains(QStringLiteral("color:#c3a6e0;\">None</span>")));
        QVERIFY(html.contains(QStringLiteral("italic;\"># nada</span>")));
    }

    // Texto sin lenguaje de programación: sin colores.
    void elTextoPlanoNoSeColorea() {
        QVERIFY(!Markdown::highlight(QStringLiteral("return 1 \"hola\""), QStringLiteral("text")).contains("span"));
    }

    // Los enlaces llevan su dirección y el color del acento; una dirección
    // suelta también es enlace.
    void losEnlaces() {
        const QString html = Markdown::toHtml(QStringLiteral(
            "El [manual](https://archive.org/details/applei_manual) y https://example.org/b.pdf suelta."));
        QVERIFY(html.contains(QStringLiteral("href=\"https://archive.org/details/applei_manual\"")));
        QVERIFY(html.contains(QStringLiteral("href=\"https://example.org/b.pdf\"")));
        QVERIFY(html.contains(QStringLiteral("#7fd1b9")));
        // Las de este equipo, con puerto, también (un servidor que se arranca).
        const QString local = Markdown::toHtml(QStringLiteral(
            "Abre http://127.0.0.1:8384/. O http://localhost:3000 y https://192.168.1.20:8443/panel, ya."));
        QVERIFY2(local.contains(QStringLiteral("href=\"http://127.0.0.1:8384/\"")), qPrintable(local));
        QVERIFY2(local.contains(QStringLiteral("href=\"http://localhost:3000\"")), qPrintable(local));
        QVERIFY2(local.contains(QStringLiteral("href=\"https://192.168.1.20:8443/panel\"")), qPrintable(local));
    }

    void extensionDelLenguaje() {
        QCOMPARE(Markdown::suffix(QStringLiteral("Python")), QStringLiteral("py"));
        QCOMPARE(Markdown::suffix(QStringLiteral("c++")), QStringLiteral("cpp"));
        QCOMPARE(Markdown::suffix(QString()), QStringLiteral("txt"));
    }

    void copiaYGuarda() {
        Markdown::copy(QStringLiteral("print(1)"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("print(1)"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.py"));
        QCOMPARE(Markdown::saveText(QUrl::fromLocalFile(path), QStringLiteral("print(1)")), QString());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("print(1)\n"));
        QVERIFY(!Markdown::saveText(QUrl::fromLocalFile(dir.filePath("no/existe/a.py")), QStringLiteral("x")).isEmpty());
    }

    // La página del móvil colorea el código por su cuenta: que dé lo mismo que la ventana.
    void elMovilColoreaIgual_data() {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        const auto add = [](const char* language, const char* code) {
            QTest::newRow(language) << QString::fromLatin1(language) << QString::fromUtf8(code);
        };
        add("cpp", "#include <a> // x\n/* dos\nlíneas */ int main() { return f(1.5, \"a\\\"b\", 'c') + x1; } @nota.b\nMiClase año = T;");
        add("js", "const a = `uno\n${dos}`; // fin\nclass A extends B { x() { return null } }");
        add("", "algo = 3 < 4 && b;");
        add("python", "@app.route('/x')\ndef hola(self):  # aquí\n    \"\"\"doc\n    más\"\"\"\n    return Clase(don't, 3)");
        add("bash", "# hola\nif [ $# -gt 0 ]; then echo \"${A}\" $B `ls` '\\'; fi a#b");
        add("powershell", "<# uno\n#> ForEach ($x in 1..3) { Write-Host $x }");
        add("bat", "rem hola\n:: adiós\nECHO %A% rem no");
        add("sql", "SELECT a, COUNT(*) FROM t -- fin\nWHERE b = 'x' /* y */");
        add("haskell", "Select where x = 1 -- y");
        add("lua", "local x = function() return 'a' end -- b");
        add("html", "<!DOCTYPE html><!-- c -->\n<a href=\"x\" data-b='1'>don't 5 & más</a>");
        add("css", "/* c */ #fff .a-b { font-size: 12px; color: #1a2b3c !important; }");
        add("json", "{\"a\": [1, true, null, \"b\"]}");
        add("php", "# c\n$a = \"b\"; echo strlen($a); // d");
        add("txt", "if else 3 \"x\"");
        add("cuda", "sin cerrar \"abc\nfor (;;) /* y sigue");
    }
    void elMovilColoreaIgual() {
        QFETCH(QString, language);
        QFETCH(QString, code);
        QFile file(QStringLiteral(HEX_SOURCE_DIR "/core/remote/phone-code.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString script = QString::fromUtf8(file.readAll());
        QJSEngine page;
        page.globalObject().setProperty("code", code);
        page.globalObject().setProperty("language", language);
        for (const bool light : {false, true}) {
            page.globalObject().setProperty("look", light ? "light" : "dark");
            // Letra a letra, «color letra», sin los saltos de línea.
            const QJSValue phone = page.evaluate(script + QStringLiteral(
                "codeRuns(code, language).map(([kind, text]) => text.split('').filter(c => c !== '\\n')"
                ".map(c => (CODE_COLORS[look][kind] || '') + ' ' + c).join('|')).filter(x => x).join('|')"));
            QVERIFY2(!phone.isError(), qPrintable(phone.toString()));
            QStringList window;
            QString html = Markdown::highlight(code, language, light);
            html.remove(QRegularExpression(QStringLiteral("<p[^>]*> ?</p>|<p[^>]*>|</p>")));
            static const QRegularExpression run(QStringLiteral("<span style=\"color:(#\\w+);[^\"]*\">([^<]*)</span>|([^<]+)"));
            for (auto it = run.globalMatch(html); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                QString text = m.captured(2) + m.captured(3);
                text.replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
                for (const QChar c : std::as_const(text))
                    window.append(m.captured(1) + QLatin1Char(' ') + c);
            }
            QCOMPARE(phone.toString(), window.join(QLatin1Char('|')));
            // Y nada del código llega a la página como etiqueta suya.
            const QString painted = page.evaluate(script + QStringLiteral("codeHtml(code, language)")).toString();
            QVERIFY(!QString(painted).remove(QRegularExpression(QStringLiteral("</?span[^>]*>"))).contains(QLatin1Char('<')));
        }
    }
};

QTEST_MAIN(MarkdownTest)
#include "test_markdown.moc"
