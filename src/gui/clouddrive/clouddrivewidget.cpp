/*
 * Bittorrent Client using Qt and libtorrent.
 * Custom Cloud Drive Tab Widget (80+ Cloud Drives via OpenList Companion)
 * Licensed under GPLv2+ / GPLv3+ with OpenSSL exception.
 */

#include "clouddrivewidget.h"

#include <algorithm>

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include "base/bittorrent/session.h"
#include "base/global.h"
#include "base/path.h"
#include "base/utils/misc.h"
#include "gui/progressbarpainter.h"
#include "gui/uithememanager.h"
#include "gui/utils.h"

using namespace Qt::Literals::StringLiterals;

namespace
{
    constexpr int PROGRESS_COLUMN = 2;

    class CloudRowHeightDelegate final : public QStyledItemDelegate
    {
    public:
        explicit CloudRowHeightDelegate(QObject *parent = nullptr)
            : QStyledItemDelegate(parent)
        {
        }

        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            QSize sz = QStyledItemDelegate::sizeHint(option, index);
            sz.setHeight(std::max(sz.height(), 30));
            return sz;
        }
    };

    class CloudTaskDelegate final : public QStyledItemDelegate
    {
    public:
        explicit CloudTaskDelegate(QObject *parent = nullptr)
            : QStyledItemDelegate(parent)
        {
        }

        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            QSize sz = QStyledItemDelegate::sizeHint(option, index);
            sz.setHeight(std::max(sz.height(), 30));
            return sz;
        }

        void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            if (index.column() == PROGRESS_COLUMN)
            {
                const int progress = index.data(Qt::UserRole).toInt();
                const bool activeOrDone = index.data(Qt::UserRole + 1).toBool();

                QStyleOptionViewItem customOpt {option};
                customOpt.state.setFlag(QStyle::State_Enabled, activeOrDone);
                m_progressPainter.paint(painter, customOpt, index.data(Qt::DisplayRole).toString(), progress);
                return;
            }
            QStyledItemDelegate::paint(painter, option, index);
        }

    private:
        ProgressBarPainter m_progressPainter;
    };

    QString taskStateToString(const CloudDownloadTask::State st, const QString &err)
    {
        switch (st)
        {
        case CloudDownloadTask::State::Queued:
            return QCoreApplication::translate("CloudDriveWidget", "排队中");
        case CloudDownloadTask::State::Downloading:
            return QCoreApplication::translate("CloudDriveWidget", "下载中");
        case CloudDownloadTask::State::Paused:
            return QCoreApplication::translate("CloudDriveWidget", "已暂停");
        case CloudDownloadTask::State::Completed:
            return QCoreApplication::translate("CloudDriveWidget", "已完成");
        case CloudDownloadTask::State::Failed:
            return err.isEmpty()
                ? QCoreApplication::translate("CloudDriveWidget", "失败")
                : QCoreApplication::translate("CloudDriveWidget", "失败: %1").arg(err);
        }
        return {};
    }
}

CloudDriveWidget::CloudDriveWidget(QWidget *parent)
    : QWidget(parent)
    , m_service {new CloudDriveService(this)}
    , m_storeCustomSaveDir {u"CloudDrive/SaveDir"_s}
    , m_storeManageTipShown {u"CloudDrive/ManageTipShown"_s}
{
    setupUi();

    connect(m_service, &CloudDriveService::engineStateChanged, this, &CloudDriveWidget::onEngineStateChanged);
    connect(m_service, &CloudDriveService::storagesUpdated, this, &CloudDriveWidget::onStoragesUpdated);
    connect(m_service, &CloudDriveService::directoryLoaded, this, &CloudDriveWidget::onDirectoryLoaded);
    connect(m_service, &CloudDriveService::directoryLoadFailed, this, &CloudDriveWidget::onDirectoryLoadFailed);
    connect(m_service, &CloudDriveService::tasksUpdated, this, &CloudDriveWidget::refreshTasksView);
    connect(m_service, &CloudDriveService::activeCountChanged, this, &CloudDriveWidget::activeDownloadCountChanged);

    refreshTasksView();
    m_service->startEngine();
}

