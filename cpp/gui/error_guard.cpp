// cpp/gui/error_guard.cpp
#include "error_guard.h"

#include <exception>

#include <QLoggingCategory>
#include <QMessageBox>

Q_LOGGING_CATEGORY(lcError, "audiowave.error")

namespace aw {

bool GuardedApplication::notify(QObject* receiver, QEvent* event) {
    try {
        return QApplication::notify(receiver, event);
    } catch (const std::exception& error) {
        report(QString::fromUtf8(error.what()));
    } catch (...) {
        report(QStringLiteral("unknown error"));
    }
    return false;
}

void GuardedApplication::report(const QString& message) {
    ++errors;
    qCCritical(lcError, "unexpected error (the player keeps running): %s", qUtf8Printable(message));
    if (reported_.contains(message) || (box_ && box_->isVisible())) return;
    reported_.insert(message);
    auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("AudioWave"),
                                QStringLiteral("Something went wrong, but the player keeps running."), QMessageBox::Ok,
                                activeWindow());
    const QString where = logFile.isEmpty() ? QString() : QStringLiteral("\n\nDetails were written to %1").arg(logFile);
    box->setInformativeText(message.left(500) + where);
    box->setModal(false);
    box->setObjectName(QStringLiteral("errorGuardBox"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->show();
    box_ = box;
}

}  // namespace aw
