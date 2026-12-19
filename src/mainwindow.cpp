#include "mainwindow.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QEasingCurve>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kTitleMaxWidth = 400;
constexpr int kRowHeight = 92;

QString fmtTime(qint64 ms)
{
    if (ms <= 0) return QStringLiteral("—");
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

void addShadow(QWidget *w, int blur = 30, int alpha = 22, int dy = 6)
{
    auto *effect = new QGraphicsDropShadowEffect(w);
    effect->setBlurRadius(blur);
    effect->setOffset(0, dy);
    effect->setColor(QColor(0, 0, 0, alpha));
    w->setGraphicsEffect(effect);
}

QIcon makeSearchIcon()
{
    QPixmap pm(36, 36);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0x8E, 0x8E, 0x93), 3.0, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(6, 6, 17, 17));
    p.drawLine(QPointF(21, 21), QPointF(29, 29));
    p.end();
    return QIcon(pm);
}

// SF Symbols-style glyphs drawn with QPainter.
enum class Glyph { Archive, List, Attach, Cache };

QPixmap makeGlyph(Glyph glyph, int box = 40, const QColor &fg = Qt::white)
{
    QPixmap pm(box * 2, box * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal u = box / 40.0; // design grid is 40x40
    p.scale(u, u);
    p.setPen(QPen(fg, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (glyph) {
    case Glyph::Archive: {
        // archive box: lid + body + handle
        p.drawRoundedRect(QRectF(6, 10, 28, 7), 2.5, 2.5);
        p.drawRoundedRect(QRectF(8, 17, 24, 15), 2.5, 2.5);
        p.drawLine(QPointF(16, 21.5), QPointF(24, 21.5));
        break;
    }
    case Glyph::List: {
        p.drawLine(QPointF(7, 12), QPointF(33, 12));
        p.drawLine(QPointF(7, 20), QPointF(33, 20));
        p.drawLine(QPointF(7, 28), QPointF(24, 28));
        break;
    }
    case Glyph::Attach: {
        p.drawRoundedRect(QRectF(8, 8, 24, 24), 4, 4);
        p.drawLine(QPointF(8, 18), QPointF(32, 18));
        p.drawLine(QPointF(18, 18), QPointF(18, 32));
        break;
    }
    case Glyph::Cache: {
        p.drawRoundedRect(QRectF(7, 7, 26, 26), 5, 5);
        p.drawLine(QPointF(7, 15), QPointF(33, 15));
        p.drawLine(QPointF(7, 25), QPointF(33, 25));
        break;
    }
    }
    p.end();
    return pm;
}

QString htmlEscape(const QString &s)
{
    return s.toHtmlEscaped();
}

// iOS-style circular check control.
class CheckCircle : public QAbstractButton {
public:
    explicit CheckCircle(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(24, 24);
        setAttribute(Qt::WA_Hover, true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        if (isChecked()) {
            p.setPen(Qt::NoPen);
            p.setBrush(isEnabled() ? QColor(0x00, 0x7A, 0xFF) : QColor(0xB0, 0xB0, 0xB5));
            p.drawEllipse(r);
            p.setPen(QPen(Qt::white, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(r.left() + r.width() * 0.26, r.top() + r.height() * 0.53);
            path.lineTo(r.left() + r.width() * 0.44, r.top() + r.height() * 0.70);
            path.lineTo(r.left() + r.width() * 0.76, r.top() + r.height() * 0.33);
            p.drawPath(path);
        } else {
            p.setPen(QPen(QColor(0x8E, 0x8E, 0x93, 150), 1.5));
            p.setBrush(QColor(0xFF, 0xFF, 0xFF));
            p.drawEllipse(r);
        }
    }
};

} // namespace

// ---------------------------------------------------------------------------
// SwitchButton
// ---------------------------------------------------------------------------

SwitchButton::SwitchButton(QWidget *parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(48, 28);
    m_anim = new QPropertyAnimation(this, "position", this);
    m_anim->setDuration(150);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_anim->stop();
        m_anim->setStartValue(m_pos);
        m_anim->setEndValue(on ? 1.0 : 0.0);
        m_anim->start();
    });
}

QSize SwitchButton::sizeHint() const
{
    return QSize(48, 28);
}

void SwitchButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    const qreal rad = r.height() / 2.0;
    const QColor off(0xE9, 0xE9, 0xEB);
    const QColor on(0x34, 0xC7, 0x59);
    QColor track;
    track.setRgbF(off.redF() + (on.redF() - off.redF()) * m_pos,
                  off.greenF() + (on.greenF() - off.greenF()) * m_pos,
                  off.blueF() + (on.blueF() - off.blueF()) * m_pos);
    if (!isEnabled()) track = QColor(0xE9, 0xE9, 0xEB);
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(r, rad, rad);

    const qreal knobR = r.height() / 2.0 - 2.5;
    const qreal cx = r.left() + rad + (r.width() - 2.0 * rad) * m_pos;
    const qreal cy = r.center().y();
    p.setBrush(QColor(0, 0, 0, 28));
    p.drawEllipse(QPointF(cx, cy + 1.0), knobR, knobR);
    p.setBrush(isEnabled() ? QColor(Qt::white) : QColor(0xFA, 0xFA, 0xFA));
    p.setPen(QPen(QColor(0, 0, 0, 20), 0.5));
    p.drawEllipse(QPointF(cx, cy), knobR, knobR);
}

// ---------------------------------------------------------------------------
// Workers
// ---------------------------------------------------------------------------

void ScanWorker::run()
{
    DshStore store(m_home);
    result = store.scanSync();
}

void DeleteWorker::run()
{
    result = DshStore::executePlan(m_plan);
}

// ---------------------------------------------------------------------------
// MainWindow
// ---------------------------------------------------------------------------

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("DeepSeek 归档对话管理器"));
    resize(1220, 800);
    setMinimumSize(1040, 700);

    QSettings settings;
    m_home = settings.value(QStringLiteral("home")).toString();
    if (m_home.isEmpty() || !QDir(m_home).exists()) m_home = DshStore::defaultHome();
    m_store = DshStore(m_home);

    buildUi();
    applyStyle();
    onRefresh();
}

MainWindow::~MainWindow()
{
    if (m_scanWorker) {
        m_scanWorker->wait(10000);
        delete m_scanWorker;
        m_scanWorker = nullptr;
    }
    if (m_deleteWorker) {
        m_deleteWorker->wait();
        delete m_deleteWorker;
        m_deleteWorker = nullptr;
    }
}