int CloudDriveWidget::activeDownloadCount() const
{
    return m_service->activeDownloadCount();
}

void CloudDriveWidget::setupUi()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 8, 8, 6);
    rootLayout->setSpacing(8);

    // 1. Top Navigation & Action Bar
    auto *topBarLayout = new QHBoxLayout;
    topBarLayout->setContentsMargins(0, 0, 0, 0);
    topBarLayout->setSpacing(6);

    m_statusBadge = new QLabel(tr("● 启动中..."), this);
    m_statusBadge->setStyleSheet(u"padding: 4px 10px; border-radius: 10px; font-weight: 600; background-color: rgba(245, 158, 11, 0.15); color: #D97706;"_s);
    topBarLayout->addWidget(m_statusBadge);

    m_rootBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"folder-remote"_s), tr("根目录"), this);
    m_rootBtn->setCursor(Qt::PointingHandCursor);
    connect(m_rootBtn, &QPushButton::clicked, this, [this]() { navigateTo(u"/"_s, false); });
    topBarLayout->addWidget(m_rootBtn);

    m_upBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"go-up"_s), tr("上级"), this);
    m_upBtn->setCursor(Qt::PointingHandCursor);
    connect(m_upBtn, &QPushButton::clicked, this, &CloudDriveWidget::goUpDirectory);
    topBarLayout->addWidget(m_upBtn);

    m_pathEdit = new QLineEdit(u"/"_s, this);
    m_pathEdit->setPlaceholderText(tr("输入网盘路径，例如 /百度网盘 或 /夸克 ..."));
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this]() { navigateTo(m_pathEdit->text(), false); });
    topBarLayout->addWidget(m_pathEdit, 1);

    m_refreshBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"view-refresh"_s), tr("刷新"), this);
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    m_refreshBtn->setToolTip(tr("刷新网盘挂载列表与当前目录"));
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]()
    {
        if (m_service->engineState() != CloudDriveService::EngineState::Running)
        {
            m_service->restartEngine();
            return;
        }
        m_service->fetchStorages();
        navigateTo(m_currentPath, false);
    });
    topBarLayout->addWidget(m_refreshBtn);

    m_forceRefreshBtn = new QPushButton(tr("强制刷新缓存"), this);
    m_forceRefreshBtn->setCursor(Qt::PointingHandCursor);
    m_forceRefreshBtn->setToolTip(tr("刚在网页端转存了新文件时，点此强制从云端重新拉取目录"));
    connect(m_forceRefreshBtn, &QPushButton::clicked, this, [this]() { navigateTo(m_currentPath, true); });
    topBarLayout->addWidget(m_forceRefreshBtn);

    m_downloadSelectedBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"downloading"_s), tr("下载选中项"), this);
    m_downloadSelectedBtn->setCursor(Qt::PointingHandCursor);
    m_downloadSelectedBtn->setStyleSheet(u"QPushButton { background-color: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; font-weight: 600; padding: 5px 14px; border-radius: 6px; } QPushButton:hover { background-color: #1D4ED8; }"_s);
    connect(m_downloadSelectedBtn, &QPushButton::clicked, this, &CloudDriveWidget::downloadSelectedEntries);
    topBarLayout->addWidget(m_downloadSelectedBtn);

    m_manageBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"configure"_s), tr("挂载/管理网盘"), this);
    m_manageBtn->setCursor(Qt::PointingHandCursor);
    m_manageBtn->setToolTip(tr("打开本地 OpenList 存储管理后台（默认账号: admin / 密码: admin），支持添加百度、夸克、迅雷、115、123 等 80+ 种网盘"));
    connect(m_manageBtn, &QPushButton::clicked, this, &CloudDriveWidget::openManageStoragesPage);
    topBarLayout->addWidget(m_manageBtn);

    rootLayout->addLayout(topBarLayout);

    // 2. Quick-Jump Mounted Drives Strip
    m_mountsContainer = new QWidget(this);
    m_mountsLayout = new QHBoxLayout(m_mountsContainer);
    m_mountsLayout->setContentsMargins(0, 0, 0, 0);
    m_mountsLayout->setSpacing(6);
    m_mountsContainer->setVisible(false);
    rootLayout->addWidget(m_mountsContainer);

    // 3. Empty-State Guide Banner (shown when 0 cloud drives are mounted)
    m_emptyGuideBanner = new QFrame(this);
    m_emptyGuideBanner->setStyleSheet(u"QFrame { background-color: rgba(59, 130, 246, 0.10); border: 1px solid rgba(59, 130, 246, 0.30); border-radius: 8px; padding: 6px 10px; }"_s);
    auto *bannerLayout = new QHBoxLayout(m_emptyGuideBanner);
    bannerLayout->setContentsMargins(8, 4, 8, 4);
    m_emptyGuideLabel = new QLabel(
        tr("提示：尚未挂载网盘账号。点击右上角【挂载/管理网盘】（本地默认账号 <b>admin</b> / 密码 <b>admin</b>）即可添加百度、夸克、迅雷、115、123、阿里、蓝奏等 80+ 种网盘；保存后回到此处点【刷新】即可直接浏览与断点续传下载！"),
        m_emptyGuideBanner);
    m_emptyGuideLabel->setWordWrap(true);
    m_emptyGuideLabel->setStyleSheet(u"border: none; background: transparent;"_s);
    bannerLayout->addWidget(m_emptyGuideLabel, 1);
    m_emptyGuideBanner->setVisible(false);
    rootLayout->addWidget(m_emptyGuideBanner);

    // 4. Main Vertical Splitter: Upper = Cloud Browser, Lower = Download Queue
    auto *vSplitter = new QSplitter(Qt::Vertical, this);
    vSplitter->setChildrenCollapsible(false);
    vSplitter->setHandleWidth(6);

    // 4a. Cloud File Browser Tree
    m_fileTree = new QTreeWidget(vSplitter);
    m_fileTree->setFrameShape(QFrame::NoFrame);
    m_fileTree->setRootIsDecorated(false);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setAlternatingRowColors(true);
    m_fileTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_fileTree->setItemDelegate(new CloudRowHeightDelegate(m_fileTree));
    m_fileTree->setHeaderLabels({tr("名称"), tr("大小"), tr("修改时间"), tr("存储驱动")});
    m_fileTree->header()->setStretchLastSection(false);
    m_fileTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_fileTree->header()->resizeSection(1, 120);
    m_fileTree->header()->resizeSection(2, 160);
    m_fileTree->header()->resizeSection(3, 140);

    connect(m_fileTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int)
    {
        if (!item)
            return;
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (idx < 0 || idx >= m_currentEntries.size())
            return;
        const CloudEntry &entry = m_currentEntries[idx];
        if (entry.isDir)
            navigateTo(entry.fullPath, false);
        else
            m_service->enqueueDownload(entry, currentSaveDir());
    });
    connect(m_fileTree, &QWidget::customContextMenuRequested, this, &CloudDriveWidget::showFileContextMenu);

    vSplitter->addWidget(m_fileTree);

    // 4b. Lower Download Queue Panel
    auto *queuePanel = new QWidget(vSplitter);
    auto *queueLayout = new QVBoxLayout(queuePanel);
    queueLayout->setContentsMargins(0, 4, 0, 0);
    queueLayout->setSpacing(6);

    auto *queueBar = new QHBoxLayout;
    queueBar->setContentsMargins(2, 0, 2, 0);
    queueBar->setSpacing(6);

    auto *queueTitle = new QLabel(tr("云盘下载任务"), queuePanel);
    queueTitle->setStyleSheet(u"font-weight: 600;"_s);
    queueBar->addWidget(queueTitle);

    queueBar->addSpacing(8);
    m_saveDirLabel = new QLabel(queuePanel);
    m_saveDirLabel->setText(tr("保存位置: %1").arg(QDir::toNativeSeparators(currentSaveDir())));
    queueBar->addWidget(m_saveDirLabel);

    auto *changeDirBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"directory"_s), tr("更改目录..."), queuePanel);
    changeDirBtn->setCursor(Qt::PointingHandCursor);
    connect(changeDirBtn, &QPushButton::clicked, this, &CloudDriveWidget::chooseSaveDirectory);
    queueBar->addWidget(changeDirBtn);

    queueBar->addStretch(1);

    auto *pauseBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"torrent-stop"_s), tr("暂停"), queuePanel);
    pauseBtn->setCursor(Qt::PointingHandCursor);
    connect(pauseBtn, &QPushButton::clicked, this, [this]()
    {
        const QString id = selectedTaskId();
        if (!id.isEmpty())
            m_service->pauseTask(id);
    });
    queueBar->addWidget(pauseBtn);

    auto *resumeBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"torrent-start"_s), tr("继续/重试"), queuePanel);
    resumeBtn->setCursor(Qt::PointingHandCursor);
    connect(resumeBtn, &QPushButton::clicked, this, [this]()
    {
        const QString id = selectedTaskId();
        if (!id.isEmpty())
            m_service->resumeTask(id);
    });
    queueBar->addWidget(resumeBtn);

    auto *openFolderBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"directory"_s), tr("打开文件夹"), queuePanel);
    openFolderBtn->setCursor(Qt::PointingHandCursor);
    connect(openFolderBtn, &QPushButton::clicked, this, [this]()
    {
        const QString id = selectedTaskId();
        for (const CloudDownloadTask &t : m_service->tasks())
        {
            if (t.id == id)
            {
                const QString target = QFileInfo::exists(t.localPath) ? t.localPath : (t.localPath + u".qbtpart"_s);
                if (QFileInfo::exists(target))
                    Utils::Gui::openFolderSelect(Path(target));
                else
                    Utils::Gui::openPath(Path(QFileInfo(t.localPath).absolutePath()));
                break;
            }
        }
    });
    queueBar->addWidget(openFolderBtn);

    auto *clearDoneBtn = new QPushButton(UIThemeManager::instance()->getIcon(u"list-remove"_s), tr("清理已完成"), queuePanel);
    clearDoneBtn->setCursor(Qt::PointingHandCursor);
    connect(clearDoneBtn, &QPushButton::clicked, m_service, &CloudDriveService::clearCompletedTasks);
    queueBar->addWidget(clearDoneBtn);

    queueLayout->addLayout(queueBar);

    m_taskTree = new QTreeWidget(queuePanel);
    m_taskTree->setFrameShape(QFrame::NoFrame);
    m_taskTree->setRootIsDecorated(false);
    m_taskTree->setUniformRowHeights(true);
    m_taskTree->setAlternatingRowColors(true);
    m_taskTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_taskTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_taskTree->setItemDelegate(new CloudTaskDelegate(m_taskTree));
    m_taskTree->setHeaderLabels({tr("文件名"), tr("大小"), tr("进度"), tr("状态"), tr("速度"), tr("本地路径")});
    m_taskTree->header()->setStretchLastSection(false);
    m_taskTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_taskTree->header()->resizeSection(1, 105);
    m_taskTree->header()->resizeSection(2, 150);
    m_taskTree->header()->resizeSection(3, 130);
    m_taskTree->header()->resizeSection(4, 110);
    m_taskTree->header()->resizeSection(5, 220);

    connect(m_taskTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int)
    {
        if (!item)
            return;
        const QString id = item->data(0, Qt::UserRole).toString();
        for (const CloudDownloadTask &t : m_service->tasks())
        {
            if (t.id == id)
            {
                if (QFileInfo::exists(t.localPath))
                    Utils::Gui::openFolderSelect(Path(t.localPath));
                else
                    Utils::Gui::openPath(Path(QFileInfo(t.localPath).absolutePath()));
                break;
            }
        }
    });
    connect(m_taskTree, &QWidget::customContextMenuRequested, this, &CloudDriveWidget::showTaskContextMenu);

    queueLayout->addWidget(m_taskTree, 1);
    vSplitter->addWidget(queuePanel);
    vSplitter->setStretchFactor(0, 3);
    vSplitter->setStretchFactor(1, 2);

    rootLayout->addWidget(vSplitter, 1);
}

