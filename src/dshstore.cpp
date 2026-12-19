#include "dshstore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace {

QStringList objectFilesForAttachment(const QString &home, const QString &id)
{
    QStringList paths;
    const QString root = home + QStringLiteral("/attachments/v1");
    const QString shortHash = id.left(2);
    paths << QStringLiteral("%1/objects/%2/%3").arg(root, shortHash, id);
    paths << QStringLiteral("%1/file-objects/%2/%3").arg(root, shortHash, id);
    return paths;
}

qint64 dirSizeSafe(const QString &path)
{
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

qint64 dirLatestActivity(const QString &path)
{
    qint64 latest = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const qint64 t = it.fileInfo().lastModified().toMSecsSinceEpoch();
        if (t > latest) latest = t;
    }
    return latest;
}

bool readJsonFile(const QString &path, QJsonDocument *doc, QString *error, bool *missing = nullptr)
{
    if (missing) *missing = false;
    QFile f(path);
    if (!f.exists()) {
        if (missing) *missing = true;
        if (error) *error = QStringLiteral("文件不存在: %1").arg(path);
        return false;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取 %1: %2").arg(path, f.errorString());
        return false;
    }
    const QByteArray data = f.readAll();
    f.close();
    QJsonParseError pe;
    *doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc->isObject()) {
        if (error) *error = QStringLiteral("JSON 解析失败 %1: %2").arg(path, pe.errorString());
        return false;
    }
    return true;
}

bool writeJsonFileAtomic(const QString &path, const QJsonDocument &doc, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("无法写入 %1: %2").arg(path, f.errorString());
        return false;
    }
    f.write(doc.toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = QStringLiteral("写入失败 %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}

void clearReadOnlyRecursive(const QString &path)
{
    QFileInfo fi(path);
    auto makeWritable = [](const QString &p) {
        QFile f(p);
        f.setPermissions(f.permissions() | QFileDevice::WriteOwner | QFileDevice::WriteUser
                         | QFileDevice::WriteGroup | QFileDevice::WriteOther);
    };
    if (fi.isDir() && !fi.isSymLink()) {
        QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            makeWritable(it.filePath());
        }
        makeWritable(path);
    } else if (fi.exists()) {
        makeWritable(path);
    }
}

bool removePath(const QString &path, QString *error)
{
    QFileInfo fi(path);
    if (!fi.exists()) return true;
    // DSH attachment objects are written read-only on Windows; QFile::remove
    // cannot delete them without clearing the attribute first.
    clearReadOnlyRecursive(path);
    if (fi.isDir() && !fi.isSymLink()) {
        QDir dir(path);
        if (!dir.removeRecursively()) {
            if (error) *error = QStringLiteral("无法删除目录: %1").arg(path);
            return false;
        }
        return true;
    }
    if (!QFile::remove(path)) {
        if (error) *error = QStringLiteral("无法删除文件: %1").arg(path);
        return false;
    }
    return true;
}

QString titleFromCacheFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return {};
    const QJsonObject rows = doc.object().value(QStringLiteral("record")).toObject()
                                 .value(QStringLiteral("rows")).toObject();
    return rows.value(QStringLiteral("title")).toObject().value(QStringLiteral("val")).toString();
}

int turnsFromCacheFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return 0;
    const QJsonObject rows = doc.object().value(QStringLiteral("record")).toObject()
                                 .value(QStringLiteral("rows")).toObject();
    const QJsonObject outline = rows.value(QStringLiteral("turnOutline")).toObject()
                                   .value(QStringLiteral("val")).toObject();
    return static_cast<int>(outline.value(QStringLiteral("turns")).toArray().size());
}

SessionInfo parseInspectorLine(const QJsonObject &obj, const QString &home)
{
    SessionInfo info;
    info.id = obj.value(QStringLiteral("id")).toString();
    info.logPath = obj.value(QStringLiteral("file")).toString();
    info.dirPath = QFileInfo(info.logPath).dir().absolutePath();
    const QString cacheFile = home + QStringLiteral("/storages/session_projcache/sessions/")
                              + info.id + QStringLiteral(".json");
    if (QFileInfo::exists(cacheFile)) info.cachePath = cacheFile;
    const QString parent = obj.value(QStringLiteral("parent")).toString();
    if (!parent.isEmpty() && parent != QStringLiteral("null")) info.parentId = parent;
    info.cwd = obj.value(QStringLiteral("cwd")).toString();
    info.createdAt = static_cast<qint64>(obj.value(QStringLiteral("createdAt")).toDouble());
    info.lastActiveAt = static_cast<qint64>(obj.value(QStringLiteral("lastTime")).toDouble());
    info.title = obj.value(QStringLiteral("title")).toString();
    info.error = obj.value(QStringLiteral("error")).toString();
    for (const QJsonValue &v : obj.value(QStringLiteral("attachments")).toArray()) {
        if (v.isString()) info.attachments << v.toString();
    }
    return info;
}

} // namespace

DshStore::DshStore(QString home) : m_home(std::move(home))
{
}

QString DshStore::defaultHome()
{
    const QString env = qEnvironmentVariable("DSH_HOME").trimmed();
    if (!env.isEmpty()) return QDir::cleanPath(env);
    return QDir::cleanPath(QDir::homePath() + QStringLiteral("/.dsh"));
}

