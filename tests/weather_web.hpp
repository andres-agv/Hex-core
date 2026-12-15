#pragma once

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>

#include "canned_web.hpp"

// El servicio del tiempo, de mentira: contesta como Open-Meteo a las dos
// preguntas de `weather` (dónde está un sitio y su pronóstico), con diez días
// desde hoy. Lo demás de la web sigue siendo lo de `CannedWeb`.
class WeatherWeb : public CannedWeb {
public:
    // Los sitios que se llaman así, en el orden en que los daría el servicio.
    QJsonArray places{
        QJsonObject{{"name", "Toledo"}, {"latitude", 41.6639}, {"longitude", -83.5552}, {"country_code", "US"},
                    {"country", "Estados Unidos"}, {"admin1", "Ohio"}},
        QJsonObject{{"name", "Toledo"}, {"latitude", 39.8581}, {"longitude", -4.0226}, {"country_code", "ES"},
                    {"country", "España"}, {"admin1", "Comunidad Autónoma de Castilla-La Mancha"}, {"admin2", "Toledo"}}};
    QString weatherError;

    static QString day(int offset) { return QDate::currentDate().addDays(offset).toString(Qt::ISODate); }

    void read(const QString& url, int maxChars) override {
        const QString host = QUrl(url).host();
        if (!host.endsWith(QLatin1String("open-meteo.com"))) {
            CannedWeb::read(url, maxChars);
            return;
        }
        readUrls.append(url);
        QJsonObject answer;
        if (host.startsWith(QLatin1String("geocoding"))) {
            if (!places.isEmpty())
                answer.insert("results", places);
        } else {
            QJsonArray dates, codes, highs, lows, rain, wind;
            const int sky[10] = {2, 61, 0, 95, 3, 71, 45, 51, 1, 80};
            for (int i = 0; i < 10; ++i) {
                dates.append(day(i));
                codes.append(sky[i]);
                highs.append(12.4 + i);
                lows.append(3.6 + i);
                rain.append(10 * i);
                wind.append(8.2 + i);
            }
            answer = {{"current", QJsonObject{{"temperature_2m", 9.6}, {"weather_code", 0}, {"wind_speed_10m", 6.4}, {"is_day", 0}}},
                      {"daily", QJsonObject{{"time", dates}, {"weather_code", codes}, {"temperature_2m_max", highs},
                                            {"temperature_2m_min", lows}, {"precipitation_probability_max", rain},
                                            {"wind_speed_10m_max", wind}}}};
        }
        hexcore::WebPage page;
        page.url = url;
        page.text = QString::fromUtf8(QJsonDocument(answer).toJson(QJsonDocument::Compact));
        const QString error = weatherError;
        QTimer::singleShot(0, this, [this, url, page, error] { emit pageRead(url, error.isEmpty() ? page : hexcore::WebPage{}, error); });
    }
};
