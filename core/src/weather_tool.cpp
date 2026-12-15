#include "hexcore/weather_tool.hpp"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>
#include <QMetaObject>
#include <QUrl>
#include <QUrlQuery>

namespace hexcore {

namespace {

// Cuánto se lee de cada respuesta: son JSON pequeños, pero la lista de sitios
// trae los códigos postales de cada uno.
const int kMaxAnswerChars = 400000;
// Cuántos días se piden y cuántos de los siguientes van en la tarjeta.
const int kForecastDays = 10;
const int kNextDays = 3;

QString textArgument(const ToolCall& call, const char* name) {
    const QJsonValue value = call.arguments.value(QLatin1String(name));
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toDouble());
    return {};
}

// El cielo, en inglés, para el modelo.
QString skyWords(const QString& sky) {
    static const QHash<QString, QString> words{
        {QStringLiteral("clear"), QStringLiteral("clear")},
        {QStringLiteral("partly"), QStringLiteral("partly cloudy")},
        {QStringLiteral("cloudy"), QStringLiteral("overcast")},
        {QStringLiteral("fog"), QStringLiteral("fog")},
        {QStringLiteral("drizzle"), QStringLiteral("drizzle")},
        {QStringLiteral("rain"), QStringLiteral("rain")},
        {QStringLiteral("snow"), QStringLiteral("snow")},
        {QStringLiteral("storm"), QStringLiteral("thunderstorm")}};
    return words.value(sky, sky);
}

int rounded(const QJsonValue& value) {
    return qRound(value.toDouble());
}

// Un día de la lista diaria, como va en la tarjeta.
QJsonObject dayOf(const QJsonObject& daily, int i) {
    const auto at = [&](const char* key) { return daily[QLatin1String(key)].toArray().at(i); };
    QJsonObject day{{QStringLiteral("date"), at("time").toString()},
                    {QStringLiteral("sky"), WeatherTool::sky(at("weather_code").toInt())},
                    {QStringLiteral("max"), rounded(at("temperature_2m_max"))},
                    {QStringLiteral("min"), rounded(at("temperature_2m_min"))}};
    // La lluvia no siempre viene (lejos en el pronóstico): entonces no se pone.
    if (!at("precipitation_probability_max").isNull())
        day.insert(QStringLiteral("rain"), rounded(at("precipitation_probability_max")));
    if (!at("wind_speed_10m_max").isNull())
        day.insert(QStringLiteral("wind"), rounded(at("wind_speed_10m_max")));
    return day;
}

// Un día, en una línea para el modelo.
QString dayLine(const QJsonObject& day) {
    const QDate date = QDate::fromString(day[QLatin1String("date")].toString(), Qt::ISODate);
    QString line = QStringLiteral("%1 (%2): %3, high %4°C, low %5°C")
                       .arg(day[QLatin1String("date")].toString(), QLocale::c().toString(date, QStringLiteral("dddd")),
                            skyWords(day[QLatin1String("sky")].toString()))
                       .arg(day[QLatin1String("max")].toInt())
                       .arg(day[QLatin1String("min")].toInt());
    if (day.contains(QLatin1String("rain")))
        line += QStringLiteral(", chance of rain %1%").arg(day[QLatin1String("rain")].toInt());
    if (day.contains(QLatin1String("wind")))
        line += QStringLiteral(", wind up to %1 km/h").arg(day[QLatin1String("wind")].toInt());
    return line;
}

// Qué día de la lista se pidió: "today" (o nada), "tomorrow", cuántos días
// desde hoy o una fecha. -1 si no está en el pronóstico.
int dayIndex(const QString& asked, const QJsonArray& dates) {
    const QString day = asked.trimmed().toLower();
    if (day.isEmpty() || day == QLatin1String("today") || day == QLatin1String("now") || day == QLatin1String("hoy"))
        return 0;
    if (day == QLatin1String("tomorrow") || day == QString::fromUtf8("mañana") || day == QLatin1String("manana"))
        return dates.size() > 1 ? 1 : -1;
    bool number = false;
    const int offset = day.toInt(&number);
    if (number)
        return offset >= 0 && offset < dates.size() ? offset : -1;
    for (qsizetype i = 0; i < dates.size(); ++i)
        if (dates.at(i).toString() == day.left(10))
            return int(i);
    return -1;
}

}