QString DshStore::appDataDir()
{
    const QString overrideDir = qEnvironmentVariable("DSH_ARCHIVE_APP_DATA").trimmed();
    QString dir;
    if (!overrideDir.isEmpty()) {
        dir = QDir::cleanPath(overrideDir);
    } else {
        QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (base.isEmpty()) base = QDir::tempPath();
        dir = QDir::cleanPath(base + QStringLiteral("/DSHArchiveManager"));
    }
    QDir().mkpath(dir);
    return dir;
}

QString DshStore::helperScriptPath()
{
    const QString overrideScript = qEnvironmentVariable("DSH_INSPECT_HELPER").trimmed();
    if (!overrideScript.isEmpty() && QFileInfo::exists(overrideScript))
        return QDir::cleanPath(overrideScript);
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + QStringLiteral("/helper/dsh_inspect.js"),
        appDir + QStringLiteral("/dsh_inspect.js"),
        appDir + QStringLiteral("/../src/helper/dsh_inspect.js"),
        appDir + QStringLiteral("/../helper/dsh_inspect.js"),
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) return QDir::cleanPath(c);
    }
    return QDir::cleanPath(candidates.first());
}

QString DshStore::findNodeExecutable(const QString &home)
{
    const QString env = qEnvironmentVariable("DSH_NODE").trimmed();
    if (!env.isEmpty() && QFileInfo::exists(env)) return env;

    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates;
    // A private copy shipped next to the EXE always wins, so the tool works
    // even when DSH installed no per-user runtime under ~/.dsh.
    candidates << appDir + QStringLiteral("/node/node.exe")
               << appDir + QStringLiteral("/node/bin/node.exe")
               << appDir + QStringLiteral("/runtime/node.exe")
               << appDir + QStringLiteral("/runtime/node/bin/node.exe")
               << appDir + QStringLiteral("/node.exe")
               << home + QStringLiteral("/dsh-runtimes/dsh-primary-runtime/dependencies/node/bin/node.exe");
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (!local.isEmpty()) {
        QDir base(local + QStringLiteral("/Programs"));
        if (base.exists()) {
            for (const QString &sub : base.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (!sub.contains(QStringLiteral("DeepSeek"), Qt::CaseInsensitive)) continue;
                candidates << base.absoluteFilePath(sub + QStringLiteral("/resources/runtime/primary-runtime/dependencies/node/bin/node.exe"));
                candidates << base.absoluteFilePath(sub + QStringLiteral("/resources/runtime/node/bin/node.exe"));
            }
        }
    }
#ifdef Q_OS_WIN
    candidates << QStringLiteral("C:/Program Files/nodejs/node.exe")
               << QStringLiteral("C:/Program Files (x86)/nodejs/node.exe");
#endif
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c) && QFileInfo(c).isFile()) return QDir::cleanPath(c);
    }
    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("node"));
    if (!onPath.isEmpty()) return onPath;
    return {};
}

