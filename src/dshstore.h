#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

// Metadata for one DeepSeek Harness session directory.
struct SessionInfo {
    QString id;
    QString dirPath;
    QString logPath;
    QString cachePath;
    QString title;
    QString cwd;
    bool archived = false;
    bool missing = false;
    bool inWorkspace = false;
    qint64 createdAt = 0;
    qint64 lastActiveAt = 0;
    qint64 dirBytes = 0;
    int turns = 0;
    QStringList attachments; // 64-hex attachment ids
    QString parentId;
    int descendantCount = 0;
    qint64 descendantBytes = 0;
    QString error;
};

struct ScanResult {
    bool ok = false;
    QString error;
    QString home;
    QString nodePath;
    QString helperError;
    bool inspectorOk = false;
    QStringList archivedIds;
    QVector<SessionInfo> sessions;
    QHash<QString, QStringList> attachmentsBySession;
    QHash<QString, qint64> attachmentBytesById;
    QHash<QString, QString> parentBySession;
    // Every session id reported by the inspector, mapped to its error text
    // (empty string means the log was decoded and scanned completely).
    QHash<QString, QString> errorsBySession;

    // Summary numbers for the dashboard.
    int archivedCount = 0;
    qint64 archivedBytes = 0;
    int archivedCacheCount = 0;
    qint64 archivedCacheBytes = 0;
    int exclusiveAttachments = 0;
    qint64 exclusiveAttachmentBytes = 0;
    int exclusiveImageCacheCount = 0;
    qint64 exclusiveImageCacheBytes = 0;
    bool archivedSessionsDecodeClean = true;
};

struct AttachmentTarget {
    QString id;          // 64-hex attachment id
    QStringList paths;   // existing on-disk paths for this attachment
    qint64 bytes = 0;
};

struct CacheTarget {
    QString path;
    QString variantId;   // 64-hex request-image variant id (cache file stem)
    qint64 bytes = 0;
};

struct DeletePlan {
    bool ok = false;
    QString error;
    QString home;
    bool deepClean = false;
    bool attachmentsSafe = false;
    bool inspectorOk = false;
    bool allowRunning = false;
    QStringList selectedIds;
    QStringList closureIds;        // selected + descendants
    QStringList descendantOnlyIds;
    QVector<SessionInfo> closureSessions;
    qint64 selectedBytes = 0;
    qint64 descendantBytes = 0;
    qint64 sessionBytes = 0;
    QHash<QString, qint64> sessionBytesById;
    QVector<AttachmentTarget> attachments;
    qint64 attachmentBytes = 0;
    QVector<CacheTarget> cacheFiles;
    qint64 cacheBytes = 0;
    int recordCount = 0;
    int orphanAttachmentCount = 0;
    bool filesIndexPresent = false;
    QStringList warnings;
};

struct DeleteResult {
    bool ok = false;
    QString error;
    QStringList errors;
    QStringList warnings;
    int sessionsDeleted = 0;
    int sessionsFailed = 0;
    qint64 sessionBytesFreed = 0;
    int projCacheDeleted = 0;
    int attachmentsDeleted = 0;
    qint64 attachmentBytesFreed = 0;
    int cacheDeleted = 0;
    qint64 cacheBytesFreed = 0;
    int recordsRemoved = 0;
    bool workspaceUpdated = false;
    bool filesIndexUpdated = false;
    QString backupDir;
    QString logPath;
    qint64 totalBytesFreed = 0;
};

class DshStore {
public:
    DshStore() = default;
    explicit DshStore(QString home);

    QString home() const { return m_home; }

    static QString defaultHome();
    static QString findNodeExecutable(const QString &home);
    static QString helperScriptPath();
    static QString appDataDir();
    static bool isDshRunning();

    // Runs the bundled Node inspector (if possible) and builds the full scan.
    // Safe to call from a worker thread.
    ScanResult scanSync() const;

    static DeletePlan buildPlan(const ScanResult &scan,
                                const QStringList &selectedIds,
                                bool deepClean);
    // Performs the deletion. Safe to call from a worker thread.
    static DeleteResult executePlan(const DeletePlan &plan);

    static QString formatBytes(qint64 bytes);
    static QString shortId(const QString &id);
    static QString homeShorten(const QString &path, const QString &home);

private:
    QString m_home;
};
