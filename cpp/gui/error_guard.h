// cpp/gui/error_guard.h
// Neuhvaćene greške ne ruše plejer (kao ErrorGuard u Python verziji): izuzetak iz obrade događaja
// (slot, tajmer, klik) se upisuje u log, a korisnik dobija jedno nemodalno obaveštenje — ista
// greška se ne prijavljuje dvaput, a dok je jedno obaveštenje otvoreno, novo se ne otvara.
#pragma once

#include <QApplication>
#include <QPointer>
#include <QSet>
#include <QString>

class QMessageBox;

namespace aw {

class GuardedApplication : public QApplication {
public:
    using QApplication::QApplication;

    bool notify(QObject* receiver, QEvent* event) override;

    QString logFile;   // prikazuje se u obaveštenju
    int errors = 0;
    QMessageBox* box() const { return box_; }

private:
    void report(const QString& message);

    QSet<QString> reported_;
    QPointer<QMessageBox> box_;
};

}  // namespace aw
