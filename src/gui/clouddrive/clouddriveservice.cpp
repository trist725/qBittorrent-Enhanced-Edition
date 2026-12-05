/*
 * Bittorrent Client using Qt and libtorrent.
 * Custom Cloud Drive Integration (OpenList Companion Engine)
 * Licensed under GPLv2+ / GPLv3+ with OpenSSL exception.
 */

#include "clouddriveservice.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef ERROR
#undef ERROR
#endif
#endif

#include <algorithm>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>

#include "base/global.h"
#include "base/logger.h"
#include "base/path.h"
#include "base/profile.h"

using namespace Qt::Literals::StringLiterals;

namespace
{
    constexpr int MAX_CONCURRENT_DOWNLOADS = 3;
    constexpr int MAX_HEALTH_POLL_ATTEMPTS = 25;

    QString normalizeRemotePath(const QString &path)
    {
        if (path.isEmpty() || path == u"/"_s)
            return u"/"_s;

        QString clean = path.trimmed();
        if (!clean.startsWith(u'/'))
            clean.prepend(u'/');
        while (clean.size() > 1 && clean.endsWith(u'/'))
            clean.chop(1);
        return clean;
    }

    QString joinRemotePath(const QString &parent, const QString &childName)
    {
        const QString normParent = normalizeRemotePath(parent);
        if (normParent == u"/"_s)
            return u"/"_s + childName;
        return normParent + u'/' + childName;
    }

    QString uniqueLocalFilePath(const QString &dirPath, const QString &fileName)
    {
        QDir dir(dirPath);
        QString candidate = dir.filePath(fileName);
        if (!QFileInfo::exists(candidate) && !QFileInfo::exists(candidate + u".qbtpart"_s))
            return candidate;

        const QFileInfo fi(fileName);
        const QString base = fi.completeBaseName();
        const QString suffix = fi.suffix();
        for (int i = 1; i < 1000; ++i)
        {
            const QString numbered = suffix.isEmpty()
                ? u"%1 (%2)"_s.arg(base).arg(i)
                : u"%1 (%2).%3"_s.arg(base).arg(i).arg(suffix);
            candidate = dir.filePath(numbered);
            if (!QFileInfo::exists(candidate) && !QFileInfo::exists(candidate + u".qbtpart"_s))
                return candidate;
        }
        return candidate;
    }

    void configureHiddenConsoleProcess(QProcess *proc)
    {
#ifdef Q_OS_WIN
        proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args)
        {
            args->flags |= CREATE_NO_WINDOW;
        });
#else
        Q_UNUSED(proc);
#endif
    }
}

CloudDriveService::CloudDriveService(QObject *parent)
    : QObject(parent)
    , m_healthPollTimer {new QTimer(this)}
    , m_nam {new QNetworkAccessManager(this)}
    , m_speedTimer {new QTimer(this)}
{
#ifdef Q_OS_WIN
    m_openlistExePath = QDir(QCoreApplication::applicationDirPath()).filePath(u"openlist/openlist.exe"_s);
#else
    m_openlistExePath = QDir(QCoreApplication::applicationDirPath()).filePath(u"openlist/openlist"_s);
#endif

    const Path rootProfile = Profile::instance()->rootPath();
    const Path dataBase = rootProfile.isEmpty()
        ? (Profile::instance()->location(SpecialFolder::Data) / Path(u"openlist"_s))
        : (rootProfile / Path(u"openlist"_s));
    m_openlistDataDir = dataBase.toString();

#ifdef Q_OS_WIN
    m_winJobHandle = ::CreateJobObjectW(nullptr, nullptr);
    if (m_winJobHandle)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli {};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        ::SetInformationJobObject(static_cast<HANDLE>(m_winJobHandle), JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }
#endif

    m_healthPollTimer->setInterval(600);
    connect(m_healthPollTimer, &QTimer::timeout, this, &CloudDriveService::pollServerReady);

    m_speedTimer->setInterval(1000);
    connect(m_speedTimer, &QTimer::timeout, this, &CloudDriveService::onSpeedTimerTick);
    m_speedTimer->start();

    loadTasksFromDisk();
}

