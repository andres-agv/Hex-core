#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QUrl>

namespace hexui {

// Lo que hay abierto en el panel lateral, en orden, y cuál se ve. Cada pestaña
// es un fichero del equipo o una página de Internet. Solo lleva la cuenta: cómo
// se pinta cada clase es de `SidePanel.qml`. Quien quiera enseñar algo al lado
// de la conversación llama a `openFile` u `openPage`; nadie más toca las vistas.
class PanelTabs : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // La que se ve; -1 sin ninguna.
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)
    // La clase y el sitio de la que se ve; vacíos sin ninguna.
    Q_PROPERTY(QString currentKind READ currentKind NOTIFY currentTabChanged)
    Q_PROPERTY(QString currentLocation READ currentLocation NOTIFY currentTabChanged)
public:
    enum Role {
        KindRole = Qt::UserRole + 1,  // la de `FilePreview::kind`, o "web"
        LocationRole,                 // la ruta del fichero o la dirección de la página
        TitleRole,
    };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_tabs.size()); }
    int current() const { return m_current; }
    void setCurrent(int row);
    QString currentKind() const;
    QString currentLocation() const;

    // Abre un fichero, o vuelve a su pestaña y lo lee otra vez.
    Q_INVOKABLE void openFile(const QString& path);
    // Abre una página (solo http o https), o vuelve a su pestaña. `byPerson`:
    // la pidió la persona (la escribió o pulsó su enlace), no el modelo; si es
    // de su equipo o de su red, ese sitio vale (`WebGuard::trust`).
    Q_INVOKABLE void openPage(const QUrl& url, bool byPerson = false);
    // Si la persona pidió ella misma esa dirección.
    Q_INVOKABLE bool askedByPerson(const QString& location) const { return m_asked.contains(location); }
    // La página de esa pestaña ha ido a otra dirección o ha cambiado de título.
    Q_INVOKABLE void pageMoved(int row, const QUrl& url, const QString& title);
    // La mesa de trabajo del chat (`Desk`): una pestaña más, siempre la
    // primera, de clase "desk". Abrirla vuelve a ella si ya está.
    Q_INVOKABLE void openDesk();
    Q_INVOKABLE void closeDesk();
    // Ese fichero ha cambiado: si está abierto, su vista lo lee otra vez, sin
    // cambiar la pestaña que se ve.
    Q_INVOKABLE void refreshFile(const QString& path);
    Q_INVOKABLE void close(int row);
    Q_INVOKABLE void closeAll();
    // Volver a leer lo que se ve.
    Q_INVOKABLE void reload();

signals:
    void countChanged();
    void currentChanged();
    void currentTabChanged();
    // Se ha pedido enseñar algo: el panel tiene que estar a la vista.
    void shown();
    // La vista de esa pestaña tiene que leer otra vez lo suyo.
    void reloadRequested(int row);

private:
    struct Tab {
        QString kind;
        QString location;
        QString title;
    };
    int find(const QString& kind, const QString& location) const;
    void append(const Tab& tab);

    QList<Tab> m_tabs;
    QSet<QString> m_asked;
    int m_current = -1;
};

}