void CloudDriveWidget::navigateTo(const QString &remotePath, const bool forceRefresh)
{
    QString clean = remotePath.trimmed();
    if (clean.isEmpty())
        clean = u"/"_s;
    if (!clean.startsWith(u'/'))
        clean.prepend(u'/');
    while (clean.size() > 1 && clean.endsWith(u'/'))
        clean.chop(1);

    m_currentPath = clean;
    m_pathEdit->setText(m_currentPath);
    m_service->listDirectory(m_currentPath, forceRefresh);
}

void CloudDriveWidget::goUpDirectory()
{
    if (m_currentPath == u"/"_s || m_currentPath.isEmpty())
        return;

    const qsizetype slashPos = m_currentPath.lastIndexOf(u'/');
    const QString parent = (slashPos <= 0) ? u"/"_s : m_currentPath.left(slashPos);
    navigateTo(parent, false);
}

void CloudDriveWidget::downloadSelectedEntries()
{
    const QList<QTreeWidgetItem *> selected = m_fileTree->selectedItems();
    if (selected.isEmpty())
    {
        QMessageBox::information(this, tr("云盘下载"), tr("请先在上方网盘列表中选中要下载的文件或文件夹。"));
        return;
    }

    const QString saveDir = currentSaveDir();
    for (const QTreeWidgetItem *item : selected)
    {
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_currentEntries.size())
            m_service->enqueueDownload(m_currentEntries[idx], saveDir);
    }
}

