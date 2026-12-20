#include "panel_tabs.hpp"

#include <QDir>

#include "hexcore/file_preview.hpp"
#include "hexcore/web_address.hpp"

namespace hexui {

namespace {

const QLatin1String kWeb("web");
const QLatin1String kDesk("desk");

bool samePath(const QString& a, const QString& b) {
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#endif
    return QDir::cleanPath(QDir::fromNativeSeparators(a)).compare(QDir::cleanPath(QDir::fromNativeSeparators(b)),
                                                                  sensitivity) == 0;
}

}

int PanelTabs::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant PanelTabs::data(const QModelIndex& index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Tab& tab = m_tabs.at(index.row());
    switch (role) {
    case KindRole: return tab.kind;
    case LocationRole: return tab.location;
    case TitleRole: return tab.title;
    }
    return {};
}

QHash<int, QByteArray> PanelTabs::roleNames() const {
    return {{KindRole, "kind"}, {LocationRole, "location"}, {TitleRole, "title"}};
}

void PanelTabs::setCurrent(int row) {
    if (row < 0 || row >= count() || row == m_current)
        return;
    m_current = row;
    emit currentChanged();
    emit currentTabChanged();
}

QString PanelTabs::currentKind() const {
    return m_current < 0 ? QString() : m_tabs.at(m_current).kind;
}

QString PanelTabs::currentLocation() const {
    return m_current < 0 ? QString() : m_tabs.at(m_current).location;
}

int PanelTabs::find(const QString& kind, const QString& location) const {
    for (int row = 0; row < count(); ++row)
        if (m_tabs.at(row).kind == kind && m_tabs.at(row).location == location)
            return row;
    return -1;
}

void PanelTabs::append(const Tab& tab) {
    beginInsertRows({}, count(), count());
    m_tabs.append(tab);
    endInsertRows();
    emit countChanged();
    setCurrent(count() - 1);
}

void PanelTabs::openFile(const QString& path) {
    if (path.isEmpty())
        return;
    const QString kind = hexcore::FilePreview::kind(path);
    const int row = find(kind, path);
    if (row >= 0) {
        setCurrent(row);
        emit reloadRequested(row);
    } else {
        append({kind, path, hexcore::FilePreview::title(path)});
    }
    emit shown();
}

void PanelTabs::openPage(const QUrl& url, bool byPerson) {
    if (!hexcore::isWebPage(url))
        return;
    if (byPerson)
        m_asked.insert(url.toString());
    const int row = find(kWeb, url.toString());
    if (row >= 0)
        setCurrent(row);
    else
        append({kWeb, url.toString(), url.host()});
    emit shown();
}

void PanelTabs::openDesk() {
    const int row = find(kDesk, kDesk);
    if (row >= 0) {
        setCurrent(row);
    } else {
        beginInsertRows({}, 0, 0);
        m_tabs.prepend({kDesk, kDesk, tr("Desk")});
        if (m_current >= 0)
            ++m_current;
        endInsertRows();
        emit countChanged();
        m_current = -1;
        setCurrent(0);
    }
    emit shown();
}

void PanelTabs::closeDesk() {
    close(find(kDesk, kDesk));
}

void PanelTabs::refreshFile(const QString& path) {
    for (int row = 0; row < count(); ++row)
        if (m_tabs.at(row).kind != kWeb && m_tabs.at(row).kind != kDesk && samePath(m_tabs.at(row).location, path))
            emit reloadRequested(row);
}

void PanelTabs::pageMoved(int row, const QUrl& url, const QString& title) {
    if (row < 0 || row >= count() || m_tabs.at(row).kind != kWeb || !hexcore::isWebPage(url))
        return;
    Tab& tab = m_tabs[row];
    const QString name = title.trimmed().isEmpty() ? url.host() : title.simplified();
    if (tab.location == url.toString() && tab.title == name)
        return;
    tab.location = url.toString();
    tab.title = name;
    emit dataChanged(index(row), index(row), {LocationRole, TitleRole});
    if (row == m_current)
        emit currentTabChanged();
}

void PanelTabs::close(int row) {
    if (row < 0 || row >= count())
        return;
    beginRemoveRows({}, row, row);
    m_tabs.removeAt(row);
    // Al quitar la que se ve, la de su derecha ocupa su sitio (o la última).
    const int before = m_current;
    if (m_current > row || m_current >= count())
        --m_current;
    endRemoveRows();
    emit countChanged();
    if (m_current != before)
        emit currentChanged();
    if (m_current != before || before == row)
        emit currentTabChanged();
}

void PanelTabs::closeAll() {
    if (m_tabs.isEmpty())
        return;
    beginResetModel();
    m_tabs.clear();
    m_current = -1;
    endResetModel();
    emit countChanged();
    emit currentChanged();
    emit currentTabChanged();
}

void PanelTabs::reload() {
    if (m_current >= 0)
        emit reloadRequested(m_current);
}

}