void MainWindow::buildUi()
{
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    setCentralWidget(root);

    auto *rootLay = new QVBoxLayout(root);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    auto *content = new QWidget(root);
    auto *contentLay = new QVBoxLayout(content);
    contentLay->setContentsMargins(24, 18, 24, 14);
    contentLay->setSpacing(16);

    contentLay->addWidget(buildHeader());
    contentLay->addWidget(buildStats());
    contentLay->addWidget(buildToolbar());

    // --- main area: list card + inspector card ---
    auto *mainRow = new QHBoxLayout;
    mainRow->setSpacing(16);
    mainRow->setContentsMargins(0, 0, 0, 0);

    auto *listCard = new QFrame(content);
    listCard->setObjectName(QStringLiteral("card"));
    addShadow(listCard, 34, 20, 8);
    auto *listLay = new QVBoxLayout(listCard);
    listLay->setContentsMargins(10, 10, 8, 10);
    listLay->setSpacing(0);

    m_stack = new QStackedWidget(listCard);
    m_list = new QListWidget(m_stack);
    m_list->setObjectName(QStringLiteral("sessionList"));
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setSpacing(2);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setUniformItemSizes(true);
    m_stack->addWidget(m_list);

    auto *empty = new QWidget(m_stack);
    auto *emptyLay = new QVBoxLayout(empty);
    emptyLay->setAlignment(Qt::AlignCenter);
    emptyLay->setSpacing(6);
    auto *emptyIcon = new QLabel(QStringLiteral("▤"), empty);
    emptyIcon->setAlignment(Qt::AlignCenter);
    emptyIcon->setFixedSize(72, 72);
    emptyIcon->setStyleSheet(QStringLiteral(
        "QLabel { color: #AEAEB2; font-size: 34px; background: #F2F2F7;"
        " border-radius: 18px; }"));
    m_emptyTitle = new QLabel(QStringLiteral("没有归档的对话"), empty);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    m_emptyTitle->setStyleSheet(QStringLiteral(
        "font-size:17px; font-weight:600; color:#1D1D1F; margin-top:6px;"));
    m_emptyHint = new QLabel(QStringLiteral("在 DeepSeek Harness 中归档对话后，会显示在这里"), empty);
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setWordWrap(true);
    m_emptyHint->setStyleSheet(QStringLiteral("font-size:13px; color:#86868B;"));
    emptyLay->addWidget(emptyIcon, 0, Qt::AlignHCenter);
    emptyLay->addWidget(m_emptyTitle);
    emptyLay->addWidget(m_emptyHint);
    m_stack->addWidget(empty);

    listLay->addWidget(m_stack);
    mainRow->addWidget(listCard, 1);

    // --- inspector ---
    m_sideCard = new QFrame(content);
    m_sideCard->setObjectName(QStringLiteral("card"));
    m_sideCard->setFixedWidth(320);
    addShadow(m_sideCard, 34, 20, 8);
    auto *sideLay = new QVBoxLayout(m_sideCard);
    sideLay->setContentsMargins(20, 18, 20, 16);
    sideLay->setSpacing(6);

    auto *sideHeadRow = new QHBoxLayout;
    auto *sideHead = new QLabel(QStringLiteral("详情"), m_sideCard);
    sideHead->setObjectName(QStringLiteral("sideHeading"));
    sideHeadRow->addWidget(sideHead);
    sideHeadRow->addStretch(1);
    sideLay->addLayout(sideHeadRow);

    m_detailTitle = new QLabel(QStringLiteral("未选择对话"), m_sideCard);
    m_detailTitle->setObjectName(QStringLiteral("detailTitle"));
    m_detailTitle->setWordWrap(true);
    m_detailMeta = new QLabel(QStringLiteral("点击左侧任意一行，查看该对话的数据占用与存储位置。"),
                              m_sideCard);
    m_detailMeta->setObjectName(QStringLiteral("detailMeta"));
    m_detailMeta->setWordWrap(true);
    m_detailMeta->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailPanel = new QWidget(m_sideCard);
    m_detailPanel->setObjectName(QStringLiteral("detailPanel"));
    m_detailGrid = new QGridLayout(m_detailPanel);
    m_detailGrid->setContentsMargins(0, 0, 0, 0);
    m_detailGrid->setHorizontalSpacing(14);
    m_detailGrid->setVerticalSpacing(8);
    m_detailGrid->setColumnStretch(1, 1);
    m_detailBottom = new QVBoxLayout;
    m_detailBottom->setContentsMargins(0, 0, 0, 0);
    m_detailBottom->setSpacing(8);
    m_detailGrid->addLayout(m_detailBottom, 0, 0, 1, 2);

    sideLay->addWidget(m_detailTitle);
    sideLay->addWidget(m_detailMeta);
    sideLay->addSpacing(8);
    sideLay->addWidget(m_detailPanel, 1);

    m_btnDetails = new QPushButton(QStringLiteral("在访达中显示数据目录"), m_sideCard);
    m_btnDetails->setObjectName(QStringLiteral("pillBtn"));
    m_btnDetails->setCursor(Qt::PointingHandCursor);
    connect(m_btnDetails, &QPushButton::clicked, this, &MainWindow::onOpenDataDir);
    sideLay->addWidget(m_btnDetails);

    mainRow->addWidget(m_sideCard, 0);
    contentLay->addLayout(mainRow, 1);

    contentLay->addWidget(buildFooter());

    // --- status strip ---
    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(4, 0, 4, 0);
    statusRow->setSpacing(10);
    m_statusLabel = new QLabel(QStringLiteral("就绪"), content);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_nodeHint = new QLabel(QString(), content);
    m_nodeHint->setObjectName(QStringLiteral("nodeHint"));
    m_nodeHint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_busyBar = new QProgressBar(content);
    m_busyBar->setObjectName(QStringLiteral("busyBar"));
    m_busyBar->setRange(0, 0);
    m_busyBar->setFixedSize(96, 5);
    m_busyBar->setTextVisible(false);
    m_busyBar->hide();
    statusRow->addWidget(m_statusLabel);
    statusRow->addWidget(m_busyBar);
    statusRow->addStretch(1);
    statusRow->addWidget(m_nodeHint);
    contentLay->addLayout(statusRow);

    rootLay->addWidget(content, 1);
}

