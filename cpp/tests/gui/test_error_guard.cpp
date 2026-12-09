// cpp/tests/gui/test_error_guard.cpp
// Greška u obradi događaja ne ruši plejer: upisuje se u log, a korisnik dobija jedno nemodalno
// obaveštenje (ista greška se ne prijavljuje dvaput). Prevod tests/test_error_guard.py; deo o
// greškama u Python nitima ovde nema smisla (izuzetak u C++ niti je greška programa).
#include <stdexcept>

#include <QMessageBox>
#include <QTest>
#include <QTimer>

#include "error_guard.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

class TestErrorGuard : public QObject {
    Q_OBJECT

private slots:
    void exceptionInSlotIsLoggedAndReportedOnce() {
        auto* app = static_cast<GuardedApplication*>(qApp);
        app->logFile = QStringLiteral("/tmp/audiowave.log");
        QObject receiver;
        int after = 0;
        QTest::ignoreMessage(QtCriticalMsg, "unexpected error (the player keeps running): boom");
        QTimer::singleShot(0, &receiver, [] { throw std::runtime_error("boom"); });
        QTimer::singleShot(5, &receiver, [&after] { ++after; });   // petlja radi dalje
        QVERIFY(waitUntil([&] { return after == 1; }, 2000));
        QCOMPARE(app->errors, 1);
        QMessageBox* box = app->box();
        QVERIFY(box != nullptr && box->isVisible() && !box->isModal());
        QCOMPARE(box->objectName(), QStringLiteral("errorGuardBox"));
        QVERIFY(box->informativeText().startsWith(QStringLiteral("boom")));
        QVERIFY(box->informativeText().contains(QStringLiteral("/tmp/audiowave.log")));
        box->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

        // Ista greška još jednom: samo u log, bez novog prozora.
        QTest::ignoreMessage(QtCriticalMsg, "unexpected error (the player keeps running): boom");
        QTimer::singleShot(0, &receiver, [] { throw std::runtime_error("boom"); });
        QVERIFY(waitUntil([&] { return app->errors == 2; }, 2000));
        QVERIFY(app->box() == nullptr);

        // Druga greška dok je prvo obaveštenje otvoreno: samo u log.
        QTest::ignoreMessage(QtCriticalMsg, "unexpected error (the player keeps running): first");
        QTest::ignoreMessage(QtCriticalMsg, "unexpected error (the player keeps running): unknown error");
        QTimer::singleShot(0, &receiver, [] { throw std::logic_error("first"); });
        QTimer::singleShot(1, &receiver, [] { throw 42; });
        QVERIFY(waitUntil([&] { return app->errors == 4; }, 2000));
        QVERIFY(app->box() != nullptr && app->box()->informativeText().startsWith(QStringLiteral("first")));
        app->box()->close();
    }
};

int main(int argc, char** argv) {
    aw::GuardedApplication app(argc, argv);
    TestErrorGuard test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_error_guard.moc"
