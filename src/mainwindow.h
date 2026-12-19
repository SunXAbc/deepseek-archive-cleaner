#pragma once

#include "dshstore.h"

#include <QAbstractButton>
#include <QMainWindow>
#include <QSet>
#include <QThread>

class QGridLayout;
class QVBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QProgressBar;
class QFrame;
class QStackedWidget;
class QTextEdit;

// iOS/macOS-style switch used for the "deep clean" option.
class SwitchButton : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal position READ position WRITE setPosition)
public:
    explicit SwitchButton(QWidget *parent = nullptr);
    QSize sizeHint() const override;
    qreal position() const { return m_pos; }
    void setPosition(qreal p) { m_pos = p; update(); }
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    class QPropertyAnimation *m_anim = nullptr;
    qreal m_pos = 0.0;
};

class ScanWorker : public QThread {
    Q_OBJECT
public:
    explicit ScanWorker(QString home, QObject *parent = nullptr) : QThread(parent), m_home(std::move(home)) {}
    ScanResult result;
protected:
    void run() override;
private:
    QString m_home;
};

class DeleteWorker : public QThread {
    Q_OBJECT
public:
    explicit DeleteWorker(DeletePlan plan, QObject *parent = nullptr)
        : QThread(parent), m_plan(std::move(plan)) {}
    DeleteResult result;
private:
    DeletePlan m_plan;
protected:
    void run() override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void onRefresh();
    void onCheckAll();
    void onUncheckAll();
    void onDelete();
    void onToggleDeepClean(bool checked);
    void onPickHome();
    void onOpenDataDir();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void onShowDetailsFor(const SessionInfo &s);
    void buildUi();
    QWidget *buildHeader();
    QWidget *buildStats();
    QWidget *buildToolbar();
    QWidget *buildFooter();
    void applyStyle();
    void applyScan(const ScanResult &scan);
    void rebuildList();
    void setBusy(bool busy);
    void showConfirmAndDelete();
    void showResultDialog(const DeleteResult &res, const DeletePlan &plan);
    QListWidgetItem *makeItem(const SessionInfo &s, QWidget *parent);
    void updateSummary();
    int selectedCount() const;
    QStringList selectedIds() const;
    static bool matchesFilter(const SessionInfo &s, const QString &filter);

    QString m_home;
    DshStore m_store;
    ScanResult m_scan;
    ScanWorker *m_scanWorker = nullptr;
    DeleteWorker *m_deleteWorker = nullptr;
    bool m_inspectorOk = false;

    QLabel *m_homeLabel = nullptr;
    QLabel *m_helperHint = nullptr;
    QLabel *m_nodeHint = nullptr;
    QLabel *m_statArchived = nullptr;
    QLabel *m_statArchivedSub = nullptr;
    QLabel *m_statSessions = nullptr;
    QLabel *m_statSessionsSub = nullptr;
    QLabel *m_statAttach = nullptr;
    QLabel *m_statAttachSub = nullptr;
    QLabel *m_statCache = nullptr;
    QLabel *m_statCacheSub = nullptr;
    QLineEdit *m_search = nullptr;
    QListWidget *m_list = nullptr;
    QStackedWidget *m_stack = nullptr;
    QLabel *m_emptyTitle = nullptr;
    QLabel *m_emptyHint = nullptr;
    SwitchButton *m_deepCheck = nullptr;
    QLabel *m_detailTitle = nullptr;
    QLabel *m_detailMeta = nullptr;
    QWidget *m_detailPanel = nullptr;
    QGridLayout *m_detailGrid = nullptr;
    QVBoxLayout *m_detailBottom = nullptr;
    QPushButton *m_btnRefresh = nullptr;
    QPushButton *m_btnAll = nullptr;
    QPushButton *m_btnNone = nullptr;
    QPushButton *m_btnDelete = nullptr;
    QPushButton *m_btnOpenDir = nullptr;
    QPushButton *m_btnPickHome = nullptr;
    QPushButton *m_btnDetails = nullptr;
    QLabel *m_selectionLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QProgressBar *m_busyBar = nullptr;
    QFrame *m_sideCard = nullptr;
    QString m_filter;
    QSet<QString> m_checked;
    QString m_detailSessionId;
    bool m_busy = false;
};