QWidget *MainWindow::buildHeader()
{
    auto *header = new QWidget(this);
    auto *lay = new QHBoxLayout(header);
    lay->setContentsMargins(0, 2, 0, 0);
    lay->setSpacing(14);

    auto *icon = new QLabel(header);
    icon->setFixedSize(52, 52);
    const QString icoPath = QCoreApplication::applicationDirPath() + QStringLiteral("/app.ico");
    QIcon appIcon(icoPath);
    if (!appIcon.isNull()) {
        icon->setPixmap(appIcon.pixmap(52, 52));
        icon->setAlignment(Qt::AlignCenter);
    } else {
        icon->setText(QStringLiteral("▤"));
        icon->setAlignment(Qt::AlignCenter);
        icon->setStyleSheet(QStringLiteral(
            "QLabel { background: #007AFF; color: white; border-radius: 13px; font-size: 24px; }"));
    }
    lay->addWidget(icon, 0, Qt::AlignVCenter);

    auto *titles = new QVBoxLayout;
    titles->setSpacing(1);
    auto *title = new QLabel(QStringLiteral("归档对话"), header);
    title->setObjectName(QStringLiteral("pageTitle"));
    auto *sub = new QLabel(QStringLiteral("DeepSeek Harness · 管理已归档的对话数据"), header);
    sub->setObjectName(QStringLiteral("pageSub"));
    titles->addWidget(title);
    titles->addWidget(sub);
    lay->addLayout(titles, 1);

    // path pill
    auto *pill = new QFrame(header);
    pill->setObjectName(QStringLiteral("pathPill"));
    auto *pillLay = new QHBoxLayout(pill);
    pillLay->setContentsMargins(12, 6, 12, 6);
    pillLay->setSpacing(6);
    auto *dot = new QLabel(QStringLiteral("●"), pill);
    dot->setStyleSheet(QStringLiteral("color:#34C759; font-size:9px;"));
    m_homeLabel = new QLabel(pill);
    m_homeLabel->setObjectName(QStringLiteral("homeLabel"));
    m_homeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pillLay->addWidget(dot, 0, Qt::AlignVCenter);
    pillLay->addWidget(m_homeLabel, 0, Qt::AlignVCenter);
    lay->addWidget(pill, 0, Qt::AlignVCenter);

    m_btnPickHome = new QPushButton(QStringLiteral("更改数据目录"), header);
    m_btnPickHome->setObjectName(QStringLiteral("toolbarBtn"));
    m_btnPickHome->setCursor(Qt::PointingHandCursor);
    m_btnPickHome->setToolTip(QStringLiteral("切换 DeepSeek Harness 数据目录（通常为 ~/.dsh）"));
    connect(m_btnPickHome, &QPushButton::clicked, this, &MainWindow::onPickHome);
    lay->addWidget(m_btnPickHome, 0, Qt::AlignVCenter);

    m_btnOpenDir = new QPushButton(QStringLiteral("在访达中显示"), header);
    m_btnOpenDir->setObjectName(QStringLiteral("toolbarBtn"));
    m_btnOpenDir->setCursor(Qt::PointingHandCursor);
    connect(m_btnOpenDir, &QPushButton::clicked, this, &MainWindow::onOpenDataDir);
    lay->addWidget(m_btnOpenDir, 0, Qt::AlignVCenter);

    return header;
}

QWidget *MainWindow::buildStats()
{
    auto *row = new QWidget(this);
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(14);

    auto makeCard = [&](const QString &tint, Glyph glyph, const QString &title,
                        QLabel **valueOut, QLabel **subOut) {
        auto *card = new QFrame(row);
        card->setObjectName(QStringLiteral("statCard"));
        addShadow(card, 30, 18, 6);
        auto *cl = new QHBoxLayout(card);
        cl->setContentsMargins(16, 14, 16, 14);
        cl->setSpacing(12);
        const QStringList parts = tint.split(QLatin1Char(';'));
        auto *badge = new QLabel(card);
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(40, 40);
        badge->setPixmap(makeGlyph(glyph, 40, QColor(parts.value(1))));
        badge->setStyleSheet(QStringLiteral(
            "QLabel { background-color: %1; border-radius: 11px; }").arg(parts.value(0)));
        cl->addWidget(badge, 0, Qt::AlignVCenter);
        auto *col = new QVBoxLayout;
        col->setContentsMargins(0, 0, 0, 0);
        col->setSpacing(1);
        auto *t = new QLabel(title, card);
        t->setObjectName(QStringLiteral("statTitle"));
        auto *v = new QLabel(QStringLiteral("—"), card);
        v->setObjectName(QStringLiteral("statValue"));
        auto *s = new QLabel(QString(), card);
        s->setObjectName(QStringLiteral("statSub"));
        s->setTextInteractionFlags(Qt::TextSelectableByMouse);
        col->addWidget(t);
        col->addWidget(v);
        col->addWidget(s);
        cl->addLayout(col, 1);
        if (valueOut) *valueOut = v;
        if (subOut) *subOut = s;
        return card;
    };

    lay->addWidget(makeCard(QStringLiteral("#E8F1FF;#007AFF"), Glyph::Archive,
                            QStringLiteral("归档对话"), &m_statArchived, &m_statArchivedSub), 1);
    lay->addWidget(makeCard(QStringLiteral("#EAF7F0;#2FA36B"), Glyph::List,
                            QStringLiteral("全部对话"), &m_statSessions, &m_statSessionsSub), 1);
    lay->addWidget(makeCard(QStringLiteral("#FFF4E5;#E8920C"), Glyph::Attach,
                            QStringLiteral("独占附件"), &m_statAttach, &m_statAttachSub), 1);
    lay->addWidget(makeCard(QStringLiteral("#EFEBFF;#5E5CE6"), Glyph::Cache,
                            QStringLiteral("图片缓存"), &m_statCache, &m_statCacheSub), 1);
    return row;
}

QWidget *MainWindow::buildToolbar()
{
    auto *bar = new QWidget(this);
    auto *lay = new QHBoxLayout(bar);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    m_search = new QLineEdit(bar);
    m_search->setObjectName(QStringLiteral("search"));
    m_search->setPlaceholderText(QStringLiteral("搜索"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(makeSearchIcon(), QLineEdit::LeadingPosition);
    m_search->setMinimumWidth(280);
    m_search->setMaximumWidth(380);
    m_search->setFixedHeight(34);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_filter = text.trimmed();
        rebuildList();
    });
    lay->addWidget(m_search);

    lay->addStretch(1);

    m_selectionLabel = new QLabel(QStringLiteral("已选 0 个"), bar);
    m_selectionLabel->setObjectName(QStringLiteral("selectionLabel"));
    lay->addWidget(m_selectionLabel);

    m_btnAll = new QPushButton(QStringLiteral("全选"), bar);
    m_btnAll->setObjectName(QStringLiteral("softBtn"));
    m_btnAll->setCursor(Qt::PointingHandCursor);
    connect(m_btnAll, &QPushButton::clicked, this, &MainWindow::onCheckAll);
    lay->addWidget(m_btnAll);

    m_btnNone = new QPushButton(QStringLiteral("取消全选"), bar);
    m_btnNone->setObjectName(QStringLiteral("softBtn"));
    m_btnNone->setCursor(Qt::PointingHandCursor);
    connect(m_btnNone, &QPushButton::clicked, this, &MainWindow::onUncheckAll);
    lay->addWidget(m_btnNone);

    m_btnRefresh = new QPushButton(QStringLiteral("刷新"), bar);
    m_btnRefresh->setObjectName(QStringLiteral("softBtn"));
    m_btnRefresh->setCursor(Qt::PointingHandCursor);
    connect(m_btnRefresh, &QPushButton::clicked, this, &MainWindow::onRefresh);
    lay->addWidget(m_btnRefresh);

    return bar;
}

