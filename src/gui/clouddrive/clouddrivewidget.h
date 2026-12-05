/*
 * Bittorrent Client using Qt and libtorrent.
 * Custom Cloud Drive Tab Widget (80+ Cloud Drives via OpenList Companion)
 * Licensed under GPLv2+ / GPLv3+ with OpenSSL exception.
 */

#pragma once

#include <QList>
#include <QString>
#include <QWidget>

#include "base/settingvalue.h"
#include "clouddriveservice.h"

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class CloudDriveWidget final : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CloudDriveWidget)

public:
    explicit CloudDriveWidget(QWidget *parent = nullptr);
    ~CloudDriveWidget() override = default;

    int activeDownloadCount() const;

signals:
    void activeDownloadCountChanged(int count);

private:
    void setupUi();
    void navigateTo(const QString &remotePath, bool forceRefresh = false);
    void goUpDirectory();
    void downloadSelectedEntries();
    void openManageStoragesPage();
    void chooseSaveDirectory();

    void onEngineStateChanged(CloudDriveService::EngineState state, const QString &message);
    void onStoragesUpdated(const QList<CloudStorageMount> &mounts);
    void onDirectoryLoaded(const QString &remotePath, const QList<CloudEntry> &entries, const QString &provider);
    void onDirectoryLoadFailed(const QString &remotePath, const QString &errorMessage);
    void refreshTasksView();

    void showFileContextMenu(const QPoint &pos);
    void showTaskContextMenu(const QPoint &pos);
    QString currentSaveDir() const;
    QString selectedTaskId() const;

    CloudDriveService *m_service = nullptr;
    QString m_currentPath = QStringLiteral("/");
    QList<CloudEntry> m_currentEntries;
    int m_mountedCount = 0;

    SettingValue<QString> m_storeCustomSaveDir;
    SettingValue<bool> m_storeManageTipShown;

    QLabel *m_statusBadge = nullptr;
    QPushButton *m_upBtn = nullptr;
    QPushButton *m_rootBtn = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QPushButton *m_refreshBtn = nullptr;
    QPushButton *m_forceRefreshBtn = nullptr;
    QPushButton *m_downloadSelectedBtn = nullptr;
    QPushButton *m_manageBtn = nullptr;

    QWidget *m_mountsContainer = nullptr;
    QHBoxLayout *m_mountsLayout = nullptr;
    QWidget *m_emptyGuideBanner = nullptr;
    QLabel *m_emptyGuideLabel = nullptr;

    QTreeWidget *m_fileTree = nullptr;
    QTreeWidget *m_taskTree = nullptr;
    QLabel *m_saveDirLabel = nullptr;
};