bool DshStore::isDshRunning()
{
    if (qEnvironmentVariableIsSet("DSH_ARCHIVE_MANAGER_IGNORE_RUNNING"))
        return false;
#ifdef Q_OS_WIN
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool running = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            const QString name = QString::fromWCharArray(pe.szExeFile);
            if (name.contains(QStringLiteral("DeepSeek Harness"), Qt::CaseInsensitive)) {
                running = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return running;
#else
    return false;
#endif
}

QString DshStore::formatBytes(qint64 bytes)
{
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024LL * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024) return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString DshStore::shortId(const QString &id)
{
    if (id.startsWith(QStringLiteral("session-")))
        return id.left(13) + QStringLiteral("…") + id.right(4);
    if (id.size() > 18) return id.left(8) + QStringLiteral("…") + id.right(8);
    return id;
}

QString DshStore::homeShorten(const QString &path, const QString &home)
{
    QString p = QDir::toNativeSeparators(path);
    const QString h = QDir::toNativeSeparators(home);
    if (p.startsWith(h, Qt::CaseInsensitive)) p = QStringLiteral("~/.dsh") + p.mid(h.size());
    return p;
}

ScanResult DshStore::scanSync() const
{
    ScanResult r;
    r.home = m_home;
    if (m_home.isEmpty() || !QDir(m_home).exists()) {
        r.error = QStringLiteral("未找到 DeepSeek Harness 数据目录: %1").arg(m_home);
        return r;
    }

    QString wsError;
    bool wsMissing = false;
    QJsonDocument wsDoc;
    const QString wsPath = m_home + QStringLiteral("/storages/workspace.json");
    if (!readJsonFile(wsPath, &wsDoc, &wsError, &wsMissing)) {
        r.error = wsMissing ? QStringLiteral("未找到归档索引文件: %1").arg(wsPath) : wsError;
        return r;
    }
    const QJsonObject wsRoot = wsDoc.object();
    const QJsonObject wsGlobal = wsRoot.value(QStringLiteral("global")).toObject();
    for (const QJsonValue &v : wsGlobal.value(QStringLiteral("archivedSessionIds")).toArray()) {
        if (v.isString()) r.archivedIds << v.toString();
    }

    // Locate session directories (works with or without Node).
    QHash<QString, QString> dirBySession;
    {
        QDir sessionsRoot(m_home + QStringLiteral("/sessions"));
        if (sessionsRoot.exists()) {
            for (const QString &proj : sessionsRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const QString projPath = sessionsRoot.absoluteFilePath(proj);
                for (const QString &sid : QDir(projPath).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    dirBySession.insert(sid, projPath + QLatin1Char('/') + sid);
                }
            }
        }
    }

    // Run the Node inspector for titles, timestamps and attachment references.
    QHash<QString, SessionInfo> inspected;
    const QString node = findNodeExecutable(m_home);
    r.nodePath = node;
    const QString helper = helperScriptPath();
    if (node.isEmpty()) {
        r.helperError = QStringLiteral("未找到 Node.js 运行时，无法解析压缩日志中的标题与附件引用");
    } else if (!QFileInfo::exists(helper)) {
        r.helperError = QStringLiteral("未找到检查脚本: %1").arg(helper);
    } else {
        QProcess proc;
        proc.setProgram(node);
        proc.setArguments({helper, m_home + QStringLiteral("/sessions")});
        proc.setProcessChannelMode(QProcess::SeparateChannels);
        proc.start();
        if (!proc.waitForStarted(15000)) {
            r.helperError = QStringLiteral("无法启动 Node.js: %1").arg(proc.errorString());
        } else {
            QByteArray out, err;
            const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 180000;
            bool timedOut = false;
            while (proc.state() != QProcess::NotRunning) {
                if (!proc.waitForFinished(150)) {
                    out += proc.readAllStandardOutput();
                    err += proc.readAllStandardError();
                    if (QDateTime::currentMSecsSinceEpoch() > deadline) {
                        timedOut = true;
                        proc.kill();
                        proc.waitForFinished(3000);
                        break;
                    }
                }
            }
            out += proc.readAllStandardOutput();
            err += proc.readAllStandardError();
            const int code = proc.exitCode();
            if (timedOut) {
                r.helperError = QStringLiteral("会话日志扫描超时");
            } else if (code != 0) {
                r.helperError = QStringLiteral("检查脚本失败 (exit %1): %2")
                                    .arg(code)
                                    .arg(QString::fromLocal8Bit(err.trimmed()));
            } else {
                bool done = false;
                for (const QByteArray &rawLine : out.split('\n')) {
                    const QByteArray line = rawLine.trimmed();
                    if (line.isEmpty()) continue;
                    const QJsonDocument jd = QJsonDocument::fromJson(line);
                    if (!jd.isObject()) continue;
                    const QJsonObject obj = jd.object();
                    const QString t = obj.value(QStringLiteral("t")).toString();
                    if (t == QLatin1String("s")) {
                        const SessionInfo info = parseInspectorLine(obj, m_home);
                        if (!info.id.isEmpty()) inspected.insert(info.id, info);
                    } else if (t == QLatin1String("done")) {
                        done = true;
                    }
                }
                if (done) r.inspectorOk = true;
                else r.helperError = QStringLiteral("检查脚本输出不完整");
            }
        }
    }

    QSet<QString> seenIds;
    for (auto it = inspected.begin(); it != inspected.end(); ++it) seenIds.insert(it.key());
    for (auto it = dirBySession.begin(); it != dirBySession.end(); ++it) seenIds.insert(it.key());
    for (const QString &sid : r.archivedIds) seenIds.insert(sid);

    const QString cacheDir = m_home + QStringLiteral("/storages/session_projcache/sessions");
    for (const QString &sid : seenIds) {
        SessionInfo info = inspected.value(sid);
        info.id = sid;
        info.archived = r.archivedIds.contains(sid);
        const QString dir = dirBySession.value(sid);
        info.missing = dir.isEmpty();
        if (!info.missing) {
            info.dirPath = dir;
            if (info.logPath.isEmpty()) {
                QDir d(dir);
                for (const QString &f : d.entryList({QStringLiteral("session*.jsonl.zstd")}, QDir::Files))
                    info.logPath = d.absoluteFilePath(f);
            }
            info.dirBytes = dirSizeSafe(dir);
            if (info.lastActiveAt <= 0) info.lastActiveAt = dirLatestActivity(dir);
        }
        const QString cacheFile = cacheDir + QLatin1Char('/') + sid + QStringLiteral(".json");
        if (QFileInfo::exists(cacheFile)) {
            info.cachePath = cacheFile;
            if (info.title.isEmpty()) info.title = titleFromCacheFile(cacheFile);
            if (info.turns == 0) info.turns = turnsFromCacheFile(cacheFile);
        }
        if (info.title.isEmpty()) info.title = QStringLiteral("(无标题对话)");
        if (info.createdAt <= 0 && !info.logPath.isEmpty())
            info.createdAt = QFileInfo(info.logPath).birthTime().toMSecsSinceEpoch();
        r.sessions.append(info);
        if (!info.missing) r.parentBySession.insert(sid, info.parentId);
        r.attachmentsBySession.insert(sid, info.attachments);
        r.errorsBySession.insert(sid, info.error);
    }

    // Workspace membership.
    QHash<QString, QString> parentById;
    for (const SessionInfo &s : r.sessions) parentById.insert(s.id, s.parentId);
    QSet<QString> members;
    QJsonObject tables = wsRoot.value(QStringLiteral("tables")).toObject();
    const QJsonObject workspaces = tables.value(QStringLiteral("workspaces")).toObject();
    for (const QString &key : workspaces.keys()) {
        const QJsonArray sids = workspaces.value(key).toObject().value(QStringLiteral("sessionIds")).toArray();
        for (const QJsonValue &v : sids)
            if (v.isString()) members.insert(v.toString());
    }

    for (SessionInfo &s : r.sessions) {
        s.inWorkspace = members.contains(s.id);
        QSet<QString> closure;
        QVector<QString> stack{s.id};
        while (!stack.isEmpty()) {
            const QString cur = stack.takeLast();
            for (auto it = parentById.begin(); it != parentById.end(); ++it) {
                if (it.value() != cur) continue;
                if (it.key() != s.id && !closure.contains(it.key())) {
                    closure.insert(it.key());
                    stack.append(it.key());
                }
            }
        }
        s.descendantCount = closure.size();
        qint64 descendantBytes = 0;
        for (const SessionInfo &other : r.sessions)
            if (closure.contains(other.id)) descendantBytes += other.dirBytes;
        s.descendantBytes = descendantBytes;
    }

    // Size of attachment objects referenced by sessions (best effort).
    for (const SessionInfo &s : r.sessions) {
        for (const QString &att : s.attachments) {
            if (r.attachmentBytesById.contains(att)) continue;
            qint64 bytes = 0;
            for (const QString &p : objectFilesForAttachment(m_home, att))
                if (QFileInfo::exists(p) && QFileInfo(p).isFile()) bytes += QFileInfo(p).size();
            r.attachmentBytesById.insert(att, bytes);
        }
    }

    std::sort(r.sessions.begin(), r.sessions.end(), [](const SessionInfo &a, const SessionInfo &b) {
        if (a.lastActiveAt != b.lastActiveAt) return a.lastActiveAt > b.lastActiveAt;
        return a.id < b.id;
    });

    // --- Dashboard summary -------------------------------------------------
    QSet<QString> archivedSet;
    QSet<QString> survivingAttachments;
    for (const SessionInfo &s : r.sessions) {
        if (!s.archived) {
            for (const QString &a : s.attachments) survivingAttachments.insert(a);
            continue;
        }
        archivedSet.insert(s.id);
        r.archivedCount += 1;
        r.archivedBytes += s.dirBytes;
        if (!s.cachePath.isEmpty()) {
            r.archivedCacheCount += 1;
            r.archivedCacheBytes += QFileInfo(s.cachePath).size();
        }
        if (!s.error.isEmpty()) r.archivedSessionsDecodeClean = false;
    }
    if (!r.inspectorOk) r.archivedSessionsDecodeClean = false;

    // Deep-clean estimate: attachments referenced only by sessions that are
    // being removed together, i.e. referenced by archived sessions and by no
    // surviving session.  Computed against "all archived removed at once".
    QSet<QString> archivedAttachments;
    for (const SessionInfo &s : r.sessions) {
        if (!s.archived) continue;
        for (const QString &a : s.attachments) archivedAttachments.insert(a);
    }
    QSet<QString> exclusive;
    for (const QString &a : archivedAttachments)
        if (!survivingAttachments.contains(a)) exclusive.insert(a);
    for (const QString &a : exclusive) {
        const qint64 bytes = r.attachmentBytesById.value(a, 0);
        if (bytes > 0) {
            r.exclusiveAttachments += 1;
            r.exclusiveAttachmentBytes += bytes;
        }
    }

    // Request-image cache reachable only through attachments exclusive to archives.
    const QString filesIndexPath = m_home + QStringLiteral("/llm-deepseek/files-v3.json");
    if (r.inspectorOk && r.archivedSessionsDecodeClean && QFileInfo::exists(filesIndexPath)) {
        QJsonDocument idxDoc;
        QString idxErr;
        if (readJsonFile(filesIndexPath, &idxDoc, &idxErr)) {
            const QJsonArray records = idxDoc.object().value(QStringLiteral("records")).toArray();
            QSet<QString> exclusiveVariants, survivingVariants;
            for (const QJsonValue &rv : records) {
                const QJsonObject rec = rv.toObject();
                const QString aid = rec.value(QStringLiteral("attachmentId")).toString().section(QLatin1Char(':'), -1);
                const QString vid = rec.value(QStringLiteral("variantId")).toString().section(QLatin1Char(':'), -1);
                if (aid.isEmpty() || vid.isEmpty()) continue;
                if (exclusive.contains(aid)) exclusiveVariants.insert(vid);
                else survivingVariants.insert(vid);
            }
            const QString cacheRoot = m_home + QStringLiteral("/cache/attachments/request-images");
            for (const QString &vid : exclusiveVariants) {
                if (survivingVariants.contains(vid)) continue;
                const QString p = cacheRoot + QLatin1Char('/') + vid.left(2) + QLatin1Char('/') + vid;
                if (QFileInfo::exists(p) && QFileInfo(p).isFile()) {
                    r.exclusiveImageCacheCount += 1;
                    r.exclusiveImageCacheBytes += QFileInfo(p).size();
                }
            }
        }
    }

    r.ok = true;
    return r;
}

DeletePlan DshStore::buildPlan(const ScanResult &scan, const QStringList &selectedIds, bool deepClean)
{
    DeletePlan plan;
    plan.home = scan.home;
    plan.deepClean = deepClean;
    plan.inspectorOk = scan.inspectorOk;
    if (!scan.ok) {
        plan.error = scan.error.isEmpty() ? QStringLiteral("扫描结果无效") : scan.error;
        return plan;
    }
    QHash<QString, SessionInfo> byId;
    for (const SessionInfo &s : scan.sessions) byId.insert(s.id, s);
    for (const QString &id : selectedIds) {
        if (id.isEmpty() || !byId.contains(id)) {
            plan.warnings << QStringLiteral("跳过未知会话: %1").arg(id);
            continue;
        }
        if (!byId.value(id).archived) {
            plan.warnings << QStringLiteral("跳过未归档会话: %1").arg(shortId(id));
            continue;
        }
        if (!plan.selectedIds.contains(id)) plan.selectedIds << id;
    }
    if (plan.selectedIds.isEmpty()) {
        plan.error = QStringLiteral("没有选中任何已归档对话");
        return plan;
    }

    QHash<QString, QStringList> children;
    for (const SessionInfo &s : scan.sessions) {
        if (!s.parentId.isEmpty() && byId.contains(s.parentId)) children[s.parentId] << s.id;
    }
    QSet<QString> closure;
    QStringList queue = plan.selectedIds;
    while (!queue.isEmpty()) {
        const QString cur = queue.takeLast();
        if (closure.contains(cur)) continue;
        closure.insert(cur);
        for (const QString &child : children.value(cur))
            if (!closure.contains(child)) queue << child;
    }
    plan.closureIds = closure.values();
    std::sort(plan.closureIds.begin(), plan.closureIds.end());
    for (const QString &id : plan.closureIds) {
        const SessionInfo s = byId.value(id);
        plan.closureSessions.append(s);
        plan.sessionBytesById.insert(id, s.dirBytes);
        plan.sessionBytes += s.dirBytes;
        if (plan.selectedIds.contains(id)) plan.selectedBytes += s.dirBytes;
        else {
            plan.descendantOnlyIds << id;
            plan.descendantBytes += s.dirBytes;
        }
    }

    if (!deepClean) {
        plan.ok = true;
        return plan;
    }

    if (!scan.inspectorOk) {
        plan.error = QStringLiteral("深度清理不可用：%1").arg(scan.helperError);
        return plan;
    }

    bool anyDecodeError = false;
    for (const SessionInfo &s : scan.sessions) {
        if (!s.error.isEmpty()) { anyDecodeError = true; break; }
    }
    if (anyDecodeError) {
        plan.attachmentsSafe = false;
        plan.warnings << QStringLiteral("有会话日志未能完整解码，为安全起见不会清理共享附件对象与缓存。");
    } else {
        plan.attachmentsSafe = true;
    }

    // Sessions that survive this deletion keep their attachments.
    QSet<QString> survivingRefs;
    for (const SessionInfo &s : scan.sessions) {
        if (closure.contains(s.id)) continue;
        for (const QString &att : s.attachments) survivingRefs.insert(att);
    }
    QSet<QString> candidate;
    for (const QString &id : plan.closureIds)
        for (const QString &att : byId.value(id).attachments) candidate.insert(att);
    QSet<QString> orphanCandidates = candidate;
    for (const QString &surv : survivingRefs) orphanCandidates.remove(surv);

    if (plan.attachmentsSafe) {
        for (const QString &att : orphanCandidates) {
            AttachmentTarget target;
            target.id = att;
            for (const QString &p : objectFilesForAttachment(scan.home, att)) {
                if (QFileInfo::exists(p) && QFileInfo(p).isFile()) {
                    target.paths << p;
                    target.bytes += QFileInfo(p).size();
                }
            }
            // Keep targets without a local object too: their index records
            // still refer to a session that is going away.
            plan.attachments.append(target);
            if (!target.paths.isEmpty()) {
                plan.attachmentBytes += target.bytes;
                plan.orphanAttachmentCount += 1;
            }
        }
        std::sort(plan.attachments.begin(), plan.attachments.end(),
                  [](const AttachmentTarget &a, const AttachmentTarget &b) { return a.id < b.id; });
    }

    // Request-image cache variants keyed by attachmentId in files-v3.json.
    const QString filesIndexPath = scan.home + QStringLiteral("/llm-deepseek/files-v3.json");
    plan.filesIndexPresent = QFileInfo::exists(filesIndexPath);
    if (plan.attachmentsSafe && plan.filesIndexPresent) {
        QJsonDocument idxDoc;
        QString idxErr;
        if (readJsonFile(filesIndexPath, &idxDoc, &idxErr)) {
            const QJsonArray records = idxDoc.object().value(QStringLiteral("records")).toArray();
            QSet<QString> orphanVariants;
            QSet<QString> survivingVariants;
            for (const QJsonValue &rv : records) {
                const QJsonObject rec = rv.toObject();
                const QString aid = rec.value(QStringLiteral("attachmentId")).toString().section(QLatin1Char(':'), -1);
                const QString vid = rec.value(QStringLiteral("variantId")).toString().section(QLatin1Char(':'), -1);
                if (aid.isEmpty() || vid.isEmpty()) continue;
                if (orphanCandidates.contains(aid)) {
                    plan.recordCount += 1;
                    orphanVariants.insert(vid);
                } else {
                    survivingVariants.insert(vid);
                }
            }
            QSet<QString> cacheVariants = orphanVariants;
            for (const QString &v : survivingVariants) cacheVariants.remove(v);
            const QString cacheRoot = scan.home + QStringLiteral("/cache/attachments/request-images");
            for (const QString &vid : cacheVariants) {
                const QString p = cacheRoot + QLatin1Char('/') + vid.left(2) + QLatin1Char('/') + vid;
                if (QFileInfo::exists(p) && QFileInfo(p).isFile()) {
                    CacheTarget ct;
                    ct.path = p;
                    ct.variantId = vid;
                    ct.bytes = QFileInfo(p).size();
                    plan.cacheFiles.append(ct);
                    plan.cacheBytes += ct.bytes;
                }
            }
        } else {
            plan.warnings << QStringLiteral("无法解析图片缓存索引，将跳过缓存清理: %1").arg(idxErr);
        }
    }
    plan.ok = true;
    return plan;
}

DeleteResult DshStore::executePlan(const DeletePlan &plan)
{
    DeleteResult res;
    if (!plan.ok) {
        res.error = plan.error;
        return res;
    }

    auto errorLog = [&](const QString &msg) {
        res.errors << msg;
    };

    // DSH must not be running: it may rewrite workspace.json or hold logs.
    if (!plan.allowRunning && isDshRunning()) {
        res.error = QStringLiteral("DeepSeek Harness 正在运行，请先退出应用后重试。");
        errorLog(res.error);
        return res;
    }

    const QString home = QDir::cleanPath(plan.home);
    if (home.isEmpty() || home == QDir::rootPath() || home.size() < 4) {
        res.error = QStringLiteral("数据目录异常，已中止");
        return res;
    }

    const QString backupRoot = appDataDir() + QStringLiteral("/backups");
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString backupDir = backupRoot + QStringLiteral("/") + stamp;
    res.backupDir = backupDir;
    QDir().mkpath(backupDir);

    QFile logFile(backupDir + QStringLiteral("/delete.log"));
    logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    QTextStream logStream(&logFile);
    auto log = [&](const QString &msg) {
        logStream << QDateTime::currentDateTime().toString(Qt::ISODate) << QStringLiteral("  ") << msg << '\n';
        logStream.flush();
    };
    res.logPath = logFile.fileName();
    log(QStringLiteral("=== DSH Archive Manager 删除操作 ==="));
    log(QStringLiteral("home=%1 deep=%2 selected=%3 closure=%4")
            .arg(home, plan.deepClean ? QStringLiteral("true") : QStringLiteral("false"),
                 plan.selectedIds.join(QLatin1Char(',')), plan.closureIds.join(QLatin1Char(','))));
    for (const QString &w : plan.warnings) log(QStringLiteral("WARN ") + w);

    // --- 1) workspace.json backup + in-memory mutation.
    const QString wsPath = home + QStringLiteral("/storages/workspace.json");
    QJsonDocument wsDoc;
    QString wsErr;
    if (!readJsonFile(wsPath, &wsDoc, &wsErr)) {
        errorLog(QStringLiteral("无法读取 workspace.json，已中止: ") + wsErr);
        res.error = QStringLiteral("无法读取归档索引");
        log(QStringLiteral("FATAL ") + wsErr);
        return res;
    }
    QDir().mkpath(backupDir + QStringLiteral("/storages"));
    QFile::copy(wsPath, backupDir + QStringLiteral("/storages/workspace.json"));

    QJsonObject wsRoot = wsDoc.object();
    QSet<QString> closureSet;
    for (const QString &id : plan.closureIds) closureSet.insert(id);

    // A session whose directory could not be deleted stays registered so the
    // harness can still open it (deleting only its index entries would orphan
    // the conversation without making its data disappear).
    QSet<QString> removeSet = closureSet;
    QHash<QString, SessionInfo> closureById;
    for (const SessionInfo &s : plan.closureSessions) closureById.insert(s.id, s);

    // --- 2) Delete session directories first, so we know what really went away.
    QSet<QString> deletedIds;
    const QString sessionsRoot = QDir::cleanPath(home + QStringLiteral("/sessions"));
    for (const SessionInfo &s : plan.closureSessions) {
        if (s.missing || s.dirPath.isEmpty()) {
            deletedIds.insert(s.id); // nothing on disk; index cleanup only
            res.warnings << QStringLiteral("会话目录不存在，仅清理索引: %1").arg(shortId(s.id));
            log(QStringLiteral("MISSING session %1").arg(s.id));
            continue;
        }
        const QString canonicalDir = QDir::cleanPath(s.dirPath);
        if (!canonicalDir.startsWith(sessionsRoot + QLatin1Char('/')) ||
            !QFileInfo(canonicalDir).fileName().startsWith(QStringLiteral("session-"))) {
            errorLog(QStringLiteral("拒绝删除非会话目录: ") + canonicalDir);
            res.sessionsFailed += 1;
            removeSet.remove(s.id);
            continue;
        }
        QString err;
        if (removePath(canonicalDir, &err)) {
            res.sessionsDeleted += 1;
            res.sessionBytesFreed += s.dirBytes;
            deletedIds.insert(s.id);
            log(QStringLiteral("DEL session %1 (%2 bytes)").arg(s.id).arg(s.dirBytes));
        } else {
            res.sessionsFailed += 1;
            errorLog(QStringLiteral("删除失败 %1: %2").arg(s.id, err));
            log(QStringLiteral("FAIL session %1: %2").arg(s.id, err));
            removeSet.remove(s.id);
        }
    }

    // --- 1b) Update workspace.json in memory only for sessions actually deleted.
    QJsonObject wsGlobal = wsRoot.value(QStringLiteral("global")).toObject();
    QJsonArray newArchived, newPinned;
    int droppedArc = 0, droppedPin = 0;
    for (const QJsonValue &v : wsGlobal.value(QStringLiteral("archivedSessionIds")).toArray()) {
        if (v.isString() && removeSet.contains(v.toString())) { droppedArc += 1; continue; }
        newArchived.append(v);
    }
    for (const QJsonValue &v : wsGlobal.value(QStringLiteral("pinnedSessionIds")).toArray()) {
        if (v.isString() && removeSet.contains(v.toString())) { droppedPin += 1; continue; }
        newPinned.append(v);
    }
    wsGlobal.insert(QStringLiteral("archivedSessionIds"), newArchived);
    wsGlobal.insert(QStringLiteral("pinnedSessionIds"), newPinned);
    wsRoot.insert(QStringLiteral("global"), wsGlobal);

    QJsonObject tables = wsRoot.value(QStringLiteral("tables")).toObject();
    QJsonObject workspaces = tables.value(QStringLiteral("workspaces")).toObject();
    for (const QString &key : workspaces.keys()) {
        QJsonObject w = workspaces.value(key).toObject();
        const QJsonArray sids = w.value(QStringLiteral("sessionIds")).toArray();
        QJsonArray kept;
        for (const QJsonValue &v : sids) {
            if (v.isString() && removeSet.contains(v.toString())) continue;
            kept.append(v);
        }
        if (kept.size() != sids.size()) {
            w.insert(QStringLiteral("sessionIds"), kept);
            w.insert(QStringLiteral("updatedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
            workspaces.insert(key, w);
        }
    }
    tables.insert(QStringLiteral("workspaces"), workspaces);
    wsRoot.insert(QStringLiteral("tables"), tables);
    log(QStringLiteral("workspace.json: dropping archived=%1 pinned=%2").arg(droppedArc).arg(droppedPin));

    // --- 3) Delete projection caches for sessions whose data was deleted.
    const QString cacheDir = home + QStringLiteral("/storages/session_projcache/sessions");
    for (const QString &id : deletedIds) {
        const QString cacheFile = cacheDir + QLatin1Char('/') + id + QStringLiteral(".json");
        if (!QFileInfo::exists(cacheFile)) continue;
        // Do not back up the projection cache: it contains conversation text
        // (titles, turn outlines) and deep cleaning is meant to leave no copy.
        QString err;
        if (removePath(cacheFile, &err)) {
            res.projCacheDeleted += 1;
            log(QStringLiteral("DEL projcache %1").arg(id));
        } else {
            errorLog(QStringLiteral("删除投影缓存失败 %1: %2").arg(id, err));
        }
    }

    // --- 4) Deep clean: orphaned attachments and request-image cache.
    if (plan.deepClean) {
        if (!plan.attachmentsSafe) {
            res.warnings << QStringLiteral("存在未完整解码的会话，已跳过附件对象清理。");
            log(QStringLiteral("SKIP attachments/cache: unsafe (decode errors)"));
        } else if (res.sessionsFailed > 0) {
            // An attachment may belong to a session that still exists; do not
            // risk breaking it by pruning shared objects or their cache.
            res.warnings << QStringLiteral("有会话目录未能删除，已跳过附件对象与图片缓存清理。");
            log(QStringLiteral("SKIP attachments/cache: some sessions failed to delete"));
        } else {
            QSet<QString> removedAttachmentIds;
            for (const AttachmentTarget &att : plan.attachments) {
                bool anyFailed = false;
                for (const QString &p : att.paths) {
                    if (!QFileInfo::exists(p)) continue;
                    QString err;
                    if (!removePath(p, &err)) {
                        anyFailed = true;
                        errorLog(err);
                        log(QStringLiteral("FAIL attachment %1: %2").arg(att.id, err));
                    }
                    // Remove the human-friendly alias directory for file attachments.
                    if (p.contains(QStringLiteral("/file-objects/"))) {
                        const QString aliasDir = home + QStringLiteral("/attachments/v1/files/")
                                                 + att.id.left(2) + QLatin1Char('/') + att.id;
                        if (QFileInfo::exists(aliasDir)) {
                            QString aerr;
                            if (!removePath(aliasDir, &aerr)) {
                                anyFailed = true;
                                errorLog(aerr);
                            }
                        }
                    }
                }
                // Only drop the index records when every object holding the
                // bytes for this attachment is really gone; otherwise keep the
                // entry so the Files API mapping stays consistent.
                bool objectStillExists = false;
                for (const QString &p : att.paths)
                    if (QFileInfo::exists(p)) objectStillExists = true;
                if (!anyFailed && !objectStillExists) {
                    res.attachmentsDeleted += 1;
                    res.attachmentBytesFreed += att.bytes;
                    removedAttachmentIds.insert(att.id);
                    log(QStringLiteral("DEL attachment %1 (%2 bytes)").arg(att.id).arg(att.bytes));
                }
            }

            // Update the files-v3.json index.
            const QString filesIndexPath = home + QStringLiteral("/llm-deepseek/files-v3.json");
            if (plan.filesIndexPresent && QFileInfo::exists(filesIndexPath)) {
                QJsonDocument idxDoc;
                QString idxErr;
                if (readJsonFile(filesIndexPath, &idxDoc, &idxErr)) {
                    QDir().mkpath(backupDir + QStringLiteral("/llm-deepseek"));
                    QFile::copy(filesIndexPath, backupDir + QStringLiteral("/llm-deepseek/files-v3.json"));
                    QSet<QString> removedAttachments = removedAttachmentIds;
                    QJsonObject root = idxDoc.object();
                    const QJsonArray records = root.value(QStringLiteral("records")).toArray();
                    QJsonArray kept;
                    int removed = 0;
                    for (const QJsonValue &rv : records) {
                        const QJsonObject rec = rv.toObject();
                        const QString aid = rec.value(QStringLiteral("attachmentId")).toString().section(QLatin1Char(':'), -1);
                        if (removedAttachments.contains(aid)) { removed += 1; continue; }
                        kept.append(rec);
                    }
                    if (removed > 0) {
                        root.insert(QStringLiteral("records"), kept);
                        QString werr;
                        if (writeJsonFileAtomic(filesIndexPath, QJsonDocument(root), &werr)) {
                            res.filesIndexUpdated = true;
                            res.recordsRemoved = removed;
                            log(QStringLiteral("files-v3.json: removed %1 records").arg(removed));
                        } else {
                            errorLog(werr);
                            log(QStringLiteral("FAIL files-v3.json: ") + werr);
                        }
                    }
                } else {
                    res.warnings << QStringLiteral("缓存索引解析失败，未更新: ") + idxErr;
                }
            }

            for (const CacheTarget &ct : plan.cacheFiles) {
                if (!QFileInfo::exists(ct.path)) continue;
                QString err;
                if (removePath(ct.path, &err)) {
                    res.cacheDeleted += 1;
                    res.cacheBytesFreed += ct.bytes;
                    log(QStringLiteral("DEL cache %1 (%2 bytes)").arg(ct.variantId).arg(ct.bytes));
                } else {
                    errorLog(err);
                    log(QStringLiteral("FAIL cache %1: %2").arg(ct.variantId, err));
                }
            }
        }
    }

    // --- 5) Write back workspace.json last; restore backup on failure.
    {
        QString werr;
        if (writeJsonFileAtomic(wsPath, QJsonDocument(wsRoot), &werr)) {
            res.workspaceUpdated = true;
            log(QStringLiteral("workspace.json updated"));
        } else {
            QFile::remove(wsPath);
            QFile::copy(backupDir + QStringLiteral("/storages/workspace.json"), wsPath);
            errorLog(werr);
            log(QStringLiteral("FAIL workspace.json write, restored backup: ") + werr);
            res.warnings << QStringLiteral("归档索引写入失败，已回滚 workspace.json: ") + werr;
        }
    }

    // --- 6) Remove now-empty project containers under sessions/.
    {
        QDir dir(sessionsRoot);
        for (const QString &proj : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString projPath = dir.absoluteFilePath(proj);
            const QStringList left = QDir(projPath).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
            if (left.isEmpty()) {
                dir.rmdir(proj);
                continue;
            }
            bool allEmpty = true;
            for (const QString &e : left) {
                const QString p = projPath + QLatin1Char('/') + e;
                if (!QFileInfo(p).isDir() || !QDir(p).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty()) {
                    allEmpty = false;
                    break;
                }
            }
            if (allEmpty) {
                for (const QString &e : left) QDir(projPath + QLatin1Char('/') + e).removeRecursively();
                dir.rmdir(proj);
                log(QStringLiteral("DEL empty sessions project dir %1").arg(proj));
            }
        }
    }

    res.totalBytesFreed = res.sessionBytesFreed + res.attachmentBytesFreed + res.cacheBytesFreed;
    res.ok = res.errors.isEmpty();
    if (!res.ok) res.error = QStringLiteral("部分操作失败，请查看详细错误");
    log(QStringLiteral("=== DONE sessions=%1 failed=%2 attachments=%3 cache=%4 total=%5 ===")
            .arg(res.sessionsDeleted).arg(res.sessionsFailed)
            .arg(res.attachmentsDeleted).arg(res.cacheDeleted).arg(res.totalBytesFreed));
    logFile.close();
    return res;
}
