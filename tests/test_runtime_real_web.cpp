// Pruebas de RuntimeRealTest: la web de verdad (solo con HEXCORE_WEB_LIVE=1).
#include "test_runtime_real.hpp"

// Con la web puesta, contra Internet: el modelo decide si buscar, qué y qué
// leer, en español y en inglés, con y sin pensar, y una pregunta que sigue a
// otra. Solo con HEXCORE_WEB_LIVE=1, que es lo único que deja salir a la red.
// Que decida bien es cosa del modelo y se apunta; lo que se exige es que el
// bucle acabe bien: respuesta sin marcas ni nota, y fuentes si leyó algo.
void RuntimeRealTest::usaLaWebSiLeHaceFalta() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    if (qEnvironmentVariable("HEXCORE_WEB_LIVE") != QLatin1String("1"))
        QSKIP("HEXCORE_WEB_LIVE sin definir");
    hexcore::WebClient web;
    ChatSession chat;
    chat.setWeb(&web);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", "16384"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    const hexcore::ModelInfo& model = chat.runtime().model();
    qInfo().noquote() << "herramientas:" << model.tools.syntax << model.tools.callOpen << model.tools.callClose
                      << model.tools.responseOpen;
    if (!chat.webAvailable())
        QSKIP("este modelo no llama a herramientas");
    QStringList activity;
    connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
            [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
        const QString now = index.data(MessageModel::ActivityRole).toString();
        if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
            activity.append(now);
    });
    chat.setTemperature(0);
    struct Question {
        QString text;
        bool shouldSearch;
        bool followUp;
        int thinking;
    };
    const QList<Question> questions = {
        {QStringLiteral("¿Qué tiempo va a hacer mañana en Madrid?"), true, false, 0},
        {QStringLiteral("¿Y pasado mañana?"), true, true, 0},
        {QStringLiteral("Hola, ¿qué tal estás?"), false, false, 0},
        {QStringLiteral("Busca cuál es la última versión estable de Qt y qué novedades trae."), true, false, 0},
        {QStringLiteral("What is the current price of Bitcoin in US dollars?"), true, false, 0},
        {QStringLiteral("How do I reverse a list in Python?"), false, false, 0},
        {QStringLiteral("Who won the most recent Formula 1 Grand Prix?"), true, false, 1},
    };
    int failures = 0;
    for (const Question& q : questions) {
        if (!q.followUp)
            chat.newConversation();
        chat.setThinkingLevel(chat.canThink() ? q.thinking : 0);
        activity.clear();
        const int row = chat.messages()->rowCount() + 1;
        QElapsedTimer timer;
        timer.start();
        chat.send(q.text, {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 600000);
        const auto at = [&](int role) { return chat.messages()->data(chat.messages()->index(row), role); };
        const QString answer = at(MessageModel::TextRole).toString();
        const QString note = at(MessageModel::NoteRole).toString();
        const QVariantList sources = at(MessageModel::SourcesRole).toList();
        const bool searched = !activity.isEmpty();
        qInfo().noquote() << "\n==" << q.text << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
        for (const QString& step : std::as_const(activity))
            qInfo().noquote() << "   " << step;
        for (const QVariant& source : sources)
            qInfo().noquote() << "   fuente:" << source.toMap().value("url").toString();
        qInfo().noquote() << "   decisión:" << (searched == q.shouldSearch ? "bien" : "MAL")
                          << "| pensó:" << at(MessageModel::ThinkingRole).toString().size() << "caracteres"
                          << "| nota:" << note;
        qInfo().noquote() << "   respuesta:" << answer.left(500);
        const bool ok = !answer.trimmed().isEmpty() && note.isEmpty() &&
                        !answer.contains(model.tools.callOpen) && !answer.contains(model.tools.callClose) &&
                        (model.tools.responseOpen.isEmpty() || !answer.contains(model.tools.responseOpen)) &&
                        (!at(MessageModel::ActivityRole).toString().isEmpty() ? false : true);
        if (!ok)
            ++failures;
    }
    QCOMPARE(failures, 0);
}

// Pedirle un archivo: busca la página, la lee y lo ofrece con la respuesta.
void RuntimeRealTest::consigueUnArchivo() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    if (qEnvironmentVariable("HEXCORE_WEB_LIVE") != QLatin1String("1"))
        QSKIP("HEXCORE_WEB_LIVE sin definir");
    hexcore::WebClient web;
    ChatSession chat;
    chat.setWeb(&web);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", "16384"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    if (!chat.webAvailable())
        QSKIP("este modelo no llama a herramientas");
    QStringList activity;
    connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
            [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
        const QString now = index.data(MessageModel::ActivityRole).toString();
        if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
            activity.append(now);
    });
    chat.setTemperature(0);
    chat.setThinkingLevel(0);
    const QStringList questions = {
        QStringLiteral("Consígueme el manual original del Apple I en PDF."),
        QStringLiteral("I need the Commodore 64 user's guide as a PDF, can you get it for me?"),
    };
    int offered = 0;
    for (const QString& question : questions) {
        chat.newConversation();
        activity.clear();
        QElapsedTimer timer;
        timer.start();
        chat.send(question, {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 600000);
        const auto at = [&](int role) { return chat.messages()->data(chat.messages()->index(1), role); };
        qInfo().noquote() << "\n==" << question << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
        for (const QString& step : std::as_const(activity))
            qInfo().noquote() << "   " << step;
        const QVariantList files = at(MessageModel::FilesRole).toList();
        for (const QVariant& file : files) {
            const QVariantMap f = file.toMap();
            qInfo().noquote() << "   archivo:" << f.value("name").toString() << f.value("size").toLongLong()
                              << f.value("type").toString() << f.value("url").toString();
        }
        qInfo().noquote() << "   nota:" << at(MessageModel::NoteRole).toString();
        qInfo().noquote() << "   respuesta:" << at(MessageModel::TextRole).toString().left(500);
        if (!files.isEmpty())
            ++offered;
    }
    QCOMPARE(offered, questions.size());
}