QString WeatherTool::sky(int code) {
    if (code <= 1)
        return QStringLiteral("clear");
    if (code == 2)
        return QStringLiteral("partly");
    if (code == 3)
        return QStringLiteral("cloudy");
    if (code == 45 || code == 48)
        return QStringLiteral("fog");
    if (code >= 51 && code <= 57)
        return QStringLiteral("drizzle");
    if ((code >= 71 && code <= 77) || code == 85 || code == 86)
        return QStringLiteral("snow");
    if (code >= 95)
        return QStringLiteral("storm");
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82))
        return QStringLiteral("rain");
    return QStringLiteral("cloudy");
}

WeatherTool::WeatherTool(QObject* parent) : ChatTool(parent) {}

void WeatherTool::setSource(WebSource* web) {
    if (m_web == web)
        return;
    cancel();
    if (m_web)
        m_web->disconnect(this);
    m_web = web;
    if (!m_web)
        return;
    connect(m_web, &WebSource::pageRead, this, [this](const QString& url, const WebPage& page, const QString& error) {
        if (url != m_key)
            return;
        if (m_pending == Pending::Place)
            placeFound(page.text, error);
        else if (m_pending == Pending::Forecast)
            forecastRead(page.text, error);
    });
}

QJsonArray WeatherTool::declarations() const {
    const auto text = [](const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                           {QStringLiteral("description"), description}};
    };
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("weather")},
                     {QStringLiteral("description"),
                      QStringLiteral("The current weather and the forecast for a town or city, for today or one of "
                                     "the next days. The person sees it as a card above your answer.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"),
                                   QJsonObject{{QStringLiteral("place"),
                                                text(QStringLiteral("The town or city, optionally followed by a comma "
                                                                    "and its region or country: \"Toledo, Spain\"."))},
                                               {QStringLiteral("day"),
                                                text(QStringLiteral("\"today\" (the default), \"tomorrow\" or a date "
                                                                    "as YYYY-MM-DD, up to nine days ahead."))}}},
                                  {QStringLiteral("required"), QJsonArray{QStringLiteral("place")}}}}}}}};
}

QString WeatherTool::instructions() const {
    return QStringLiteral(
        "For the weather and the forecast of a place, use the tool weather, not a web search. If the person names "
        "no place, use the town where they live if you know it; if you do not, ask them which place before "
        "calling. A place they only ask about once is not where they live. The person sees the figures in a card "
        "above your answer, so answer in a sentence or two without listing every number again.\n");
}

ToolActivity WeatherTool::writing() const {
    return {tr("Checking the weather…"), {}};
}

ToolActivity WeatherTool::afterwards() const {
    return {tr("Checking the weather…"), {}};
}

ToolActivity WeatherTool::running(const ToolCall& call) const {
    const QString place = textArgument(call, "place").simplified();
    return {place.isEmpty() ? tr("Checking the weather…") : tr("Checking the weather in %1").arg(place), {}};
}

QString WeatherTool::unavailable() const {
    return QStringLiteral("Error: the web is turned off for this message, so the weather cannot be checked. "
                          "Say so.");
}