CloudDriveService::~CloudDriveService()
{
    m_shuttingDown = true;
    m_healthPollTimer->stop();
    m_speedTimer->stop();

    const QStringList activeIds = m_activeTransfers.keys();
    for (const QString &taskId : activeIds)
    {
        const int idx = findTaskIndex(taskId);
        if (idx >= 0 && m_tasks[idx].state == CloudDownloadTask::State::Downloading)
        {
            m_tasks[idx].state = CloudDownloadTask::State::Paused;
            m_tasks[idx].speedBytesPerSec = 0;
        }
        cleanupActiveTransfer(taskId, true);
    }

    saveTasksToDisk();
    stopEngine();

#ifdef Q_OS_WIN
    if (m_winJobHandle)
    {
        ::CloseHandle(static_cast<HANDLE>(m_winJobHandle));
        m_winJobHandle = nullptr;
    }
#endif
}

QString CloudDriveService::manageStoragesUrl() const
{
    return m_baseUrl + u"/@manage/storages"_s;
}

void CloudDriveService::startEngine()
{
    if (m_engineState == EngineState::Running || m_engineState == EngineState::Starting)
        return;

    if (!QFileInfo::exists(m_openlistExePath))
    {
        setEngineState(EngineState::MissingBinary, tr("未找到 openlist 组件 (%1)").arg(QDir::toNativeSeparators(m_openlistExePath)));
        return;
    }

    QDir().mkpath(m_openlistDataDir);
    ensureLocalConfig();
    setEngineState(EngineState::Starting, tr("正在启动本地云盘引擎..."));
    fetchStaticAdminTokenAndBoot();
}

void CloudDriveService::stopEngine()
{
    m_healthPollTimer->stop();
    if (m_serverProcess)
    {
        m_serverProcess->disconnect(this);
        if (m_serverProcess->state() != QProcess::NotRunning)
        {
            m_serverProcess->kill();
            m_serverProcess->waitForFinished(2000);
        }
        delete m_serverProcess;
        m_serverProcess = nullptr;
    }
    if (!m_shuttingDown)
        setEngineState(EngineState::Stopped, tr("云盘引擎已停止"));
}

void CloudDriveService::restartEngine()
{
    stopEngine();
    startEngine();
}

void CloudDriveService::ensureLocalConfig()
{
    const QString cfgPath = QDir(m_openlistDataDir).filePath(u"config.json"_s);
    QFile f(cfgPath);
    if (!f.exists())
        return;

    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject())
        return;

    QJsonObject root = doc.object();
    QJsonObject scheme = root.value(u"scheme"_s).toObject();
    bool modified = false;

    const QString addr = scheme.value(u"address"_s).toString();
    if (addr.isEmpty() || addr == u"0.0.0.0"_s)
    {
        scheme.insert(u"address"_s, u"127.0.0.1"_s);
        modified = true;
    }

    const int port = scheme.value(u"http_port"_s).toInt(5244);
    if (port > 0)
        m_httpPort = port;
    m_baseUrl = u"http://127.0.0.1:%1"_s.arg(m_httpPort);

    if (modified)
    {
        root.insert(u"scheme"_s, scheme);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
            f.close();
        }
    }
}

void CloudDriveService::fetchStaticAdminTokenAndBoot()
{
    auto *tokProc = new QProcess(this);
    configureHiddenConsoleProcess(tokProc);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(u"OPENLIST_ADMIN_PASSWORD"_s, u"admin"_s);
    tokProc->setProcessEnvironment(env);
    tokProc->setProcessChannelMode(QProcess::MergedChannels);

    connect(tokProc, &QProcess::finished, this, [this, tokProc](int, QProcess::ExitStatus)
    {
        const QString out = QString::fromUtf8(tokProc->readAll());
        tokProc->deleteLater();

        static const QRegularExpression re(u"openlist-[A-Za-z0-9\\-_]+"_s);
        const QRegularExpressionMatch match = re.match(out);
        if (match.hasMatch())
            m_adminToken = match.captured(0);

        ensureLocalConfig();
        spawnServerProcess();
    });

    connect(tokProc, &QProcess::errorOccurred, this, [this, tokProc](QProcess::ProcessError)
    {
        tokProc->deleteLater();
        setEngineState(EngineState::Failed, tr("无法读取本地云盘引擎令牌"));
    });

    tokProc->start(m_openlistExePath, {u"admin"_s, u"token"_s, u"--data"_s, m_openlistDataDir});
}

