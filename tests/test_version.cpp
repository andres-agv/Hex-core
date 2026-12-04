#include <QTest>

#include "hexcore/version.hpp"

class VersionTest : public QObject {
    Q_OBJECT
private slots:
    void noEstaVacia() { QVERIFY(!hexcore::version().isEmpty()); }
};

QTEST_APPLESS_MAIN(VersionTest)
#include "test_version.moc"
