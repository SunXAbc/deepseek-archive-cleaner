// cliaudit.cpp - headless self-test for the DSH archive manager data layer.
//
// Build (qmake):  SOURCES += cliaudit.cpp dshstore.cpp
//                 CONFIG += console
// Usage:
//   cliaudit --data <test-home> --clean          run a deep clean of ALL
//                                                archived sessions and print JSON
//   cliaudit --data <test-home> --scan           scan only, print JSON summary
//
// It is installed as a separate executable, never inside the GUI package.

#include "dshstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

static void printJson(const QJsonObject &obj)
{
    QTextStream out(stdout);
    out << QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)) << Qt::endl;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QString home;
    bool clean = false;
    bool scanOnly = false;
    QString onlyId;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QLatin1String("--data") && i + 1 < argc) home = QString::fromLocal8Bit(argv[++i]);
        else if (a == QLatin1String("--clean")) clean = true;
        else if (a == QLatin1String("--scan")) scanOnly = true;
        else if (a == QLatin1String("--id") && i + 1 < argc) onlyId = QString::fromLocal8Bit(argv[++i]);
    }
    if (home.isEmpty()) {
        QTextStream(stderr) << "usage: cliaudit --data <home> [--scan|--clean] [--id <session-id>]" << Qt::endl;
        return 2;
    }
    qputenv("DSH_ARCHIVE_MANAGER_IGNORE_RUNNING", "1");

    DshStore store(QDir::cleanPath(home));
    ScanResult scan = store.scanSync();
    QJsonObject summary;
    summary.insert(QStringLiteral("ok"), scan.ok);
    summary.insert(QStringLiteral("error"), scan.error);
    summary.insert(QStringLiteral("helperError"), scan.helperError);
    summary.insert(QStringLiteral("inspectorOk"), scan.inspectorOk);
    summary.insert(QStringLiteral("nodePath"), scan.nodePath);
    summary.insert(QStringLiteral("total"), static_cast<int>(scan.sessions.size()));
    summary.insert(QStringLiteral("archivedCount"), scan.archivedCount);
    summary.insert(QStringLiteral("archivedBytes"), static_cast<double>(scan.archivedBytes));
    summary.insert(QStringLiteral("archivedCacheBytes"), static_cast<double>(scan.archivedCacheBytes));
    summary.insert(QStringLiteral("exclusiveAttachments"), scan.exclusiveAttachments);
    summary.insert(QStringLiteral("exclusiveAttachmentBytes"), static_cast<double>(scan.exclusiveAttachmentBytes));
    summary.insert(QStringLiteral("exclusiveImageCacheCount"), scan.exclusiveImageCacheCount);
    summary.insert(QStringLiteral("exclusiveImageCacheBytes"), static_cast<double>(scan.exclusiveImageCacheBytes));
    summary.insert(QStringLiteral("decodeClean"), scan.archivedSessionsDecodeClean);
    QJsonArray sess;
    for (const SessionInfo &s : scan.sessions) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), s.id);
        o.insert(QStringLiteral("archived"), s.archived);
        o.insert(QStringLiteral("title"), s.title);
        o.insert(QStringLiteral("bytes"), static_cast<double>(s.dirBytes));
        o.insert(QStringLiteral("attachments"), s.attachments.size());
        o.insert(QStringLiteral("parent"), s.parentId);
        o.insert(QStringLiteral("descendants"), s.descendantCount);
        o.insert(QStringLiteral("error"), s.error);
        sess.append(o);
    }
    summary.insert(QStringLiteral("sessions"), sess);
    if (scanOnly || !clean) {
        printJson(summary);
        return scan.ok ? 0 : 1;
    }

    QStringList selected;
    for (const SessionInfo &s : scan.sessions) {
        if (!s.archived) continue;
        if (!onlyId.isEmpty() && s.id != onlyId) continue;
        selected << s.id;
    }
    DeletePlan plan = DshStore::buildPlan(scan, selected, true);
    QJsonObject planObj;
    planObj.insert(QStringLiteral("ok"), plan.ok);
    planObj.insert(QStringLiteral("error"), plan.error);
    planObj.insert(QStringLiteral("selected"), plan.selectedIds.size());
    planObj.insert(QStringLiteral("closure"), plan.closureIds.size());
    planObj.insert(QStringLiteral("sessionBytes"), static_cast<double>(plan.sessionBytes));
    planObj.insert(QStringLiteral("attachmentTargets"), plan.attachments.size());
    planObj.insert(QStringLiteral("attachmentBytes"), static_cast<double>(plan.attachmentBytes));
    planObj.insert(QStringLiteral("cacheFiles"), plan.cacheFiles.size());
    planObj.insert(QStringLiteral("cacheBytes"), static_cast<double>(plan.cacheBytes));
    planObj.insert(QStringLiteral("attachmentsSafe"), plan.attachmentsSafe);
    QJsonArray warns;
    for (const QString &w : plan.warnings) warns.append(w);
    planObj.insert(QStringLiteral("warnings"), warns);
    summary.insert(QStringLiteral("plan"), planObj);
    if (!plan.ok) {
        printJson(summary);
        return 3;
    }
    DeleteResult res = DshStore::executePlan(plan);
    QJsonObject resObj;
    resObj.insert(QStringLiteral("ok"), res.ok);
    resObj.insert(QStringLiteral("error"), res.error);
    resObj.insert(QStringLiteral("sessionsDeleted"), res.sessionsDeleted);
    resObj.insert(QStringLiteral("sessionsFailed"), res.sessionsFailed);
    resObj.insert(QStringLiteral("sessionBytesFreed"), static_cast<double>(res.sessionBytesFreed));
    resObj.insert(QStringLiteral("projCacheDeleted"), res.projCacheDeleted);
    resObj.insert(QStringLiteral("attachmentsDeleted"), res.attachmentsDeleted);
    resObj.insert(QStringLiteral("attachmentBytesFreed"), static_cast<double>(res.attachmentBytesFreed));
    resObj.insert(QStringLiteral("cacheDeleted"), res.cacheDeleted);
    resObj.insert(QStringLiteral("cacheBytesFreed"), static_cast<double>(res.cacheBytesFreed));
    resObj.insert(QStringLiteral("recordsRemoved"), res.recordsRemoved);
    resObj.insert(QStringLiteral("workspaceUpdated"), res.workspaceUpdated);
    resObj.insert(QStringLiteral("filesIndexUpdated"), res.filesIndexUpdated);
    resObj.insert(QStringLiteral("totalBytesFreed"), static_cast<double>(res.totalBytesFreed));
    QJsonArray errs;
    for (const QString &e : res.errors) errs.append(e);
    resObj.insert(QStringLiteral("errors"), errs);
    QJsonArray rwarns;
    for (const QString &w : res.warnings) rwarns.append(w);
    resObj.insert(QStringLiteral("warnings"), rwarns);
    summary.insert(QStringLiteral("result"), resObj);
    printJson(summary);
    return res.ok ? 0 : 4;
}