void CloudDriveService::spawnServerProcess()
{
    if (m_shuttingDown)
        return;

    if (!m_serverProcess)
    {
        m_serverProcess = new QProcess(this);
        configureHiddenConsoleProcess(m_serverProcess);

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"OPENLIST_ADMIN_PASSWORD"_s, u"admin"_s);
        m_serverProcess->setProcessEnvironment(env);
        m_serverProcess->setWorkingDirectory(QFileInfo(m_openlistExePath).absolutePath());

        connect(m_serverProcess, &QProcess::started, this, [this]()
        {
#ifdef Q_OS_WIN
            if (m_winJobHandle && m_serverProcess)
            {
                const DWORD pid = static_cast<DWORD>(m_serverProcess->processId());
                if (pid != 0)
                {
                    HANDLE hProc = ::OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid);
                    if (hProc)
                    {
                        ::AssignProcessToJobObject(static_cast<HANDLE>(m_winJobHandle), hProc);
                        ::CloseHandle(hProc);
                    }
                }
            }
#endif
        });

        connect(m_serverProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus)
        {
            if (!m_shuttingDown && m_engineState == EngineState::Running)
                setEngineState(EngineState::Failed, tr("云盘引擎意外退出 (代码 %1)").arg(exitCode));
        });
    }

    if (m_serverProcess->state() == QProcess::NotRunning)
        m_serverProcess->start(m_openlistExePath, {u"server"_s, u"--data"_s, m_openlistDataDir});

    m_healthPollAttempts = 0;
    m_healthPollTimer->start();
    pollServerReady();
}

void CloudDriveService::pollServerReady()
{
    ++m_healthPollAttempts;

    QNetworkRequest req(QUrl(m_baseUrl + u"/api/me"_s));
    if (!m_adminToken.isEmpty())
        req.setRawHeader("Authorization", m_adminToken.toUtf8());

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]()
    {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError)
        {
            const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
            if (obj.value(u"code"_s).toInt() == 200)
            {
                m_healthPollTimer->stop();
                setEngineState(EngineState::Running, tr("云盘引擎运行中"));
                fetchStorages();
                schedulePumpQueue();
                return;
            }
        }

        if (m_healthPollAttempts >= MAX_HEALTH_POLL_ATTEMPTS)
        {
            m_healthPollTimer->stop();
            setEngineState(EngineState::Failed, tr("连接本地云盘引擎超时 (%1)").arg(m_baseUrl));
        }
    });
}

void CloudDriveService::setEngineState(const EngineState state, const QString &msg)
{
    m_engineState = state;
    m_engineStatusMsg = msg;
    emit engineStateChanged(state, msg);
}

void CloudDriveService::fetchStorages()
{
    if (m_engineState != EngineState::Running)
        return;

    QNetworkRequest req(QUrl(m_baseUrl + u"/api/admin/storage/list"_s));
    req.setRawHeader("Authorization", m_adminToken.toUtf8());

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]()
    {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (root.value(u"code"_s).toInt() != 200)
            return;

        const QJsonArray arr = root.value(u"data"_s).toObject().value(u"content"_s).toArray();
        QList<CloudStorageMount> mounts;
        mounts.reserve(arr.size());
        for (const QJsonValue &v : arr)
        {
            const QJsonObject item = v.toObject();
            CloudStorageMount m;
            m.id = item.value(u"id"_s).toInt();
            m.mountPath = item.value(u"mount_path"_s).toString();
            m.driver = item.value(u"driver"_s).toString();
            m.status = item.value(u"status"_s).toString();
            m.disabled = item.value(u"disabled"_s).toBool();
            mounts.append(m);
        }
        emit storagesUpdated(mounts);
    });
}

