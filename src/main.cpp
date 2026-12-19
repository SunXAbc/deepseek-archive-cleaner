#include "mainwindow.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QIcon>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("DSHArchiveManager"));
    QCoreApplication::setApplicationName(QStringLiteral("DeepSeek 归档对话管理器"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // Pick a clean modern font available on Windows.
    QFont font = app.font();
    const QStringList preferred = {
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("Microsoft YaHei"),
        QStringLiteral("Segoe UI"),
    };
    const QStringList families = QFontDatabase::families();
    for (const QString &f : preferred) {
        if (families.contains(f)) { font.setFamily(f); break; }
    }
    font.setPointSize(10);
    app.setFont(font);
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setWindowIcon(QIcon(QCoreApplication::applicationDirPath() + QStringLiteral("/app.ico")));

    MainWindow w;
    w.show();
    return app.exec();
}