QWidget *MainWindow::buildFooter()
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("card"));
    addShadow(card, 34, 20, 8);
    auto *lay = new QHBoxLayout(card);
    lay->setContentsMargins(18, 12, 14, 12);
    lay->setSpacing(12);

    m_deepCheck = new SwitchButton(card);
    m_deepCheck->setChecked(true);
    connect(m_deepCheck, &QAbstractButton::toggled, this, &MainWindow::onToggleDeepClean);
    lay->addWidget(m_deepCheck, 0, Qt::AlignVCenter);

    auto *textCol = new QVBoxLayout;
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(1);
    auto *t = new QLabel(QStringLiteral("深度清理"), card);
    t->setObjectName(QStringLiteral("deepTitle"));
    m_helperHint = new QLabel(card);
    m_helperHint->setObjectName(QStringLiteral("helperHint"));
    m_helperHint->setWordWrap(true);
    m_helperHint->setText(QStringLiteral(
        "同时删除不再被其他对话引用的附件对象与图片缓存；归档引用、工作区归属、投影缓存与会话目录一并移除。"));
    textCol->addWidget(t);
    textCol->addWidget(m_helperHint);
    lay->addLayout(textCol, 1);

    m_btnDelete = new QPushButton(QStringLiteral("删除所选…"), card);
    m_btnDelete->setObjectName(QStringLiteral("btnDelete"));
    m_btnDelete->setCursor(Qt::PointingHandCursor);
    m_btnDelete->setFixedHeight(36);
    m_btnDelete->setMinimumWidth(132);
    m_btnDelete->setEnabled(false);
    connect(m_btnDelete, &QPushButton::clicked, this, &MainWindow::onDelete);
    lay->addWidget(m_btnDelete, 0, Qt::AlignVCenter);

    return card;
}

void MainWindow::applyStyle()
{
    setStyleSheet(QStringLiteral(R"QSS(
        QWidget#root { background: #F5F5F7; }
        QMainWindow { background: #F5F5F7; }
        QWidget { color: #1D1D1F; }

        QLabel#pageTitle { color: #1D1D1F; font-size: 26px; font-weight: 700; }
        QLabel#pageSub   { color: #86868B; font-size: 13px; }

        QFrame#pathPill {
            background: rgba(0,0,0,0.045); border: none; border-radius: 15px;
        }
        QLabel#homeLabel { color: #3A3A3C; font-size: 12px; }

        QPushButton#toolbarBtn {
            background: rgba(0,0,0,0.045); color: #1D1D1F; border: none;
            border-radius: 9px; padding: 7px 14px; font-size: 13px;
        }
        QPushButton#toolbarBtn:hover { background: rgba(0,0,0,0.08); }
        QPushButton#toolbarBtn:pressed { background: rgba(0,0,0,0.12); }
        QPushButton#toolbarBtn:disabled { color: #AEAEB2; }

        QFrame#card, QFrame#statCard {
            background: #FFFFFF;
            border: 1px solid rgba(0,0,0,0.06);
            border-radius: 18px;
        }

        QLabel#statTitle { color: #86868B; font-size: 12px; }
        QLabel#statValue { color: #1D1D1F; font-size: 26px; font-weight: 700; }
        QLabel#statSub   { color: #86868B; font-size: 11px; }

        QLineEdit#search {
            background: rgba(0,0,0,0.05); border: 1px solid transparent; border-radius: 9px;
            padding: 5px 10px; font-size: 13px; color: #1D1D1F;
            selection-background-color: #007AFF; selection-color: #FFFFFF;
        }
        QLineEdit#search:focus { background: #FFFFFF; border: 1px solid #007AFF; }

        QLabel#selectionLabel { color: #007AFF; font-size: 12px; font-weight: 600; }

        QPushButton#softBtn {
            background: rgba(0,0,0,0.045); border: none; border-radius: 9px;
            padding: 7px 14px; color: #1D1D1F; font-size: 13px;
        }
        QPushButton#softBtn:hover { background: rgba(0,0,0,0.08); }
        QPushButton#softBtn:pressed { background: rgba(0,0,0,0.12); }
        QPushButton#softBtn:disabled { color: #AEAEB2; background: rgba(0,0,0,0.025); }

        QPushButton#pillBtn {
            background: transparent; border: none; border-radius: 9px;
            padding: 8px; color: #007AFF; font-size: 13px;
        }
        QPushButton#pillBtn:hover { background: rgba(0,122,255,0.08); }

        QListWidget#sessionList { background: transparent; border: none; outline: 0; }
        QListWidget#sessionList::item { background: transparent; border: none; }

        QFrame#row {
            background: transparent; border: none; border-radius: 12px;
        }
        QFrame#row:hover { background: rgba(0,0,0,0.035); }
        QFrame#row[selected="true"] { background: rgba(0,122,255,0.09); }

        QLabel#rowTitle { color: #1D1D1F; font-size: 15px; font-weight: 600; }
        QLabel#rowMeta  { color: #86868B; font-size: 12px; }
        QLabel#rowPath  { color: #AEAEB2; font-size: 11px; }
        QLabel#rowSize  { color: #1D1D1F; font-size: 14px; font-weight: 600; }
        QLabel#rowSizeSub { color: #AEAEB2; font-size: 11px; }
        QLabel#chipArchived {
            color: #007AFF; background: #E8F1FF; border-radius: 7px;
            padding: 2px 7px; font-size: 11px; font-weight: 600;
        }
        QLabel#chipWarn {
            color: #B25000; background: #FFF1E0; border-radius: 7px;
            padding: 2px 7px; font-size: 11px;
        }

        QLabel#sideHeading { color: #86868B; font-size: 12px; font-weight: 600; }
        QLabel#detailTitle { color: #1D1D1F; font-size: 16px; font-weight: 600; }
        QLabel#detailMeta  { color: #86868B; font-size: 12px; }
        QWidget#detailPanel { background: transparent; }
        QLabel#detailKey  { color: #86868B; font-size: 12px; }
        QLabel#detailValue { color: #1D1D1F; font-size: 12px; }
        QLabel#detailPath { color: #86868B; font-size: 11px; }

        QLabel#deepTitle { color: #1D1D1F; font-size: 13px; font-weight: 600; }
        QLabel#helperHint { color: #86868B; font-size: 11px; }

        QPushButton#btnDelete {
            background: #FF3B30; color: #FFFFFF; border: none;
            border-radius: 10px; padding: 8px 22px; font-size: 13px; font-weight: 700;
        }
        QPushButton#btnDelete:hover { background: #E6342A; }
        QPushButton#btnDelete:pressed { background: #CC2E25; }
        QPushButton#btnDelete:disabled { background: rgba(255,59,48,0.35); color: #FFFFFF; }

        QLabel#statusLabel { color: #86868B; font-size: 11px; }
        QLabel#nodeHint { color: #AEAEB2; font-size: 11px; }
        QProgressBar#busyBar { background: #E5E5EA; border: none; border-radius: 2px; }
        QProgressBar#busyBar::chunk { background: #007AFF; border-radius: 2px; }

        QScrollBar:vertical { width: 7px; background: transparent; margin: 2px; }
        QScrollBar::handle:vertical {
            background: rgba(60,60,67,0.25); border-radius: 3px; min-height: 30px;
        }
        QScrollBar::handle:vertical:hover { background: rgba(60,60,67,0.4); }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QScrollBar:horizontal { height: 0px; }
    )QSS"));
}