void CloudDriveService::listDirectory(const QString &remotePath, const bool forceRefresh)
{
    const QString normPath = normalizeRemotePath(remotePath);
    if (m_engineState != EngineState::Running)
    {
        emit directoryLoadFailed(normPath, m_engineStatusMsg);
        return;
    }

    QNetworkRequest req(QUrl(m_baseUrl + u"/api/fs/list"_s));
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    req.setRawHeader("Authorization", m_adminToken.toUtf8());

    QJsonObject body;
    body.insert(u"path"_s, normPath);
    body.insert(u"page"_s, 1);
    body.insert(u"per_page"_s, 0);
    body.insert(u"refresh"_s, forceRefresh);

    QNetworkReply *reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, normPath]()
    {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
        {
            emit directoryLoadFailed(normPath, reply->errorString());
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const int code = root.value(u"code"_s).toInt();
        if (code != 200)
        {
            emit directoryLoadFailed(normPath, root.value(u"message"_s).toString(tr("读取目录失败")));
            return;
        }

        const QJsonObject data = root.value(u"data"_s).toObject();
        const QString provider = data.value(u"provider"_s).toString();
        const QJsonArray content = data.value(u"content"_s).toArray();

        QList<CloudEntry> entries;
        entries.reserve(content.size());
        for (const QJsonValue &v : content)
        {
            const QJsonObject obj = v.toObject();
            CloudEntry e;
            e.name = obj.value(u"name"_s).toString();
            e.fullPath = joinRemotePath(normPath, e.name);
            e.size = static_cast<qint64>(obj.value(u"size"_s).toDouble(0));
            e.isDir = obj.value(u"is_dir"_s).toBool();
            e.sign = obj.value(u"sign"_s).toString();
            e.provider = provider;

            const QString modIso = obj.value(u"modified"_s).toString();
            const QDateTime dt = QDateTime::fromString(modIso, Qt::ISODate);
            e.modified = dt.isValid() ? dt.toLocalTime().toString(u"yyyy-MM-dd HH:mm"_s) : modIso;

            entries.append(e);
        }

        std::sort(entries.begin(), entries.end(), [](const CloudEntry &a, const CloudEntry &b)
        {
            if (a.isDir != b.isDir)
                return a.isDir > b.isDir;
            return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
        });

        emit directoryLoaded(normPath, entries, provider);
    });
}

void CloudDriveService::enqueueDownload(const CloudEntry &entry, const QString &saveDir)
{
    if (entry.isDir)
    {
        const QString subDir = QDir(saveDir).filePath(entry.name);
        QDir().mkpath(subDir);
        enqueueFolderRecursive(entry.fullPath, subDir);
        return;
    }

    for (const CloudDownloadTask &existing : m_tasks)
    {
        if (existing.remotePath == entry.fullPath
            && (existing.state == CloudDownloadTask::State::Queued || existing.state == CloudDownloadTask::State::Downloading))
        {
            return;
        }
    }

    QDir().mkpath(saveDir);

    CloudDownloadTask task;
    task.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    task.name = entry.name;
    task.remotePath = entry.fullPath;
    task.localPath = uniqueLocalFilePath(saveDir, entry.name);
    task.provider = entry.provider;
    task.sign = entry.sign;
    task.totalBytes = entry.size;
    task.state = CloudDownloadTask::State::Queued;

    m_tasks.prepend(task);
    saveTasksToDisk();
    emit tasksUpdated();
    schedulePumpQueue();
}

void CloudDriveService::enqueueFolderRecursive(const QString &remoteDirPath, const QString &localDirPath)
{
    if (m_engineState != EngineState::Running)
        return;

    QNetworkRequest req(QUrl(m_baseUrl + u"/api/fs/list"_s));
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    req.setRawHeader("Authorization", m_adminToken.toUtf8());

    QJsonObject body;
    body.insert(u"path"_s, normalizeRemotePath(remoteDirPath));
    body.insert(u"page"_s, 1);
    body.insert(u"per_page"_s, 0);
    body.insert(u"refresh"_s, false);

    QNetworkReply *reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, remoteDirPath, localDirPath]()
    {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (root.value(u"code"_s).toInt() != 200)
            return;

        const QJsonObject data = root.value(u"data"_s).toObject();
        const QString provider = data.value(u"provider"_s).toString();
        const QJsonArray content = data.value(u"content"_s).toArray();

        for (const QJsonValue &v : content)
        {
            const QJsonObject obj = v.toObject();
            CloudEntry child;
            child.name = obj.value(u"name"_s).toString();
            child.fullPath = joinRemotePath(remoteDirPath, child.name);
            child.size = static_cast<qint64>(obj.value(u"size"_s).toDouble(0));
            child.isDir = obj.value(u"is_dir"_s).toBool();
            child.sign = obj.value(u"sign"_s).toString();
            child.provider = provider;

            if (child.isDir)
            {
                const QString childLocalDir = QDir(localDirPath).filePath(child.name);
                QDir().mkpath(childLocalDir);
                enqueueFolderRecursive(child.fullPath, childLocalDir);
            }
            else
            {
                enqueueDownload(child, localDirPath);
            }
        }
    });
}

