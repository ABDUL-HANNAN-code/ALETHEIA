// SPDX-License-Identifier: GPL-3.0-or-later
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("vestara-gui"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("VESTARA OS forensic workstation GUI"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption rootOpt(QStringLiteral("cases-root"),
                               QStringLiteral("Directory holding VESTARA cases"),
                               QStringLiteral("dir"));
    QCommandLineOption caseOpt(QStringLiteral("case"),
                               QStringLiteral("Case directory to open"),
                               QStringLiteral("dir"));
    QCommandLineOption selftestOpt(QStringLiteral("selftest"),
                                   QStringLiteral("Build the window, process events and exit"));
    parser.addOption(rootOpt);
    parser.addOption(caseOpt);
    parser.addOption(selftestOpt);
    parser.process(app);

    QString casesRoot = parser.value(rootOpt);
    if (casesRoot.isEmpty()) {
        const QByteArray env = qgetenv("VESTARA_ROOT");
        casesRoot = env.isEmpty() ? QDir::currentPath() + QStringLiteral("/cases")
                                  : QString::fromLocal8Bit(env) + QStringLiteral("/cases");
    }
    const QString initialCase = parser.value(caseOpt);

    MainWindow window(QDir(casesRoot).absolutePath(), initialCase);
    window.show();

    if (parser.isSet(selftestOpt)) {
        QTimer::singleShot(150, &app, &QCoreApplication::quit);
        const int rc = app.exec();
        printf("VESTARA-GUI-SELFTEST OK (cases root: %s, cases: %d)\n",
               qPrintable(window.casesRoot()), window.caseDirs().size());
        return rc;
    }
    return app.exec();
}