void MainWindow::setBusy(bool busy)
{
    m_busy = busy;
    m_busyBar->setVisible(busy);
    m_btnRefresh->setEnabled(!busy);
    m_btnPickHome->setEnabled(!busy);
    m_btnAll->setEnabled(!busy);
    m_btnNone->setEnabled(!busy);
    m_search->setEnabled(!busy);
    m_deepCheck->setEnabled(!busy && m_scan.inspectorOk);
    m_btnDelete->setEnabled(!busy && selectedCount() > 0);
    if (m_list) m_list->setEnabled(!busy);
}

void MainWindow::onRefresh()
{
    if (m_busy || m_scanWorker) return;
    m_homeLabel->setText(DshStore::homeShorten(m_home, m_home));
    m_homeLabel->setToolTip(m_home);
    m_statusLabel->setText(QStringLiteral("正在扫描归档对话…"));
    m_scanWorker = new ScanWorker(m_home, this);
    connect(m_scanWorker, &QThread::finished, this, [this]() {
        ScanWorker *w = m_scanWorker;
        m_scanWorker = nullptr;
        m_scan = w->result;
        w->deleteLater();
        m_inspectorOk = m_scan.inspectorOk;
        setBusy(false);
        applyScan(m_scan);
    });
    setBusy(true);
    m_scanWorker->start();
}

bool MainWindow::matchesFilter(const SessionInfo &s, const QString &filter)
{
    if (filter.isEmpty()) return true;
    const QString hay = s.title + QLatin1Char(' ') + s.id + QLatin1Char(' ') + s.cwd
                        + QLatin1Char(' ') + s.dirPath;
    return hay.contains(filter, Qt::CaseInsensitive);
}

void MainWindow::applyScan(const ScanResult &scan)
{
    m_scan = scan;
    m_inspectorOk = scan.inspectorOk;

    if (!scan.ok) {
        m_statusLabel->setText(QStringLiteral("扫描失败：") + scan.error);
        m_emptyTitle->setText(QStringLiteral("无法读取数据目录"));
        m_emptyHint->setText(scan.error);
        m_list->clear();
        m_stack->setCurrentIndex(1);
        m_btnDelete->setEnabled(false);
        m_nodeHint->clear();
        return;
    }

    // Drop checked ids that no longer exist or are no longer archived.
    QSet<QString> archivedIds;
    for (const SessionInfo &s : scan.sessions)
        if (s.archived) archivedIds.insert(s.id);
    for (auto it = m_checked.begin(); it != m_checked.end();) {
        if (!archivedIds.contains(*it)) it = m_checked.erase(it);
        else ++it;
    }

    // Clear the inspector if the conversation it described is gone.
    if (!m_detailSessionId.isEmpty() && !archivedIds.contains(m_detailSessionId)) {
        m_detailSessionId.clear();
        m_detailTitle->setText(QStringLiteral("未选择对话"));
        m_detailMeta->setText(QStringLiteral("点击左侧任意一行，查看该对话的数据占用与存储位置。"));
        while (QLayoutItem *item = m_detailBottom->takeAt(0)) {
            if (QWidget *w = item->widget()) w->deleteLater();
            delete item;
        }
    }
    if (m_detailSessionId.isEmpty()) {
        m_detailTitle->setText(QStringLiteral("未选择对话"));
        m_detailMeta->setText(QStringLiteral("点击左侧任意一行，查看该对话的数据占用与存储位置。"));
    } else {
        // Re-populate the inspector from fresh scan data (size may have changed).
        for (const SessionInfo &s : scan.sessions) {
            if (s.id == m_detailSessionId) { onShowDetailsFor(s); break; }
        }
    }

    m_statArchived->setText(QStringLiteral("%1 个").arg(scan.archivedCount));
    m_statArchivedSub->setText(QStringLiteral("日志 %1 · 缓存 %2")
                                   .arg(DshStore::formatBytes(scan.archivedBytes),
                                        DshStore::formatBytes(scan.archivedCacheBytes)));

    const int total = scan.sessions.size();
    const int unarchived = total - scan.archivedCount;
    m_statSessions->setText(QStringLiteral("%1 个").arg(total));
    m_statSessionsSub->setText(QStringLiteral("未归档 %1 个").arg(unarchived));

    if (m_inspectorOk) {
        m_statAttach->setText(QStringLiteral("%1 个").arg(scan.exclusiveAttachments));
        m_statAttachSub->setText(QStringLiteral("%1 · 仅归档引用")
                                     .arg(DshStore::formatBytes(scan.exclusiveAttachmentBytes)));
        m_statCache->setText(QStringLiteral("%1 个").arg(scan.exclusiveImageCacheCount));
        m_statCacheSub->setText(QStringLiteral("%1 · 可安全释放")
                                    .arg(DshStore::formatBytes(scan.exclusiveImageCacheBytes)));
    } else {
        m_statAttach->setText(QStringLiteral("—"));
        m_statAttachSub->setText(QStringLiteral("需要 Node.js 解析日志"));
        m_statCache->setText(QStringLiteral("—"));
        m_statCacheSub->setText(QStringLiteral("需要 Node.js 解析附件引用"));
    }

    m_deepCheck->setEnabled(!m_busy && m_inspectorOk);
    if (!m_inspectorOk) {
        m_deepCheck->setToolTip(QStringLiteral("深度清理需要 Node.js 来解析压缩日志中的附件引用。"));
        m_nodeHint->setText(QStringLiteral("● 未找到可用的 Node.js，标题与附件信息不可用"));
        m_nodeHint->setStyleSheet(QStringLiteral("color:#D97706; font-size:11px;"));
        m_nodeHint->setToolTip(scan.helperError);
    } else {
        m_deepCheck->setToolTip(QString());
        m_nodeHint->setText(QStringLiteral("● 扫描引擎正常"));
        m_nodeHint->setStyleSheet(QStringLiteral("color:#34C759; font-size:11px;"));
        m_nodeHint->setToolTip(QStringLiteral("Node.js 会话日志解码与附件引用扫描已完成"));
    }

    updateSummary();
    rebuildList();
}