void CloudDriveWidget::openManageStoragesPage()
{
    if (!m_storeManageTipShown.get(false))
    {
        m_storeManageTipShown = true;
        QMessageBox::information(this, tr("挂载网盘账号说明"),
            tr("即将打开本地云盘管理页（仅本机 127.0.0.1 可访问）：\n\n"
               "• 默认管理员账号：admin\n"
               "• 默认管理员密码：admin\n\n"
               "点击页面中的【添加】即可挂载百度网盘、夸克、迅雷、115、123、阿里云盘、蓝奏云等 80+ 种存储。\n"
               "添加保存后，回到 qBittorrent 点一下【刷新】即可直接浏览下载！"));
    }
    QDesktopServices::openUrl(QUrl(m_service->manageStoragesUrl()));
}

void CloudDriveWidget::chooseSaveDirectory()
{
    const QString picked = QFileDialog::getExistingDirectory(this, tr("选择云盘下载保存目录"), currentSaveDir());
    if (!picked.isEmpty())
    {
        m_storeCustomSaveDir = picked;
        m_saveDirLabel->setText(tr("保存位置: %1").arg(QDir::toNativeSeparators(picked)));
    }
}

void CloudDriveWidget::onEngineStateChanged(const CloudDriveService::EngineState state, const QString &message)
{
    switch (state)
    {
    case CloudDriveService::EngineState::Running:
        m_statusBadge->setText(tr("● 引擎在线 (%1 个网盘)").arg(m_mountedCount));
        m_statusBadge->setStyleSheet(u"padding: 4px 10px; border-radius: 10px; font-weight: 600; background-color: rgba(16, 185, 129, 0.15); color: #059669;"_s);
        navigateTo(m_currentPath, false);
        break;
    case CloudDriveService::EngineState::Starting:
        m_statusBadge->setText(tr("● 正在启动..."));
        m_statusBadge->setStyleSheet(u"padding: 4px 10px; border-radius: 10px; font-weight: 600; background-color: rgba(245, 158, 11, 0.15); color: #D97706;"_s);
        break;
    case CloudDriveService::EngineState::MissingBinary:
    case CloudDriveService::EngineState::Failed:
    case CloudDriveService::EngineState::Stopped:
        m_statusBadge->setText(u"● "_s + message);
        m_statusBadge->setStyleSheet(u"padding: 4px 10px; border-radius: 10px; font-weight: 600; background-color: rgba(239, 68, 68, 0.15); color: #DC2626;"_s);
        break;
    }
}

