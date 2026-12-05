/*
 * Bittorrent Client using Qt and libtorrent.
 * Custom Cloud Drive Integration (OpenList Companion Engine)
 * Licensed under GPLv2+ / GPLv3+ with OpenSSL exception.
 */

#pragma once

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QTimer>

class QNetworkReply;

struct CloudStorageMount
{
    int id = 0;
    QString mountPath;
    QString driver;
    QString status;
    bool disabled = false;
};

struct CloudEntry
{
    QString name;
    QString fullPath;
    qint64 size = 0;
    bool isDir = false;
    QString modified;
    QString sign;
    QString provider;
};

struct CloudDownloadTask
{
    enum class State
    {
        Queued,
        Downloading,
        Paused,
        Completed,
        Failed
    };

    QString id;
    QString name;
    QString remotePath;
    QString localPath;
    QString provider;
    QString sign;
    qint64 totalBytes = 0;
    qint64 downloadedBytes = 0;
    qint64 speedBytesPerSec = 0;
    State state = State::Queued;
    QString errorText;
};

class CloudDriveService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CloudDriveService)

public:
    enum class EngineState
    {
        Stopped,
        Starting,
        Running,
        MissingBinary,
        Failed
    };

    explicit CloudDriveService(QObject *parent = nullptr);
    ~CloudDriveService() override;

    void startEngine();
    void stopEngine();
    void restartEngine();

    EngineState engineState() const { return m_engineState; }
    QString engineStatusMessage() const { return m_engineStatusMsg; }
    QString baseUrl() const { return m_baseUrl; }
    QString manageStoragesUrl() const;

    void fetchStorages();
    void listDirectory(const QString &remotePath, bool forceRefresh = false);

    void enqueueDownload(const CloudEntry &entry, const QString &saveDir);
    void pauseTask(const QString &taskId);
    void resumeTask(const QString &taskId);
    void removeTask(const QString &taskId, bool deleteTempFile = true);
    void clearCompletedTasks();

    const QList<CloudDownloadTask> &tasks() const { return m_tasks; }
    int activeDownloadCount() const;
    QString buildDirectDownloadUrl(const QString &remotePath, const QString &sign) const;

signals:
    void engineStateChanged(EngineState state, const QString &message);
    void storagesUpdated(const QList<CloudStorageMount> &mounts);
    void directoryLoaded(const QString &remotePath, const QList<CloudEntry> &entries, const QString &provider);
    void directoryLoadFailed(const QString &remotePath, const QString &errorMessage);
    void tasksUpdated();
    void activeCountChanged(int activeCount);

private:
    struct ActiveTransfer
    {
        QPointer<QNetworkReply> reply;
        QFile *partFile = nullptr;
        qint64 resumeOffset = 0;
        qint64 bytesSinceLastTick = 0;
        bool headersChecked = false;
    };

    void ensureLocalConfig();
    void fetchStaticAdminTokenAndBoot();
    void spawnServerProcess();
    void pollServerReady();
    void setEngineState(EngineState state, const QString &msg);

    void enqueueFolderRecursive(const QString &remoteDirPath, const QString &localDirPath);
    void schedulePumpQueue();
    void startTaskTransfer(int taskIndex);
    void beginHttpStream(const QString &taskId, const QString &sign, const QString &provider, qint64 remoteSize);
    void cleanupActiveTransfer(const QString &taskId, bool closeFile = true);

    void onSpeedTimerTick();
    void loadTasksFromDisk();
    void saveTasksToDisk() const;
    int findTaskIndex(const QString &taskId) const;

    EngineState m_engineState = EngineState::Stopped;
    QString m_engineStatusMsg;
    QString m_openlistExePath;
    QString m_openlistDataDir;
    QString m_baseUrl = QStringLiteral("http://127.0.0.1:5244");
    int m_httpPort = 5244;
    QString m_adminToken;

    QProcess *m_serverProcess = nullptr;
    QTimer *m_healthPollTimer = nullptr;
    int m_healthPollAttempts = 0;
#ifdef Q_OS_WIN
    void *m_winJobHandle = nullptr;
#endif

    QNetworkAccessManager *m_nam = nullptr;
    QList<CloudDownloadTask> m_tasks;
    QHash<QString, ActiveTransfer> m_activeTransfers;
    QTimer *m_speedTimer = nullptr;
    bool m_shuttingDown = false;
};