void WeatherTool::run(const ToolCall& call, const ToolContext&) {
    ++m_epoch;
    m_call = call;
    m_key.clear();
    m_place.clear();
    m_region.clear();
    m_day = textArgument(call, "day");
    if (!m_web) {
        fail(QStringLiteral("Error: the web is not available."));
        return;
    }
    const QString asked = textArgument(call, "place").simplified().left(120);
    const QString name = asked.section(QLatin1Char(','), 0, 0).trimmed();
    if (name.size() < 2) {
        fail(QStringLiteral("Error: weather needs the name of a town or city in place. If you do not know "
                            "which place the person means, ask them."));
        return;
    }
    // Lo de detrás de la coma (región o país) elige entre los del mismo nombre.
    m_region = asked.section(QLatin1Char(','), 1).trimmed();
    QUrl url(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("name"), QString::fromLatin1(QUrl::toPercentEncoding(name)));
    query.addQueryItem(QStringLiteral("count"), m_region.isEmpty() ? QStringLiteral("1") : QStringLiteral("10"));
    query.addQueryItem(QStringLiteral("language"), QLocale().name().left(2).toLower());
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);
    m_pending = Pending::Place;
    m_key = url.toString(QUrl::FullyEncoded);
    m_web->read(m_key, kMaxAnswerChars);
}

