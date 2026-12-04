#include "hexcore/web_tools.hpp"

#include <QDate>
#include <QJsonObject>
#include <QMetaObject>
#include <QUrl>

namespace hexcore {

namespace {

// Un argumento de texto aunque el modelo lo diera como número.
QString textArgument(const ToolCall& call, const char* name) {
    const QJsonValue value = call.arguments.value(QLatin1String(name));
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toDouble());
    return {};
}

QString today() {
    return QDate::currentDate().toString(Qt::ISODate);
}

}

WebTools::WebTools(QObject* parent) : QObject(parent) {}

void WebTools::setSource(WebSource* web) {
    if (m_web == web)
        return;
    cancel();
    if (m_web)
        m_web->disconnect(this);
    m_web = web;
    if (!m_web)
        return;
    connect(m_web, &WebSource::searched, this,
            [this](const QString& query, const QList<WebResult>& results, const QString& error) {
        if (m_pending != Pending::Search || query != m_key)
            return;
        ToolResult result;
        if (results.isEmpty()) {
            result.failed = true;
            result.text = QStringLiteral("No results for \"%1\"%2. Try other words.")
                              .arg(m_key, error.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(error));
        } else {
            // Sin numerar: lo que el modelo cita son las páginas que lee, no esto.
            result.text = QStringLiteral("Today is %1. Search results for \"%2\" (read the useful ones with "
                                         "web_read):\n").arg(today(), m_key);
            for (const WebResult& r : results) {
                result.text += QStringLiteral("\n%1\n%2\n").arg(r.title.simplified(), r.url);
                if (!r.snippet.isEmpty())
                    result.text += r.snippet.simplified() + QLatin1Char('\n');
            }
        }
        deliver(result);
    });
    connect(m_web, &WebSource::pageRead, this,
            [this](const QString& url, const WebPage& page, const QString& error) {
        if (m_pending != Pending::Read || url != m_key)
            return;
        ToolResult result;
        const QString text = page.text.trimmed();
        if (!error.isEmpty() || text.isEmpty()) {
            result.failed = true;
            result.text = error.isEmpty()
                              ? QStringLiteral("Error: the page has no text that can be read.")
                              : QStringLiteral("Error: the page could not be read (%1).").arg(error);
        } else {
            result.url = page.url.isEmpty() ? url : page.url;
            result.title = page.title.simplified();
            result.text = QStringLiteral("Title: %1\nURL: %2\nRetrieved %3.\n\n%4")
                              .arg(result.title.isEmpty() ? result.url : result.title, result.url, today(), text);
            if (page.text.size() >= m_maxChars)
                result.text += QStringLiteral("\n[The page continues: only its beginning was read.]");
        }
        deliver(result);
    });
}

QJsonArray WebTools::declarations() {
    const auto function = [](const QString& name, const QString& description, const QString& parameter,
                             const QString& parameterDescription) {
        return QJsonObject{
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), name},
                         {QStringLiteral("description"), description},
                         {QStringLiteral("parameters"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"),
                                       QJsonObject{{parameter,
                                                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                {QStringLiteral("description"),
                                                                 parameterDescription}}}}},
                                      {QStringLiteral("required"), QJsonArray{parameter}}}}}}};
    };
    return {function(QStringLiteral("web_search"),
                     QStringLiteral("Search the public web. Returns the title, address and a short snippet of "
                                    "the top results."),
                     QStringLiteral("query"), QStringLiteral("What to search for.")),
            function(QStringLiteral("web_read"), QStringLiteral("Read the text of a public web page."),
                     QStringLiteral("url"), QStringLiteral("The full address of the page, from a search result."))};
}

QString WebTools::activity(const ToolCall& call) {
    if (call.name == QLatin1String("web_search"))
        return tr("Searching the web: %1").arg(textArgument(call, "query").simplified());
    if (call.name == QLatin1String("web_read")) {
        const QUrl url(textArgument(call, "url").trimmed());
        return tr("Reading %1").arg(url.host().isEmpty() ? url.toString() : url.host());
    }
    return tr("Using %1").arg(call.name);
}

void WebTools::run(const ToolCall& call, int maxChars) {
    ++m_epoch;
    m_call = call;
    m_maxChars = maxChars;
    m_key.clear();
    if (!m_web) {
        fail(QStringLiteral("Error: the web is not available."));
        return;
    }
    if (call.name == QLatin1String("web_search")) {
        const QString query = textArgument(call, "query").simplified().left(200);
        if (query.isEmpty()) {
            fail(QStringLiteral("Error: web_search needs a query."));
            return;
        }
        m_pending = Pending::Search;
        m_key = query;
        m_web->search(query, 6);
    } else if (call.name == QLatin1String("web_read")) {
        const QString address = textArgument(call, "url").trimmed();
        const QUrl url(address, QUrl::StrictMode);
        if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) ||
            url.host().isEmpty()) {
            fail(QStringLiteral("Error: web_read needs the full http or https address of a page."));
            return;
        }
        m_pending = Pending::Read;
        m_key = address;
        m_web->read(address, maxChars);
    } else {
        fail(QStringLiteral("Error: there is no tool called %1. The tools are web_search and web_read.")
                 .arg(call.name));
    }
}

void WebTools::cancel() {
    ++m_epoch;
    if (m_pending == Pending::Search || m_pending == Pending::Read) {
        if (m_web)
            m_web->cancel();
    }
    m_pending = Pending::None;
    m_key.clear();
}

void WebTools::fail(const QString& why) {
    m_pending = Pending::Answer;
    ToolResult result;
    result.failed = true;
    result.text = why;
    deliver(result);
}

// Siempre en diferido: quien llama a `run` no recibe el resultado dentro de la
// llamada, aunque la fuente conteste en el acto.
void WebTools::deliver(ToolResult result) {
    m_pending = Pending::Answer;
    result.callId = m_call.id;
    result.name = m_call.name;
    const int epoch = m_epoch;
    QMetaObject::invokeMethod(this, [this, result, epoch] {
        if (epoch != m_epoch)
            return;
        m_pending = Pending::None;
        emit finished(result);
    }, Qt::QueuedConnection);
}

}