void CloudDriveWidget::onStoragesUpdated(const QList<CloudStorageMount> &mounts)
{
    while (QLayoutItem *child = m_mountsLayout->takeAt(0))
    {
        delete child->widget();
        delete child;
    }

    int enabledCount = 0;
    auto *quickLabel = new QLabel(tr("快捷切换:"), m_mountsContainer);
    m_mountsLayout->addWidget(quickLabel);

    for (const CloudStorageMount &m : mounts)
    {
        if (m.disabled)
            continue;
        ++enabledCount;

        auto *chip = new QPushButton(
            UIThemeManager::instance()->getIcon(u"folder-remote"_s),
            u"%1 (%2)"_s.arg(m.mountPath, m.driver),
            m_mountsContainer);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setToolTip(tr("状态: %1").arg(m.status));
        connect(chip, &QPushButton::clicked, this, [this, path = m.mountPath]() { navigateTo(path, false); });
        m_mountsLayout->addWidget(chip);
    }
    m_mountsLayout->addStretch(1);

    m_mountedCount = enabledCount;
    m_mountsContainer->setVisible(enabledCount > 0);
    m_emptyGuideBanner->setVisible(enabledCount == 0);

    if (m_service->engineState() == CloudDriveService::EngineState::Running)
        m_statusBadge->setText(tr("● 引擎在线 (%1 个网盘)").arg(m_mountedCount));
}