void CloudDriveService::pauseTask(const QString &taskId)
{
    const int idx = findTaskIndex(taskId);
    if (idx < 0)
        return;

    CloudDownloadTask &task = m_tasks[idx];
    if (task.state != CloudDownloadTask::State::Downloading && task.state != CloudDownloadTask::State::Queued)
        return;

    cleanupActiveTransfer(taskId, true);
    task.state = CloudDownloadTask::State::Paused;
    task.speedBytesPerSec = 0;

    saveTasksToDisk();
    emit tasksUpdated();
    emit activeCountChanged(activeDownloadCount());
    schedulePumpQueue();
}

void CloudDriveService::resumeTask(const QString &taskId)
{
    const int idx = findTaskIndex(taskId);
    if (idx < 0)
        return;

    CloudDownloadTask &task = m_tasks[idx];
    if (task.state == CloudDownloadTask::State::Completed || task.state == CloudDownloadTask::State::Downloading)
        return;

    task.state = CloudDownloadTask::State::Queued;
    task.errorText.clear();
    saveTasksToDisk();
    emit tasksUpdated();
    schedulePumpQueue();
}

void CloudDriveService::removeTask(const QString &taskId, const bool deleteTempFile)
{
    const int idx = findTaskIndex(taskId);
    if (idx < 0)
        return;

    const QString partPath = m_tasks[idx].localPath + u".qbtpart"_s;
    const bool isCompleted = (m_tasks[idx].state == CloudDownloadTask::State::Completed);

    cleanupActiveTransfer(taskId, true);
    m_tasks.removeAt(idx);

    if (deleteTempFile && !isCompleted && QFileInfo::exists(partPath))
        QFile::remove(partPath);

    saveTasksToDisk();
    emit tasksUpdated();
    emit activeCountChanged(activeDownloadCount());
    schedulePumpQueue();
}

void CloudDriveService::clearCompletedTasks()
{
    m_tasks.removeIf([](const CloudDownloadTask &t)
    {
        return t.state == CloudDownloadTask::State::Completed;
    });
    saveTasksToDisk();
    emit tasksUpdated();
}

int CloudDriveService::activeDownloadCount() const
{
    int count = 0;
    for (const CloudDownloadTask &t : m_tasks)
    {
        if (t.state == CloudDownloadTask::State::Downloading || t.state == CloudDownloadTask::State::Queued)
            ++count;
    }
    return count;
}

void CloudDriveService::schedulePumpQueue()
{
    if (m_shuttingDown || m_engineState != EngineState::Running)
        return;

    while (m_activeTransfers.size() < MAX_CONCURRENT_DOWNLOADS)
    {
        int nextIdx = -1;
        for (int i = 0; i < m_tasks.size(); ++i)
        {
            if (m_tasks[i].state == CloudDownloadTask::State::Queued)
            {
                nextIdx = i;
                break;
            }
        }
        if (nextIdx < 0)
            break;

        startTaskTransfer(nextIdx);
    }

    emit activeCountChanged(activeDownloadCount());
}