QListWidgetItem *MainWindow::makeItem(const SessionInfo &s, QWidget *parent)
{
    auto *item = new QListWidgetItem(m_list);
    item->setData(Qt::UserRole, s.id);
    item->setSizeHint(QSize(0, kRowHeight));

    auto *row = new QFrame(parent);
    row->setObjectName(QStringLiteral("row"));
    row->setProperty("sessionId", s.id);
    row->setProperty("selected", m_checked.contains(s.id));
    row->setCursor(Qt::PointingHandCursor);
    row->installEventFilter(this);
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(14, 10, 16, 10);
    lay->setSpacing(12);

    auto *check = new CheckCircle(row);
    check->setChecked(m_checked.contains(s.id));
    check->setToolTip(QStringLiteral("勾选以删除此归档对话"));
    lay->addWidget(check, 0, Qt::AlignVCenter);

    auto *col = new QVBoxLayout;
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(3);

    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(7);
    auto *title = new QLabel(row);
    title->setObjectName(QStringLiteral("rowTitle"));
    title->setTextFormat(Qt::PlainText);
    const QString elided = title->fontMetrics().elidedText(s.title, Qt::ElideRight, kTitleMaxWidth);
    title->setText(elided);
    title->setToolTip(s.title);
    titleRow->addWidget(title, 0, Qt::AlignVCenter);

    if (s.descendantCount > 0) {
        auto *chip = new QLabel(QStringLiteral("含 %1 个子会话").arg(s.descendantCount), row);
        chip->setObjectName(QStringLiteral("chipWarn"));
        chip->setToolTip(QStringLiteral("删除时会一并删除由该对话派生的子会话"));
        titleRow->addWidget(chip, 0, Qt::AlignVCenter);
    }
    if (!s.error.isEmpty()) {
        auto *chip = new QLabel(QStringLiteral("日志未完整解码"), row);
        chip->setObjectName(QStringLiteral("chipWarn"));
        chip->setToolTip(s.error);
        titleRow->addWidget(chip, 0, Qt::AlignVCenter);
    }
    titleRow->addStretch(1);
    col->addLayout(titleRow);

    const QString metaText = QStringLiteral("%1  ·  %2 个附件  ·  %3  ·  最近活动 %4")
                                 .arg(s.id,
                                      QString::number(s.attachments.size()),
                                      s.turns > 0 ? QStringLiteral("%1 轮对话").arg(s.turns)
                                                  : QStringLiteral("轮数未知"),
                                      fmtTime(s.lastActiveAt));
    auto *meta = new QLabel(metaText, row);
    meta->setObjectName(QStringLiteral("rowMeta"));
    meta->setTextFormat(Qt::PlainText);
    col->addWidget(meta);

    auto *path = new QLabel(DshStore::homeShorten(s.cwd.isEmpty() ? s.dirPath : s.cwd, m_home), row);
    path->setObjectName(QStringLiteral("rowPath"));
    path->setTextFormat(Qt::PlainText);
    col->addWidget(path);

    lay->addLayout(col, 1);

    auto *sizeCol = new QVBoxLayout;
    sizeCol->setContentsMargins(0, 0, 0, 0);
    sizeCol->setSpacing(2);
    auto *size = new QLabel(DshStore::formatBytes(s.dirBytes), row);
    size->setObjectName(QStringLiteral("rowSize"));
    size->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *sizeSub = new QLabel(s.missing ? QStringLiteral("目录缺失") : QStringLiteral("会话数据"),
                               row);
    sizeSub->setObjectName(QStringLiteral("rowSizeSub"));
    sizeSub->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sizeCol->addWidget(size);
    sizeCol->addWidget(sizeSub);
    lay->addLayout(sizeCol, 0);

    // Labels and layout widgets must not swallow clicks: let them pass through
    // to the row frame so clicking anywhere on the row opens the side details.
    const QList<QWidget *> children = row->findChildren<QWidget *>();
    for (QWidget *child : children)
        if (child != check)
            child->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    QObject::connect(check, &QAbstractButton::toggled, this, [this, row, id = s.id](bool on) {
        if (on) m_checked.insert(id);
        else m_checked.remove(id);
        row->setProperty("selected", on);
        row->style()->unpolish(row);
        row->style()->polish(row);
        row->update();
        updateSummary();
    });

    return item;
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *row = qobject_cast<QFrame *>(obj);
        if (row && row->objectName() == QLatin1String("row")) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QString id = row->property("sessionId").toString();
                for (const SessionInfo &s : m_scan.sessions) {
                    if (s.id == id) { onShowDetailsFor(s); break; }
                }
            }
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

void MainWindow::rebuildList()
{
    m_list->clear();
    int visible = 0;
    for (const SessionInfo &s : m_scan.sessions) {
        if (!s.archived) continue;
        if (!matchesFilter(s, m_filter)) continue;
        auto *row = new QFrame();
        QListWidgetItem *item = makeItem(s, row);
        m_list->setItemWidget(item, row);
        visible += 1;
    }
    if (visible == 0) {
        m_emptyTitle->setText(m_scan.sessions.isEmpty() ? QStringLiteral("没有归档的对话")
                                                        : QStringLiteral("没有匹配的归档对话"));
        m_emptyHint->setText(m_filter.isEmpty()
                                 ? QStringLiteral("在 DeepSeek Harness 中归档对话后，会显示在这里")
                                 : QStringLiteral("换个关键词试试"));
        m_stack->setCurrentIndex(1);
    } else {
        m_stack->setCurrentIndex(0);
    }
    updateSummary();
}

int MainWindow::selectedCount() const
{
    return m_checked.size();
}

QStringList MainWindow::selectedIds() const
{
    QStringList ids;
    for (const SessionInfo &s : m_scan.sessions)
        if (s.archived && m_checked.contains(s.id)) ids << s.id;
    return ids;
}

void MainWindow::updateSummary()
{
    const int n = selectedCount();
    m_selectionLabel->setText(n > 0 ? QStringLiteral("已选 %1 个").arg(n) : QStringLiteral("未选择"));
    if (!m_busy) m_btnDelete->setEnabled(n > 0);
    if (m_scan.ok)
        m_statusLabel->setText(QStringLiteral("共 %1 个对话，其中归档 %2 个。已选 %3 个。")
                                   .arg(m_scan.sessions.size())
                                   .arg(m_scan.archivedCount)
                                   .arg(n));
}

void MainWindow::onCheckAll()
{
    for (const SessionInfo &s : m_scan.sessions) {
        if (!s.archived || !matchesFilter(s, m_filter)) continue;
        m_checked.insert(s.id);
    }
    rebuildList();
}

void MainWindow::onUncheckAll()
{
    for (const SessionInfo &s : m_scan.sessions) {
        if (!s.archived) continue;
        if (m_filter.isEmpty() || matchesFilter(s, m_filter)) m_checked.remove(s.id);
    }
    rebuildList();
}

void MainWindow::onToggleDeepClean(bool checked)
{
    Q_UNUSED(checked);
    updateSummary();
}