void CloudDriveWidget::onDirectoryLoaded(const QString &remotePath, const QList<CloudEntry> &entries, [[maybe_unused]] const QString &provider)
{
    m_currentPath = remotePath;
    m_pathEdit->setText(remotePath);
    m_currentEntries = entries;

    m_fileTree->clear();
    const QIcon folderIcon = UIThemeManager::instance()->getIcon(u"directory"_s);
    const QIcon fileIcon = UIThemeManager::instance()->getIcon(u"help-contents"_s, u"document-properties"_s);

    for (int i = 0; i < entries.size(); ++i)
    {
        const CloudEntry &e = entries[i];
        auto *item = new QTreeWidgetItem(m_fileTree);
        item->setIcon(0, e.isDir ? folderIcon : fileIcon);
        item->setText(0, e.name);
        item->setText(1, e.isDir ? u"-"_s : Utils::Misc::friendlyUnit(e.size, false));
        item->setText(2, e.modified);
        item->setText(3, e.provider);
        item->setData(0, Qt::UserRole, i);
    }
}

void CloudDriveWidget::onDirectoryLoadFailed(const QString &remotePath, const QString &errorMessage)
{
    m_fileTree->clear();
    if (errorMessage.contains(u"storage not found"_s, Qt::CaseInsensitive))
    {
        m_emptyGuideBanner->setVisible(true);
        return;
    }

    auto *errItem = new QTreeWidgetItem(m_fileTree);
    errItem->setText(0, tr("无法读取 %1：%2").arg(remotePath, errorMessage));
    errItem->setData(0, Qt::UserRole, -1);
}

void CloudDriveWidget::refreshTasksView()
{
    const QString prevSelectedId = selectedTaskId();
    m_taskTree->setUpdatesEnabled(false);
    m_taskTree->clear();

    const QList<CloudDownloadTask> &taskList = m_service->tasks();
    for (const CloudDownloadTask &t : taskList)
    {
        auto *item = new QTreeWidgetItem(m_taskTree);
        item->setData(0, Qt::UserRole, t.id);
        item->setText(0, t.name);
        item->setText(1, (t.totalBytes > 0) ? Utils::Misc::friendlyUnit(t.totalBytes, false) : Utils::Misc::friendlyUnit(t.downloadedBytes, false));

        int pct = 0;
        if (t.state == CloudDownloadTask::State::Completed)
            pct = 100;
        else if (t.totalBytes > 0)
            pct = static_cast<int>((t.downloadedBytes * 100) / t.totalBytes);

        const bool activeOrDone = (t.state == CloudDownloadTask::State::Downloading
            || t.state == CloudDownloadTask::State::Completed
            || t.state == CloudDownloadTask::State::Queued);

        item->setText(PROGRESS_COLUMN, u"%1%"_s.arg(pct));
        item->setData(PROGRESS_COLUMN, Qt::UserRole, pct);
        item->setData(PROGRESS_COLUMN, Qt::UserRole + 1, activeOrDone);

        item->setText(3, taskStateToString(t.state, t.errorText));
        item->setText(4, (t.state == CloudDownloadTask::State::Downloading && t.speedBytesPerSec > 0)
            ? Utils::Misc::friendlyUnit(t.speedBytesPerSec, true)
            : u"-"_s);
        item->setText(5, QDir::toNativeSeparators(t.localPath));

        if (!prevSelectedId.isEmpty() && t.id == prevSelectedId)
            item->setSelected(true);
    }

    m_taskTree->setUpdatesEnabled(true);
}

