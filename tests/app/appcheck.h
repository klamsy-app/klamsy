#pragma once

#include <QObject>
#include <QString>

// Compiled into the app only when it is built with KLAMSY_APP_CHECK: the app then starts as
// usual, with storage of its own, runs the checks below against its own window and quits.
namespace AppCheck {

// Keeps the check away from the user's settings and files. Call before anything reads them;
// the database stays in the working directory, so run in an empty one. The language in
// KLAMSY_APP_CHECK_LANGUAGE (a code such as "en" or "uk") is the one chosen for this run
void isolateStorage(const QString &organization, const QString &application);

// The settings may have turned the log off; the check says what it sees
void showMessages();

// The exit code of the app: 0 when every check passed
int run(QObject *window);

} // namespace AppCheck