void CloudDriveService::startTaskTransfer(const int taskIndex)
{
    CloudDownloadTask &task = m_tasks[taskIndex];
    task.state = CloudDownloadTask::State::Downloading;
    task.errorText.clear();
    task.speedBytesPerSec = 0;

    const QString taskId = task.id;
    const QString remotePath = task.remotePath;
    m_activeTransfers.insert(taskId, ActiveTransfer {});
    emit tasksUpdated();

    // Refresh sign and metadata via /api/fs/get so paused tasks resumed hours later never fail with expired links
    QNetworkRequest metaReq(QUrl(m_baseUrl + u"/api/fs/get"_s));
    metaReq.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    metaReq.setRawHeader("Authorization", m_adminToken.toUtf8());

    QJsonObject body;
    body.insert(u"path"_s, remotePath);

    QNetworkReply *metaReply = m_nam->post(metaReq, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(metaReply, &QNetworkReply::finished, this, [this, metaReply, taskId]()
    {
        metaReply->deleteLater();
        const int idx = findTaskIndex(taskId);
        if (idx < 0 || !m_activeTransfers.contains(taskId))
            return;

        QString freshSign = m_tasks[idx].sign;
        QString provider = m_tasks[idx].provider;
        qint64 remoteSize = m_tasks[idx].totalBytes;

        if (metaReply->error() == QNetworkReply::NoError)
        {
            const QJsonObject root = QJsonDocument::fromJson(metaReply->readAll()).object();
            if (root.value(u"code"_s).toInt() == 200)
            {
                const QJsonObject data = root.value(u"data"_s).toObject();
                freshSign = data.value(u"sign"_s).toString(freshSign);
                provider = data.value(u"provider"_s).toString(provider);
                const qint64 sz = static_cast<qint64>(data.value(u"size"_s).toDouble(0));
                if (sz > 0)
                    remoteSize = sz;
            }
            else
            {
                cleanupActiveTransfer(taskId, true);
                m_tasks[idx].state = CloudDownloadTask::State::Failed;
                m_tasks[idx].errorText = root.value(u"message"_s).toString(tr("获取文件链接失败"));
                saveTasksToDisk();
                emit tasksUpdated();
                schedulePumpQueue();
                return;
            }
        }

        beginHttpStream(taskId, freshSign, provider, remoteSize);
    });
}

void CloudDriveService::beginHttpStream(const QString &taskId, const QString &sign, const QString &provider, const qint64 remoteSize)
{
    const int idx = findTaskIndex(taskId);
    if (idx < 0 || !m_activeTransfers.contains(taskId))
        return;

    CloudDownloadTask &task = m_tasks[idx];
    task.sign = sign;
    task.provider = provider;
    if (remoteSize > 0)
        task.totalBytes = remoteSize;

    const QString partPath = task.localPath + u".qbtpart"_s;
    QDir().mkpath(QFileInfo(partPath).absolutePath());

    auto *partFile = new QFile(partPath);
    qint64 existingBytes = partFile->exists() ? partFile->size() : 0;
    if (task.totalBytes > 0 && existingBytes > task.totalBytes)
        existingBytes = 0;

    const QIODevice::OpenMode mode = (existingBytes > 0)
        ? (QIODevice::ReadWrite | QIODevice::Append)
        : (QIODevice::WriteOnly | QIODevice::Truncate);

    if (!partFile->open(mode))
    {
        delete partFile;
        cleanupActiveTransfer(taskId, false);
        task.state = CloudDownloadTask::State::Failed;
        task.errorText = tr("无法创建本地临时文件");
        saveTasksToDisk();
        emit tasksUpdated();
        schedulePumpQueue();
        return;
    }

    task.downloadedBytes = existingBytes;

    const QUrl downloadUrl(buildDirectDownloadUrl(task.remotePath, sign));
    QNetworkRequest req(downloadUrl);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    if (provider.contains(u"baidu"_s, Qt::CaseInsensitive))
        req.setHeader(QNetworkRequest::UserAgentHeader, u"pan.baidu.com"_s);
    else
        req.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0 (Windows NT 10.0; Win64; x64) qBittorrent-Enhanced/5.3"_s);

    if (existingBytes > 0)
        req.setRawHeader("Range", u"bytes=%1-"_s.arg(existingBytes).toUtf8());

    QNetworkReply *reply = m_nam->get(req);
    reply->setReadBufferSize(4 * 1024 * 1024);

    ActiveTransfer &transfer = m_activeTransfers[taskId];
    transfer.reply = reply;
    transfer.partFile = partFile;
    transfer.resumeOffset = existingBytes;
    transfer.bytesSinceLastTick = 0;
    transfer.headersChecked = false;

    connect(reply, &QNetworkReply::readyRead, this, [this, taskId]()
    {
        if (!m_activeTransfers.contains(taskId))
            return;

        ActiveTransfer &trf = m_activeTransfers[taskId];
        const int tIdx = findTaskIndex(taskId);
        if (tIdx < 0 || !trf.reply || !trf.partFile)
            return;

        if (!trf.headersChecked)
        {
            trf.headersChecked = true;
            const int httpStatus = trf.reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (trf.resumeOffset > 0 && httpStatus == 200)
            {
                // Upstream did not honor Range; restart file cleanly from offset 0
                trf.partFile->resize(0);
                trf.partFile->seek(0);
                trf.resumeOffset = 0;
                m_tasks[tIdx].downloadedBytes = 0;
            }
            if (m_tasks[tIdx].totalBytes <= 0)
            {
                const qint64 contentLen = trf.reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
                if (contentLen > 0)
                    m_tasks[tIdx].totalBytes = trf.resumeOffset + contentLen;
            }
        }

        const QByteArray chunk = trf.reply->readAll();
        if (!chunk.isEmpty())
        {
            const qint64 written = trf.partFile->write(chunk);
            if (written > 0)
            {
                m_tasks[tIdx].downloadedBytes += written;
                trf.bytesSinceLastTick += written;
            }
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, taskId]()
    {
        if (!m_activeTransfers.contains(taskId))
            return;

        ActiveTransfer trf = m_activeTransfers.value(taskId);
        const int tIdx = findTaskIndex(taskId);
        if (tIdx < 0)
        {
            cleanupActiveTransfer(taskId, true);
            return;
        }

        const int httpStatus = trf.reply ? trf.reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() : 0;
        const QNetworkReply::NetworkError netErr = trf.reply ? trf.reply->error() : QNetworkReply::OperationCanceledError;
        const QString errStr = trf.reply ? trf.reply->errorString() : QString();

        if (netErr == QNetworkReply::NoError && (httpStatus < 400))
        {
            if (trf.reply && trf.partFile)
            {
                const QByteArray rem = trf.reply->readAll();
                if (!rem.isEmpty())
                {
                    const qint64 w = trf.partFile->write(rem);
                    if (w > 0)
                        m_tasks[tIdx].downloadedBytes += w;
                }
                trf.partFile->flush();
                trf.partFile->close();
            }

            const QString finalPath = m_tasks[tIdx].localPath;
            const QString partFilePath = finalPath + u".qbtpart"_s;
            if (QFileInfo::exists(finalPath))
                QFile::remove(finalPath);
            QFile::rename(partFilePath, finalPath);

            cleanupActiveTransfer(taskId, false);
            if (m_tasks[tIdx].totalBytes <= 0)
                m_tasks[tIdx].totalBytes = m_tasks[tIdx].downloadedBytes;
            m_tasks[tIdx].downloadedBytes = m_tasks[tIdx].totalBytes;
            m_tasks[tIdx].speedBytesPerSec = 0;
            m_tasks[tIdx].state = CloudDownloadTask::State::Completed;
            LogMsg(tr("云盘文件下载完成：“%1”").arg(m_tasks[tIdx].name));
        }
        else if (netErr != QNetworkReply::OperationCanceledError)
        {
            cleanupActiveTransfer(taskId, true);
            m_tasks[tIdx].speedBytesPerSec = 0;
            m_tasks[tIdx].state = CloudDownloadTask::State::Failed;
            m_tasks[tIdx].errorText = (httpStatus >= 400)
                ? tr("HTTP %1: %2").arg(httpStatus).arg(errStr)
                : errStr;
        }
        else
        {
            cleanupActiveTransfer(taskId, true);
        }

        saveTasksToDisk();
        emit tasksUpdated();
        schedulePumpQueue();
    });
}

void CloudDriveService::cleanupActiveTransfer(const QString &taskId, const bool closeFile)
{
    if (!m_activeTransfers.contains(taskId))
        return;

    ActiveTransfer trf = m_activeTransfers.take(taskId);
    if (trf.reply)
    {
        trf.reply->disconnect(this);
        if (trf.reply->isRunning())
            trf.reply->abort();
        trf.reply->deleteLater();
    }
    if (trf.partFile)
    {
        if (closeFile && trf.partFile->isOpen())
        {
            trf.partFile->flush();
            trf.partFile->close();
        }
        delete trf.partFile;
    }
}

void CloudDriveService::onSpeedTimerTick()
{
    if (m_activeTransfers.isEmpty())
        return;

    for (auto it = m_activeTransfers.begin(); it != m_activeTransfers.end(); ++it)
    {
        const int idx = findTaskIndex(it.key());
        if (idx >= 0)
            m_tasks[idx].speedBytesPerSec = it.value().bytesSinceLastTick;
        it.value().bytesSinceLastTick = 0;
    }
    emit tasksUpdated();
}

void CloudDriveService::loadTasksFromDisk()
{
    const Path tasksFile = Profile::instance()->location(SpecialFolder::Config) / Path(u"clouddrive_tasks.json"_s);
    QFile f(tasksFile.data());
    if (!f.exists() || !f.open(QIODevice::ReadOnly))
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isArray())
        return;

    const QJsonArray arr = doc.array();
    m_tasks.clear();
    m_tasks.reserve(arr.size());
    for (const QJsonValue &v : arr)
    {
        const QJsonObject o = v.toObject();
        CloudDownloadTask t;
        t.id = o.value(u"id"_s).toString();
        t.name = o.value(u"name"_s).toString();
        t.remotePath = o.value(u"remotePath"_s).toString();
        t.localPath = o.value(u"localPath"_s).toString();
        t.provider = o.value(u"provider"_s).toString();
        t.sign = o.value(u"sign"_s).toString();
        t.totalBytes = static_cast<qint64>(o.value(u"totalBytes"_s).toDouble(0));
        t.downloadedBytes = static_cast<qint64>(o.value(u"downloadedBytes"_s).toDouble(0));
        const int st = o.value(u"state"_s).toInt(static_cast<int>(CloudDownloadTask::State::Paused));
        t.state = static_cast<CloudDownloadTask::State>(st);
        if (t.state == CloudDownloadTask::State::Downloading)
            t.state = CloudDownloadTask::State::Paused;
        t.errorText = o.value(u"errorText"_s).toString();
        if (!t.id.isEmpty() && !t.remotePath.isEmpty())
            m_tasks.append(t);
    }
}

void CloudDriveService::saveTasksToDisk() const
{
    const Path tasksFile = Profile::instance()->location(SpecialFolder::Config) / Path(u"clouddrive_tasks.json"_s);
    QJsonArray arr;
    for (const CloudDownloadTask &t : m_tasks)
    {
        QJsonObject o;
        o.insert(u"id"_s, t.id);
        o.insert(u"name"_s, t.name);
        o.insert(u"remotePath"_s, t.remotePath);
        o.insert(u"localPath"_s, t.localPath);
        o.insert(u"provider"_s, t.provider);
        o.insert(u"sign"_s, t.sign);
        o.insert(u"totalBytes"_s, static_cast<double>(t.totalBytes));
        o.insert(u"downloadedBytes"_s, static_cast<double>(t.downloadedBytes));
        o.insert(u"state"_s, static_cast<int>(t.state));
        o.insert(u"errorText"_s, t.errorText);
        arr.append(o);
    }

    QFile f(tasksFile.data());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        f.close();
    }
}

int CloudDriveService::findTaskIndex(const QString &taskId) const
{
    for (int i = 0; i < m_tasks.size(); ++i)
    {
        if (m_tasks[i].id == taskId)
            return i;
    }
    return -1;
}

QString CloudDriveService::buildDirectDownloadUrl(const QString &remotePath, const QString &sign) const
{
    const QString norm = normalizeRemotePath(remotePath);
    const QStringList segments = norm.split(u'/', Qt::SkipEmptyParts);
    QStringList encodedSegments;
    encodedSegments.reserve(segments.size());
    for (const QString &seg : segments)
        encodedSegments.append(QString::fromUtf8(QUrl::toPercentEncoding(seg)));

    QString url = m_baseUrl + u"/d/"_s + encodedSegments.join(u'/');
    if (!sign.isEmpty())
        url += u"?sign="_s + QString::fromUtf8(QUrl::toPercentEncoding(sign));
    return url;
}