void CloudDriveWidget::showFileContextMenu(const QPoint &pos)
{
    QMenu menu(this);

    const QList<QTreeWidgetItem *> selected = m_fileTree->selectedItems();
    if (!selected.isEmpty())
    {
        QAction *dlAct = menu.addAction(UIThemeManager::instance()->getIcon(u"downloading"_s), tr("下载到本地"));
        connect(dlAct, &QAction::triggered, this, &CloudDriveWidget::downloadSelectedEntries);

        if (selected.size() == 1)
        {
            const int idx = selected.first()->data(0, Qt::UserRole).toInt();
            if (idx >= 0 && idx < m_currentEntries.size())
            {
                const CloudEntry &entry = m_currentEntries[idx];
                if (entry.isDir)
                {
                    QAction *openDirAct = menu.addAction(UIThemeManager::instance()->getIcon(u"directory"_s), tr("打开文件夹"));
                    connect(openDirAct, &QAction::triggered, this, [this, p = entry.fullPath]() { navigateTo(p, false); });
                }
                else
                {
                    QAction *copyUrlAct = menu.addAction(UIThemeManager::instance()->getIcon(u"insert-link"_s), tr("复制流媒体直链（PotPlayer/MPV 可直接在线播放）"));
                    connect(copyUrlAct, &QAction::triggered, this, [this, entry]()
                    {
                        const QString streamUrl = m_service->buildDirectDownloadUrl(entry.fullPath, entry.sign);
                        QApplication::clipboard()->setText(streamUrl);
                    });
                }
            }
        }
        menu.addSeparator();
    }

    QAction *refreshAct = menu.addAction(UIThemeManager::instance()->getIcon(u"view-refresh"_s), tr("强制刷新当前目录"));
    connect(refreshAct, &QAction::triggered, this, [this]() { navigateTo(m_currentPath, true); });

    menu.exec(m_fileTree->viewport()->mapToGlobal(pos));
}

void CloudDriveWidget::showTaskContextMenu(const QPoint &pos)
{
    const QString id = selectedTaskId();
    if (id.isEmpty())
        return;

    QMenu menu(this);
    QAction *pauseAct = menu.addAction(UIThemeManager::instance()->getIcon(u"torrent-stop"_s), tr("暂停"));
    connect(pauseAct, &QAction::triggered, this, [this, id]() { m_service->pauseTask(id); });

    QAction *resumeAct = menu.addAction(UIThemeManager::instance()->getIcon(u"torrent-start"_s), tr("继续 / 重试"));
    connect(resumeAct, &QAction::triggered, this, [this, id]() { m_service->resumeTask(id); });

    QAction *openDirAct = menu.addAction(UIThemeManager::instance()->getIcon(u"directory"_s), tr("打开所在文件夹"));
    connect(openDirAct, &QAction::triggered, this, [this, id]()
    {
        for (const CloudDownloadTask &t : m_service->tasks())
        {
            if (t.id == id)
            {
                if (QFileInfo::exists(t.localPath))
                    Utils::Gui::openFolderSelect(Path(t.localPath));
                else
                    Utils::Gui::openPath(Path(QFileInfo(t.localPath).absolutePath()));
                break;
            }
        }
    });

    menu.addSeparator();
    QAction *removeAct = menu.addAction(UIThemeManager::instance()->getIcon(u"list-remove"_s), tr("移除任务记录"));
    connect(removeAct, &QAction::triggered, this, [this, id]() { m_service->removeTask(id, true); });

    menu.exec(m_taskTree->viewport()->mapToGlobal(pos));
}

QString CloudDriveWidget::currentSaveDir() const
{
    const QString custom = m_storeCustomSaveDir.get();
    if (!custom.isEmpty())
        return custom;
    return BitTorrent::Session::instance()->savePath().toString();
}

QString CloudDriveWidget::selectedTaskId() const
{
    const QList<QTreeWidgetItem *> sel = m_taskTree->selectedItems();
    if (sel.isEmpty())
        return {};
    return sel.first()->data(0, Qt::UserRole).toString();
}