void WeatherTool::placeFound(const QString& text, const QString& error) {
    const QJsonArray found = QJsonDocument::fromJson(text.toUtf8()).object()[QLatin1String("results")].toArray();
    if (!error.isEmpty()) {
        fail(QStringLiteral("Error: the weather service could not be reached (%1).").arg(error));
        return;
    }
    if (found.isEmpty()) {
        fail(QStringLiteral("Error: no place called \"%1\" was found. Check the spelling with the person, or "
                            "try the nearest larger town.")
                 .arg(textArgument(m_call, "place").simplified()));
        return;
    }
    // De los que se llaman así, el que está donde se dijo; si ninguno, el primero.
    QJsonObject place = found.first().toObject();
    // El servicio contesta en el idioma de Hex («España») y el modelo puede
    // decirlo en otro («Spain»): el país se compara también en inglés.
    QString where = m_region.toLower();
    if (where == QLatin1String("usa") || where == QLatin1String("u.s.a.") || where == QLatin1String("u.s."))
        where = QStringLiteral("us");
    else if (where == QLatin1String("uk") || where == QLatin1String("u.k."))
        where = QStringLiteral("gb");
    if (!where.isEmpty())
        for (const QJsonValue& candidate : found) {
            const QJsonObject o = candidate.toObject();
            const QString code = o[QLatin1String("country_code")].toString();
            const QStringList parts{o[QLatin1String("country")].toString(), code,
                                    QLocale::territoryToString(QLocale::codeToTerritory(code)),
                                    o[QLatin1String("admin1")].toString(), o[QLatin1String("admin2")].toString()};
            const bool there = std::any_of(parts.cbegin(), parts.cend(), [&](const QString& part) {
                return !part.isEmpty() && (part.toLower() == where || (where.size() > 3 && part.toLower().contains(where)));
            });
            if (there) {
                place = o;
                break;
            }
        }
    m_place = place[QLatin1String("name")].toString();
    QStringList region;
    for (const char* key : {"admin1", "country"}) {
        QString part = place[QLatin1String(key)].toString();
        // El servicio dice «Comunidad Autónoma de Cataluña»: en la tarjeta, «Cataluña».
        for (const char* lead : {"Comunidad Autónoma de ", "Comunidad Autónoma del ", "Autonomous Community of "})
            if (part.startsWith(QString::fromUtf8(lead), Qt::CaseInsensitive))
                part = part.mid(QString::fromUtf8(lead).size());
        if (!part.isEmpty() && part != m_place && !region.contains(part))
            region.append(part);
    }
    m_region = region.join(QStringLiteral(", "));

    QUrl url(QStringLiteral("https://api.open-meteo.com/v1/forecast"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("latitude"), QString::number(place[QLatin1String("latitude")].toDouble(), 'f', 4));
    query.addQueryItem(QStringLiteral("longitude"), QString::number(place[QLatin1String("longitude")].toDouble(), 'f', 4));
    query.addQueryItem(QStringLiteral("current"), QStringLiteral("temperature_2m,weather_code,wind_speed_10m,is_day"));
    query.addQueryItem(QStringLiteral("daily"),
                       QStringLiteral("weather_code,temperature_2m_max,temperature_2m_min,"
                                      "precipitation_probability_max,wind_speed_10m_max"));
    query.addQueryItem(QStringLiteral("timezone"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("forecast_days"), QString::number(kForecastDays));
    url.setQuery(query);
    m_pending = Pending::Forecast;
    m_key = url.toString(QUrl::FullyEncoded);
    m_web->read(m_key, kMaxAnswerChars);
}

void WeatherTool::forecastRead(const QString& text, const QString& error) {
    const QJsonObject answer = QJsonDocument::fromJson(text.toUtf8()).object();
    const QJsonObject daily = answer[QLatin1String("daily")].toObject();
    const QJsonArray dates = daily[QLatin1String("time")].toArray();
    if (!error.isEmpty() || dates.isEmpty()) {
        fail(QStringLiteral("Error: the forecast could not be read (%1).")
                 .arg(error.isEmpty() ? answer[QLatin1String("reason")].toString(QStringLiteral("no data")) : error));
        return;
    }
    const int at = dayIndex(m_day, dates);
    if (at < 0) {
        fail(QStringLiteral("Error: the forecast only covers from %1 (today there) to %2. Use day \"today\", "
                            "\"tomorrow\" or a date in that range as YYYY-MM-DD.")
                 .arg(dates.first().toString(), dates.last().toString()));
        return;
    }
    const QString where = m_region.isEmpty() ? m_place : QStringLiteral("%1 (%2)").arg(m_place, m_region);
    QJsonObject card = dayOf(daily, at);
    card.insert(QStringLiteral("kind"), QStringLiteral("weather"));
    card.insert(QStringLiteral("place"), m_place);
    card.insert(QStringLiteral("region"), m_region);
    card.insert(QStringLiteral("source"), QStringLiteral("Open-Meteo"));
    card.insert(QStringLiteral("asked"), QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm")));

    QString said = QStringLiteral("Weather in %1, from Open-Meteo. Today there is %2.\n").arg(where, dates.first().toString());
    // Lo de ahora mismo solo acompaña al día de hoy.
    const QJsonObject current = answer[QLatin1String("current")].toObject();
    if (at == 0 && current.contains(QLatin1String("temperature_2m"))) {
        const QString nowSky = sky(current[QLatin1String("weather_code")].toInt());
        card.insert(QStringLiteral("temp"), rounded(current[QLatin1String("temperature_2m")]));
        card.insert(QStringLiteral("sky"), nowSky);
        card.insert(QStringLiteral("night"), current[QLatin1String("is_day")].toInt(1) == 0);
        said += QStringLiteral("Right now: %1°C, %2, wind %3 km/h.\n")
                    .arg(rounded(current[QLatin1String("temperature_2m")]))
                    .arg(skyWords(nowSky))
                    .arg(rounded(current[QLatin1String("wind_speed_10m")]));
    }
    said += dayLine(dayOf(daily, at)) + QLatin1Char('\n');
    QJsonArray next;
    for (int i = at + 1; i < dates.size() && next.size() < kNextDays; ++i)
        next.append(dayOf(daily, i));
    if (!next.isEmpty()) {
        said += QStringLiteral("The days after:\n");
        for (const QJsonValue& day : std::as_const(next))
            said += dayLine(day.toObject()) + QLatin1Char('\n');
    }
    card.insert(QStringLiteral("days"), next);
    said += QStringLiteral("The person already sees these figures in a card above your answer: answer in a "
                           "sentence or two, without listing every number again.");

    ToolResult result;
    result.text = said;
    result.extra.insert(QStringLiteral("card"), card);
    deliver(result);
}

void WeatherTool::cancel() {
    ++m_epoch;
    if (m_web && (m_pending == Pending::Place || m_pending == Pending::Forecast))
        m_web->cancel();
    m_pending = Pending::None;
    m_key.clear();
}

void WeatherTool::fail(const QString& why) {
    ToolResult result;
    result.failed = true;
    result.text = why;
    deliver(result);
}

// Siempre en diferido: quien llama a `run` no recibe el resultado dentro de la
// llamada, aunque la fuente conteste en el acto.
void WeatherTool::deliver(ToolResult result) {
    m_pending = Pending::Answer;
    m_key.clear();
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