void MainWindow::onShowDetailsFor(const SessionInfo &s)
{
    m_detailSessionId = s.id;
    m_detailTitle->setText(s.title);
    m_detailMeta->setText(QStringLiteral("%1\n创建于 %2 · 最近活动 %3")
                              .arg(s.id, fmtTime(s.createdAt), fmtTime(s.lastActiveAt)));

    // Rebuild the key-value grid: a single vertical container (bottom) holds
    // stat rows, followed by wrapped path blocks.
    while (QLayoutItem *item = m_detailBottom->takeAt(0)) {
        if (QWidget *w = item->widget()) w->deleteLater();
        delete item;
    }
    auto addRow = [&](const QString &key, const QString &value) {
        auto *line = new QWidget(m_detailPanel);
        auto *hl = new QHBoxLayout(line);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(12);
        auto *k = new QLabel(key, line);
        k->setObjectName(QStringLiteral("detailKey"));
        k->setFixedWidth(72);
        k->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        auto *v = new QLabel(value, line);
        v->setObjectName(QStringLiteral("detailValue"));
        v->setTextFormat(Qt::PlainText);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        hl->addWidget(k, 0, Qt::AlignVCenter);
        hl->addWidget(v, 1, Qt::AlignVCenter);
        m_detailBottom->addWidget(line);
    };
    auto addPath = [&](const QString &key, const QString &value) {
        auto *k = new QLabel(key, m_detailPanel);
        k->setObjectName(QStringLiteral("detailKey"));
        auto *v = new QLabel(QDir::toNativeSeparators(value), m_detailPanel);
        v->setObjectName(QStringLiteral("detailPath"));
        v->setWordWrap(true);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_detailBottom->addSpacing(4);
        m_detailBottom->addWidget(k);
        m_detailBottom->addWidget(v);
    };
    addRow(QStringLiteral("会话数据"), DshStore::formatBytes(s.dirBytes));
    addRow(QStringLiteral("消息轮数"), s.turns > 0 ? QString::number(s.turns) : QStringLiteral("未知"));
    addRow(QStringLiteral("引用附件"), QStringLiteral("%1 个").arg(s.attachments.size()));
    addRow(QStringLiteral("派生子会话"), QStringLiteral("%1 个").arg(s.descendantCount));
    addRow(QStringLiteral("投影缓存"), s.cachePath.isEmpty() ? QStringLiteral("无") : QStringLiteral("存在"));
    addRow(QStringLiteral("归档状态"), s.archived ? QStringLiteral("已归档") : QStringLiteral("未归档"));
    addRow(QStringLiteral("工作区"), s.inWorkspace ? QStringLiteral("已登记") : QStringLiteral("未登记"));
    addPath(QStringLiteral("数据目录"), s.dirPath);
    if (!s.cwd.isEmpty()) addPath(QStringLiteral("工作目录"), s.cwd);
    if (!s.error.isEmpty()) addPath(QStringLiteral("解码问题"), s.error);
    m_detailBottom->addStretch(1);
}

void MainWindow::onPickHome()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择 DeepSeek Harness 数据目录（包含 sessions 和 storages 的目录）"),
        m_home);
    if (dir.isEmpty()) return;
    if (!QFileInfo::exists(dir + QStringLiteral("/storages/workspace.json"))) {
        QMessageBox::warning(this, QStringLiteral("目录无效"),
                             QStringLiteral("这个目录下没有 storages/workspace.json：\n%1\n\n请选择 DSH_HOME（通常为 ~/.dsh）。")
                                 .arg(QDir::toNativeSeparators(dir)));
        return;
    }
    m_home = QDir::cleanPath(dir);
    m_store = DshStore(m_home);
    m_checked.clear();
    QSettings().setValue(QStringLiteral("home"), m_home);
    onRefresh();
}

void MainWindow::onOpenDataDir()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_home));
}

void MainWindow::onDelete()
{
    if (m_busy) return;
    if (selectedIds().isEmpty()) return;
    showConfirmAndDelete();
}

void MainWindow::showConfirmAndDelete()
{
    const QStringList ids = selectedIds();
    if (ids.isEmpty()) return;
    const bool deep = m_deepCheck->isChecked() && m_inspectorOk;
    DeletePlan plan = DshStore::buildPlan(m_scan, ids, deep);
    if (!plan.ok) {
        QMessageBox::warning(this, QStringLiteral("无法删除"), plan.error);
        return;
    }

    if (DshStore::isDshRunning()) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("DeepSeek Harness 正在运行"),
            QStringLiteral("删除期间需要关闭 DeepSeek Harness，否则它可能重写索引或占用会话文件。\n\n"
                           "是否立即强制退出 DeepSeek Harness 并继续？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            m_statusLabel->setText(QStringLiteral("已取消：请先退出 DeepSeek Harness 再删除。"));
            return;
        }
        QProcess::startDetached(QStringLiteral("taskkill"), {QStringLiteral("/F"),
                                                             QStringLiteral("/IM"),
                                                             QStringLiteral("DeepSeek Harness.exe")});
        for (int i = 0; i < 25 && DshStore::isDshRunning(); ++i)
            QThread::msleep(200);
        if (DshStore::isDshRunning()) {
            QMessageBox::warning(this, QStringLiteral("关闭失败"),
                                 QStringLiteral("DeepSeek Harness 仍在运行，请手动退出后重试。"));
            return;
        }
    }

    // --- confirmation dialog --------------------------------------------------
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("确认删除"));
    dlg.setModal(true);
    dlg.setFixedWidth(500);
    dlg.setStyleSheet(QStringLiteral(R"QSS(
        QDialog { background: #FFFFFF; }
        QLabel { color: #1D1D1F; font-size: 13px; }
        QLabel#big { font-size: 18px; font-weight: 700; }
        QLabel#warn { color: #B25000; font-size: 12px; }
        QLabel#rowLabel { color: #86868B; font-size: 12px; }
        QLabel#rowValue { color: #1D1D1F; font-size: 12px; font-weight: 600; }
        QPushButton#cancel {
            background: rgba(0,0,0,0.06); border: none; border-radius: 10px;
            padding: 9px 18px; color: #1D1D1F; font-size: 13px;
        }
        QPushButton#cancel:hover { background: rgba(0,0,0,0.1); }
        QPushButton#danger {
            background: #FF3B30; color: #FFFFFF; border: none; border-radius: 10px;
            padding: 9px 18px; font-size: 13px; font-weight: 700;
        }
        QPushButton#danger:hover { background: #E6342A; }
    )QSS"));

    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(24, 22, 24, 20);
    lay->setSpacing(10);

    auto *big = new QLabel(QStringLiteral("删除 %1 个归档对话？").arg(plan.selectedIds.size()), &dlg);
    big->setObjectName(QStringLiteral("big"));
    lay->addWidget(big);

    auto *desc = new QLabel(QStringLiteral("选中的对话及其日志、投影缓存、归档/工作区登记会被永久删除。"), &dlg);
    desc->setWordWrap(true);
    lay->addWidget(desc);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 8, 0, 4);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(8);
    int r = 0;
    auto addRow = [&](const QString &label, const QString &value) {
        auto *l = new QLabel(label, &dlg);
        l->setObjectName(QStringLiteral("rowLabel"));
        auto *v = new QLabel(value, &dlg);
        v->setObjectName(QStringLiteral("rowValue"));
        v->setWordWrap(true);
        grid->addWidget(l, r, 0, Qt::AlignTop);
        grid->addWidget(v, r, 1, Qt::AlignTop);
        r += 1;
    };
    addRow(QStringLiteral("会话日志目录"), QStringLiteral("%1 个 · %2")
               .arg(plan.closureSessions.size()).arg(DshStore::formatBytes(plan.sessionBytes)));
    if (!plan.descendantOnlyIds.isEmpty()) {
        addRow(QStringLiteral("级联子会话"), QStringLiteral("%1 个 · %2")
                   .arg(plan.descendantOnlyIds.size()).arg(DshStore::formatBytes(plan.descendantBytes)));
    }
    if (deep && plan.attachmentsSafe) {
        addRow(QStringLiteral("独占附件对象"),
               QStringLiteral("%1 个 · %2")
                   .arg(plan.orphanAttachmentCount).arg(DshStore::formatBytes(plan.attachmentBytes)));
        addRow(QStringLiteral("图片请求缓存"),
               QStringLiteral("%1 个 · %2")
                   .arg(plan.cacheFiles.size()).arg(DshStore::formatBytes(plan.cacheBytes)));
        addRow(QStringLiteral("缓存索引记录"), QStringLiteral("%1 条").arg(plan.recordCount));
    } else if (deep) {
        addRow(QStringLiteral("附件 / 缓存"), QStringLiteral("已跳过（有日志未能完整解码）"));
    }
    addRow(QStringLiteral("预计释放"), QStringLiteral("%1").arg(DshStore::formatBytes(
               plan.sessionBytes + (deep && plan.attachmentsSafe ? plan.attachmentBytes + plan.cacheBytes : 0))));
    lay->addLayout(grid);

    auto *warn = new QLabel(
        QStringLiteral("此操作不可撤销。只删除对话数据，不会动工作区里的源代码或其他文件。"), &dlg);
    warn->setObjectName(QStringLiteral("warn"));
    warn->setWordWrap(true);
    lay->addWidget(warn);

    if (!plan.warnings.isEmpty()) {
        auto *warn2 = new QLabel(plan.warnings.join(QStringLiteral("\n")), &dlg);
        warn2->setObjectName(QStringLiteral("warn"));
        warn2->setWordWrap(true);
        lay->addWidget(warn2);
    }

    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("取消"), &dlg);
    cancel->setObjectName(QStringLiteral("cancel"));
    cancel->setCursor(Qt::PointingHandCursor);
    auto *ok = new QPushButton(QStringLiteral("删除"), &dlg);
    ok->setObjectName(QStringLiteral("danger"));
    ok->setCursor(Qt::PointingHandCursor);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    btns->addWidget(cancel);
    btns->addWidget(ok);
    lay->addLayout(btns);

    if (dlg.exec() != QDialog::Accepted) return;

    plan.allowRunning = false;
    m_statusLabel->setText(QStringLiteral("正在删除，请稍候…"));
    m_deleteWorker = new DeleteWorker(plan, this);
    connect(m_deleteWorker, &QThread::finished, this, [this, plan]() {
        DeleteWorker *w = m_deleteWorker;
        m_deleteWorker = nullptr;
        const DeleteResult res = w->result;
        w->deleteLater();
        setBusy(false);
        showResultDialog(res, plan);
        onRefresh();
    });
    setBusy(true);
    m_deleteWorker->start();
}

