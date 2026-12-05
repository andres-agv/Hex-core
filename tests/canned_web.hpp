#pragma once

#include <QHash>
#include <QStringList>
#include <QTimer>

#include <functional>

#include "hexcore/web_client.hpp"

// Una web de mentira para las pruebas: devuelve los resultados y las páginas que
// se le hayan dado, y apunta lo que se le pide. `later`: contesta en la vuelta
// siguiente del bucle de eventos, como la red. `hold`: no contesta hasta `release`.
class CannedWeb : public hexcore::WebSource {
public:
    struct Page {
        hexcore::WebPage page;
        QString error;
    };
    QList<hexcore::WebResult> results;
    QString searchError;
    QHash<QString, Page> pages;
    bool later = false;
    bool hold = false;

    QStringList asked;
    QStringList readUrls;
    int cancelled = 0;

    void search(const QString& query, int limit) override {
        asked.append(query);
        deliver([this, query, limit] {
            emit searched(query, searchError.isEmpty() ? results.mid(0, limit) : QList<hexcore::WebResult>(), searchError);
        });
    }
    void read(const QString& url, int maxChars) override {
        readUrls.append(url);
        deliver([this, url, maxChars] {
            Page page = pages.value(url, Page{{}, QStringLiteral("no existe")});
            page.page.text.truncate(maxChars);
            emit pageRead(url, page.page, page.error);
        });
    }
    void cancel() override { ++cancelled; }
    void download(const QString& url, const QString& path) override {
        downloads.append(url + QStringLiteral(" -> ") + path);
        emit downloaded(url, path, downloadError);
    }
    QStringList downloads;
    QString downloadError;

    // Los archivos que se pueden mirar, por dirección; los demás no existen.
    struct File {
        hexcore::WebFile file;
        QString error;
    };
    QHash<QString, File> files;
    QStringList inspectedUrls;
    void inspect(const QString& url) override {
        inspectedUrls.append(url);
        deliver([this, url] {
            const File file = files.value(url, File{{}, QStringLiteral("no existe")});
            emit inspected(url, file.file, file.error);
        });
    }

    void release() {
        const QList<std::function<void()>> pending = std::exchange(m_held, {});
        for (const auto& answer : pending)
            answer();
    }

private:
    void deliver(std::function<void()> answer) {
        if (hold)
            m_held.append(std::move(answer));
        else if (later)
            QTimer::singleShot(0, this, answer);
        else
            answer();
    }
    QList<std::function<void()>> m_held;
};