void MainWindow::showResultDialog(const DeleteResult &res, const DeletePlan &plan)
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("删除结果"));
    dlg.setModal(true);
    dlg.resize(560, 480);
    dlg.setStyleSheet(QStringLiteral(R"QSS(
        QDialog { background: #FFFFFF; }
        QLabel { color: #1D1D1F; font-size: 13px; }
        QLabel#headline { font-size: 18px; font-weight: 700; }
        QLabel#subline { color: #86868B; font-size: 12px; }
        QLabel#statusIcon {
            color: #FFFFFF; background: %1; border-radius: 22px;
            font-size: 22px; font-weight: 700;
        }
        QTextEdit {
            background: #F2F2F7; border: none; border-radius: 10px;
            color: #3A3A3C; font-size: 12px; padding: 8px;
        }
        QPushButton#closeBtn {
            background: #007AFF; color: #FFFFFF; border: none; border-radius: 10px;
            padding: 9px 22px; font-size: 13px; font-weight: 600;
        }
        QPushButton#closeBtn:hover { background: #0066D6; }
        QPushButton#plainBtn {
            background: rgba(0,0,0,0.06); border: none; border-radius: 10px;
            padding: 9px 18px; color: #1D1D1F; font-size: 13px;
        }
        QPushButton#plainBtn:hover { background: rgba(0,0,0,0.1); }
    )QSS").arg(res.ok ? QStringLiteral("#34C759") : QStringLiteral("#D97706")));

    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(24, 22, 24, 20);
    lay->setSpacing(12);

    auto *top = new QHBoxLayout;
    auto *icon = new QLabel(res.ok ? QStringLiteral("✓") : QStringLiteral("!"), &dlg);
    icon->setObjectName(QStringLiteral("statusIcon"));
    icon->setAlignment(Qt::AlignCenter);
    icon->setFixedSize(44, 44);
    top->addWidget(icon);
    auto *titleCol = new QVBoxLayout;
    auto *headline = new QLabel(res.ok ? QStringLiteral("删除完成") : QStringLiteral("删除完成，但有部分问题"),
                                &dlg);
    headline->setObjectName(QStringLiteral("headline"));
    auto *sub = new QLabel(QStringLiteral("共释放约 %1").arg(DshStore::formatBytes(res.totalBytesFreed)),
                           &dlg);
    sub->setObjectName(QStringLiteral("subline"));
    titleCol->addWidget(headline);
    titleCol->addWidget(sub);
    top->addLayout(titleCol, 1);
    lay->addLayout(top);

    QStringList lines;
    lines << QStringLiteral("已删除对话：%1 个（失败 %2 个）").arg(res.sessionsDeleted).arg(res.sessionsFailed);
    lines << QStringLiteral("会话日志释放：%1").arg(DshStore::formatBytes(res.sessionBytesFreed));
    lines << QStringLiteral("投影缓存删除：%1 个").arg(res.projCacheDeleted);
    if (plan.deepClean) {
        lines << QStringLiteral("独占附件删除：%1 个（%2）")
                     .arg(res.attachmentsDeleted).arg(DshStore::formatBytes(res.attachmentBytesFreed));
        lines << QStringLiteral("图片缓存删除：%1 个（%2）")
                     .arg(res.cacheDeleted).arg(DshStore::formatBytes(res.cacheBytesFreed));
        lines << QStringLiteral("缓存索引移除记录：%1 条").arg(res.recordsRemoved);
    }
    lines << QStringLiteral("归档索引已更新：%1").arg(res.workspaceUpdated ? QStringLiteral("是") : QStringLiteral("否"));
    for (const QString &e : res.errors)
        lines << QStringLiteral("错误：") + e;
    for (const QString &w : res.warnings)
        lines << QStringLiteral("提示：") + w;
    if (!res.backupDir.isEmpty())
        lines << QStringLiteral("索引备份：") + QDir::toNativeSeparators(res.backupDir);

    auto *text = new QTextEdit(&dlg);
    text->setReadOnly(true);
    text->setPlainText(lines.join(QStringLiteral("\n")));
    lay->addWidget(text, 1);

    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    if (!res.backupDir.isEmpty()) {
        auto *open = new QPushButton(QStringLiteral("打开备份目录"), &dlg);
        open->setObjectName(QStringLiteral("plainBtn"));
        open->setCursor(Qt::PointingHandCursor);
        connect(open, &QPushButton::clicked, &dlg, [res]() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(res.backupDir));
        });
        btns->addWidget(open);
    }
    auto *close = new QPushButton(QStringLiteral("完成"), &dlg);
    close->setObjectName(QStringLiteral("closeBtn"));
    close->setCursor(Qt::PointingHandCursor);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    btns->addWidget(close);
    lay->addLayout(btns);

    dlg.exec();
}
