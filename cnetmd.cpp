/**
 * Copyright (C) 2021 Jo2003 (olenka.joerg@gmail.com)
 * This file is part of cd2netmd_gui
 *
 * cd2netmd is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * cd2netmd is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 */
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QTextCodec>
#include <iomanip>
#include "cnetmd.h"
#include <QRegularExpression>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include "defines.h"
#include "helpers.h"

CNetMD::CNetMD(QObject *parent)
    : QThread(parent), mCurrJob(NetMDCmd::UNKNWON),
      mpApi(nullptr), mMono(false)
{
    mpApi = new netmd::netmd_pp;

    // calls from the GUI thread (player, info, ...) log into one common
    // stream; the worker thread of each instance (tab) logs into its own
    // file, which is also read for the transfer progress
    {
        static std::ofstream s_common;
        static bool s_init = false;
        if (!s_init)
        {
            s_init = true;
            const QString common = QString("%1/cd2netmd_netmd_%2.log").arg(QDir::tempPath())
                                       .arg(QCoreApplication::applicationPid());
            s_common.open(common.toStdString(), std::ios_base::out | std::ios_base::trunc);
            if (s_common)
            {
                s_common << std::unitbuf;
                netmd::netmd_pp::setLogStream(s_common);
            }
        }
        // remove leftovers (crashed sessions) older than a week
        QDir tmp(QDir::temp());
        for (const auto& fi : tmp.entryInfoList({"cd2netmd_transfer_log_*.tmp", "cd2netmd_netmd_*.log",
                                                 "cd2netmd_audio_decode_*", "netmd_wizard_download_*.json"},
                                                QDir::Files))
        {
            if (fi.lastModified().daysTo(QDateTime::currentDateTime()) > 7)
            {
                QFile::remove(fi.absoluteFilePath());
            }
        }
    }

    mNameFLog  = QString("%1/cd2netmd_transfer_log_%2.tmp").arg(QDir::tempPath()).arg(uniqueTempTag());
    mTReadLog.setInterval(1000);
    mTReadLog.setSingleShot(false);
    mfLog.setFileName(mNameFLog);

    if ((mLogStream = std::ofstream(mNameFLog.toStdString(), std::ios_base::out | std::ios_base::trunc)))
    {
        qInfo() << "Log File / Stream" << mNameFLog << "created.";
        // flush every line: the log must survive a crash
        mLogStream << std::unitbuf;
    }
    else
    {
        qCritical() << "Can't open Log File / Stream";
    }

    if (!mfLog.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qCritical() << "Can't share Log File / Stream";
    }

    connect(&mTReadLog, &QTimer::timeout, this, &CNetMD::extractPercent);
    connect(this, &CNetMD::finished, this, &CNetMD::procEnded);
    connect(this, &CNetMD::titlesDone, this, [this](int errors) { procEnded(false, errors ? -1 : 0); });
}

CNetMD::~CNetMD()
{
    waitForTitles();
    if (mpPollThread != nullptr)
    {
        mpPollThread->wait();
    }
    mTReadLog.stop();
    mfLog.close();

    if (mLogStream)
    {
        mLogStream.close();
    }
    // its content went to the main log after every job
    QFile::remove(mNameFLog);

    if (mpApi != nullptr)
    {
        delete mpApi;
    }
}

void CNetMD::start(NetMDStartup startup)
{
    waitForTitles();
    mLog.clear();
    mCurrJob = startup;
    mTReadLog.start();
    QThread::start();
}

//--------------------------------------------------------------------------
//! @brief      store data, start thread
//!
//! @param[in]  tocData  TOC data for manipulation
//! @param[in]  resetDev reset device after TOC edit
//! @param[in]  mono     mono flag for TOC edit
//--------------------------------------------------------------------------
void CNetMD::start(const TocData& tocData, bool resetDev, bool mono)
{
    waitForTitles();
    mLog.clear();
    mTocData = tocData;
    mCurrJob.mCmd = NetMDCmd::TOC_MANIP;
    mCurrJob.miFirst = resetDev ? 1 : 0;
    mMono = mono;
    mTReadLog.start();
    QThread::start();
}

//--------------------------------------------------------------------------
//! @brief      start title import
//--------------------------------------------------------------------------
void CNetMD::start(const TitleImport& data)
{
    waitForTitles();
    mLog.clear();
    mImport = data;
    mCurrJob.mCmd = NetMDCmd::IMPORT_TITLES;
    mTReadLog.start();
    QThread::start();
}

//--------------------------------------------------------------------------
//! @brief      queue an edited title, start the title job if needed
//!
//! @param[in]  title  the rename job
//--------------------------------------------------------------------------
void CNetMD::queueTitle(const NetMDStartup& title)
{
    {
        QMutexLocker lock(&mTitleMtx);
        mTitleQueue.append(title);
        if (mTitlesRunning)
        {
            return;     // the running job takes it
        }
        mTitlesRunning = true;
    }

    // another short job (e.g. a group was added) or the end of the last title job
    wait();
    mLog.clear();
    mCurrJob = NetMDStartup(NetMDCmd::WRITE_TITLES);
    mTReadLog.start();
    QThread::start();
}

void CNetMD::waitForTitles()
{
    if (mCurrJob.mCmd == NetMDCmd::WRITE_TITLES)
    {
        wait();
    }
}

int CNetMD::writeTitles()
{
    int errors = 0;
    for (;;)
    {
        NetMDStartup t(NetMDCmd::UNKNWON);
        {
            QMutexLocker lock(&mTitleMtx);
            if (mTitleQueue.isEmpty())
            {
                mTitlesRunning = false;
                return errors;
            }
            t = mTitleQueue.takeFirst();
        }

        int ret = -1;
        try
        {
            switch (t.mCmd)
            {
            case NetMDCmd::RENAME_DISC:
                ret = renameDisc(t.msTitle);
                break;
            case NetMDCmd::RENAME_TRACK:
                ret = renameTrack(t.msTrack, t.miFirst - 1);
                break;
            case NetMDCmd::RENAME_GROUP:
                ret = renameGroup(t.msGroup, t.miGroup);
                break;
            default:
                break;
            }
        }
        catch (const std::exception& e)
        {
            qCritical() << "writing a title aborted, exception:" << e.what();
        }
        catch (...)
        {
            qCritical() << "writing a title aborted, unknown exception";
        }

        if (ret < 0)
        {
            qCritical() << "title not written, error:" << ret;
            errors++;
        }
    }
}

//--------------------------------------------------------------------------
//! @brief write imported titles to MD
//--------------------------------------------------------------------------
int CNetMD::importTitles()
{
    qInfo() << "import titles to" << mDevName;
    int errors = 0;

    // like Web MiniDisc Pro: wipe all title info (groups) first
    std::vector<int> gids;
    for (const auto& g : mpApi->groups())
    {
        if (g.mFirst > 0)
        {
            gids.push_back(g.mGid);
        }
    }

    for (auto it = gids.rbegin(); it != gids.rend(); it++)
    {
        if (mpApi->deleteGroup(*it) != netmd::NETMDERR_NO_ERROR)
        {
            qWarning() << "Can't delete group" << *it;
            errors++;
        }
    }

    if (renameDisc(mImport.mDiscTitle) != netmd::NETMDERR_NO_ERROR)
    {
        errors++;
    }

    for (const auto& g : mImport.mGroups)
    {
        if (addGroup(g.mName, g.mFirst, g.mLast) != netmd::NETMDERR_NO_ERROR)
        {
            errors++;
        }
    }

    int done = 0;
    for (const auto& t : mImport.mTracks)
    {
        if (renameTrack(t.second, t.first) != netmd::NETMDERR_NO_ERROR)
        {
            errors++;
        }
        emit progress((++done * 100) / mImport.mTracks.size());
    }

    if (errors)
    {
        qCritical() << errors << "error(s) while importing titles!";
    }

    return errors ? -1 : 0;
}

//--------------------------------------------------------------------------
//! @brief init the NetMD device
//--------------------------------------------------------------------------
void CNetMD::initNetMdDevice()
{
    // set log level for netmd++
    switch(g_LogFilter)
    {
    case c2n::LogLevel::DEBUG:
        mpApi->setLogLevel(netmd::DEBUG);
        break;
    case c2n::LogLevel::INFO:
        mpApi->setLogLevel(netmd::INFO);
        break;
    case c2n::LogLevel::WARN:
        mpApi->setLogLevel(netmd::WARN);
        break;
    case c2n::LogLevel::CRITICAL:
    case c2n::LogLevel::FATAL:
        mpApi->setLogLevel(netmd::CRITICAL);
        break;
    }

    if (mpApi->initDevice() != netmd::NETMDERR_NO_ERROR)
    {
        qWarning() << "Can't open NetMD device"
                   << QString::fromStdString(mpApi->selectedDevice());
    }
    mDevName = QString::fromStdString(mpApi->getDeviceName());
    mCanEject = mpApi->deviceConnected() && mpApi->canEjectDisc();
    mHomebrew = mpApi->deviceConnected() && mpApi->homebrewSupported();
}

//--------------------------------------------------------------------------
//! @brief      list connected NetMD devices
//--------------------------------------------------------------------------
CNetMD::MDDevices CNetMD::listDevices()
{
    MDDevices devs;
    for (const auto& d : mpApi->listDevices())
    {
        devs.append({QString::fromStdString(d.mId), QString::fromStdString(d.mModel), d.mOpen,
                     !d.mOpen && netmd::netmd_pp::deviceInUse(d.mId)});
    }
    return devs;
}

//--------------------------------------------------------------------------
//! @brief      select the device used on next (re)load
//--------------------------------------------------------------------------
void CNetMD::selectDevice(const QString& id)
{
    qInfo() << "Select NetMD device:" << (id.isEmpty() ? QString("<first found>") : id);
    mpApi->selectDevice(id.toStdString());
}

//--------------------------------------------------------------------------
//! @brief      disconnect (release) the device in use
//--------------------------------------------------------------------------
void CNetMD::disconnectDevice()
{
    qInfo() << "Disconnect NetMD device" << mDevName;
    QMutexLocker devLock(&mDevMtx);
    mpApi->closeDevice();
    mDevName.clear();
    mCanEject = false;
    mHomebrew = false;
}

//--------------------------------------------------------------------------
//! @brief      is a device connected / open?
//--------------------------------------------------------------------------
bool CNetMD::deviceConnected() const
{
    return mpApi->deviceConnected();
}

//--------------------------------------------------------------------------
// playback on the device; refused while a job runs
//--------------------------------------------------------------------------
int CNetMD::playerPlay()
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(1500)) return -1;
    int ret = mpApi->play();
    mDevMtx.unlock();
    return ret;
}

int CNetMD::playerPause()
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(1500)) return -1;
    int ret = mpApi->pause();
    mDevMtx.unlock();
    return ret;
}

int CNetMD::playerStop()
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(1500)) return -1;
    int ret = mpApi->stop();
    mDevMtx.unlock();
    return ret;
}

int CNetMD::playerGotoTrack(int track)
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(1500)) return -1;
    int ret = mpApi->gotoTrack(static_cast<uint16_t>(track));
    mDevMtx.unlock();
    return ret;
}

int CNetMD::playerGotoTime(int track, int secs)
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(1500)) return -1;
    int ret = mpApi->gotoTime(static_cast<uint16_t>(track), static_cast<uint8_t>(secs / 3600),
                              static_cast<uint8_t>((secs % 3600) / 60), static_cast<uint8_t>(secs % 60), 0);
    mDevMtx.unlock();
    return ret;
}

QString CNetMD::deviceReport()
{
    if (busy())
    {
        return tr("The recorder is busy, try again when the current job is done.");
    }
    if (!deviceConnected())
    {
        return tr("No recorder connected: press (Re)-load MD first.");
    }
    QMutexLocker devLock(&mDevMtx);
    return QString::fromStdString(mpApi->deviceReport());
}

int CNetMD::playerPosition(int& track, int& secs)
{
    if (busy() || !deviceConnected() || !mDevMtx.tryLock(500)) return -1;
    uint16_t t = 0;
    uint8_t h = 0, m = 0, s = 0, f = 0;
    int ret = mpApi->getPosition(t, h, m, s, f);
    mDevMtx.unlock();
    if (ret == 0)
    {
        track = t;
        secs  = h * 3600 + m * 60 + s;
    }
    return ret;
}

//--------------------------------------------------------------------------
//! @brief      read the recorder state in a background thread
//--------------------------------------------------------------------------
bool CNetMD::pollStatusAsync()
{
    if (busy() || (mpPollThread != nullptr) || !deviceConnected())
    {
        return false;
    }

    mpPollThread = QThread::create([this]() {
        if (!mDevMtx.tryLock())
        {
            return;     // a job just started
        }
        uint16_t op   = 0;
        bool     disc = false;
        int      trk  = -1, secs = -1;
        const int err = mpApi->getOperatingStatus(op, disc);
        if ((err == netmd::NETMDERR_NO_ERROR) && disc)
        {
            uint16_t t = 0;
            uint8_t h = 0, m = 0, s = 0, f = 0;
            if (mpApi->getPosition(t, h, m, s, f) == netmd::NETMDERR_NO_ERROR)
            {
                trk  = t;
                secs = h * 3600 + m * 60 + s;
            }
        }
        mDevMtx.unlock();
        emit devStatus(err, op, disc, trk, secs);
    });
    connect(mpPollThread, &QThread::finished, this, [this]() {
        mpPollThread->deleteLater();
        mpPollThread = nullptr;
    });
    mpPollThread->start();
    return true;
}

//--------------------------------------------------------------------------
//! @brief      get MD disc info
//!
//! @return 0
//--------------------------------------------------------------------------
int CNetMD::getDiscInfo()
{
    using namespace netmd;

    qInfo() << "getting MD disc / device info ...";
    initNetMdDevice();

    if (!mpApi->deviceConnected())
    {
        emit jsonOut(EMPTY_JSON_RESP);
        return 0;
    }
    int i;
    uint16_t tc = 0;

    std::string s;
    std::ostringstream os;
    
    // helper function to clear std::ostringstream
    auto clrOs = [&]()->void{os.clear(); os.str("");};

    // Construct JSON object
    QJsonObject tree;

    if (mpApi->discTitle(s) == NETMDERR_NO_ERROR)
    {
        if (s.empty())
        {
            s = "<untitled>";
        }
        tree.insert("title", mdToUtf8(s.c_str()));
    }
    tree.insert("otf_enc", mpApi->otfEncodeSupported() ? 1 : 0);
    tree.insert("toc_manip", mpApi->tocManipSupported() ? 1 : 0);
    tree.insert("device", mpApi->getDeviceName().c_str());
    tree.insert("sp_upload", mpApi->spUploadSupported() ? 1 : 0);
    tree.insert("pcm2mono", mpApi->pcm2MonoSupported() ? 1 : 0);

    if ((i = mpApi->trackCount()) > -1)
    {
        tree.insert("trk_count", i);
        tc = i;
    }

    if ((i = mpApi->discFlags()) > -1)
    {
        clrOs();
        os << "0x" << std::hex << std::setw(2) << std::setfill('0') << i;
        tree.insert("disc_flags", os.str().c_str());
    }

    DiscCapacity capacity;
    if (mpApi->discCapacity(capacity) == NETMDERR_NO_ERROR)
    {
        tree.insert("t_used", toSec(&capacity.recorded));
        tree.insert("t_total", toSec(&capacity.total));
        tree.insert("t_free", toSec(&capacity.available));
        // Web MiniDisc (netmd-js) time unit: 512 frames per second
        tree.insert("used_frames", toSec(&capacity.recorded) * 512 + capacity.recorded.frame);
    }

    Groups mdGroups = mpApi->groups();
    QJsonArray groups;
    for (const auto& g : mdGroups)
    {
        if (g.mFirst > 0)
        {
            int first = g.mFirst;
            int last  = (g.mLast == -1) ? first : g.mLast;
            QJsonObject group;
            group.insert("name", mdToUtf8(g.mName.c_str()));
            group.insert("first", first);
            group.insert("last", last);
            groups.append(group);
        }
    }
    tree.insert("groups", groups);

    QJsonArray tracks;
    AudioEncoding aenc;
    TrackProtection tprot;
    TrackTime ttime;
    uint8_t channel;

    for(i = 0; i < tc; i++)
    {
        QJsonObject track;
        s = "";
        tprot = TrackProtection::UNKNOWN;
        aenc  = AudioEncoding::UNKNOWN;
        ttime = {0, 0, 0};
        mpApi->trackTitle(i, s);
        mpApi->trackBitRate(i, aenc, channel);
        mpApi->trackFlags(i, tprot);
        mpApi->trackTime(i, ttime);

        // Create JSON track object and add to array
        track.insert("no", i);

        // protection
        clrOs();
        os << tprot;
        track.insert("protect", os.str().c_str());

        // bitrate
        clrOs();
        os << aenc;
        if (channel == 1)
        {
            os << " Mono";
        }
        track.insert("bitrate", os.str().c_str());

        // time
        clrOs();
        os << ttime;
        track.insert("time", os.str().c_str());

        // Web MiniDisc compatible duration (rounded up seconds) and codec
        track.insert("secs", ttime.mMinutes * 60 + ttime.mSeconds + ((ttime.mTenthSecs > 0) ? 1 : 0));
        switch (aenc)
        {
        case AudioEncoding::SP:
            track.insert("codec", (channel == 1) ? "SPM" : "SPS");
            track.insert("kbps", (channel == 1) ? 146 : 292);
            break;
        case AudioEncoding::LP2:
            track.insert("codec", "AT3");
            track.insert("kbps", 132);
            break;
        case AudioEncoding::LP4:
            track.insert("codec", "AT3");
            track.insert("kbps", 66);
            break;
        default:
            track.insert("codec", "");
            break;
        }

        // title
        if (s.empty())
        {
            s = "<untitled>";
        }
        else if (s.find("LP:") == 0)
        {
            s = s.substr(3);
        }

        track.insert("name", mdToUtf8(s.c_str()));
        tracks.append(track);
    }
    tree.insert("tracks", tracks);

    QJsonDocument jdoc(tree);
    QByteArray ba = jdoc.toJson(QJsonDocument::Indented);

    if (ba.isEmpty())
    {
        ba = EMPTY_JSON_RESP;
    }

    emit jsonOut(static_cast<const char*>(ba));
    qInfo() << static_cast<const char*>(ba);

    return 0;
}

//--------------------------------------------------------------------------
//! @brief      wait until the recorder is ready for a track. It still writes
//!             its TOC some time after e.g. an erase; a transfer started then
//!             can hang the recorder (Web MiniDisc waits in the same way).
//!
//! @return     0 -> go on; NETMDERR_NOTREADY / NETMDERR_CANCELLED -> don't send
//--------------------------------------------------------------------------
int CNetMD::waitReady()
{
    static constexpr int MAX_WAIT_MS     = 90000;  // TOC edit: about one minute
    static constexpr int MAX_UNKNOWN_MS  = 3000;   // state we don't know: try the transfer
    static constexpr int POLL_MS         = 500;

    QElapsedTimer total, unknown;
    total.start();
    int ready = 0, last = -1;

    while (total.elapsed() < MAX_WAIT_MS)
    {
        if (mCancelWait)
        {
            return netmd::NETMDERR_CANCELLED;
        }

        uint16_t  op   = 0;
        bool      disc = false;
        const int err  = mpApi->getOperatingStatus(op, disc);
        const int now  = (err == netmd::NETMDERR_NO_ERROR) ? op : err;
        if (now != last)
        {
            qInfo() << "recorder state before transfer:"
                    << ((err == netmd::NETMDERR_NO_ERROR) ? QString("0x%1").arg(op, 4, 16, QChar('0')) : QString("error %1").arg(err))
                    << "after" << total.elapsed() << "ms";
            last = now;
        }

        if (err == netmd::NETMDERR_CMD_FAILED)
        {
            return netmd::NETMDERR_NO_ERROR;    // answers, but can't tell its state
        }

        const bool isReady = (err == netmd::NETMDERR_NO_ERROR) && ((op == 0xc5ff) || (op == 0xffff) || (op == 0xff27));
        const bool isBusy  = (err != netmd::NETMDERR_NO_ERROR) || (op == 0xff23) || (op == 0xff24);

        // twice in a row: the TOC update may start a moment after the command
        ready = isReady ? (ready + 1) : 0;
        if (ready >= 2)
        {
            return netmd::NETMDERR_NO_ERROR;
        }

        if (isReady || isBusy)
        {
            unknown.invalidate();
        }
        else if (!unknown.isValid())
        {
            unknown.start();
        }
        else if (unknown.elapsed() >= MAX_UNKNOWN_MS)
        {
            qWarning() << "unknown recorder state, trying the transfer";
            return netmd::NETMDERR_NO_ERROR;
        }
        QThread::msleep(POLL_MS);
    }

    qCritical() << "recorder not ready after" << total.elapsed() << "ms: nothing sent";
    return netmd::NETMDERR_NOTREADY;
}

//--------------------------------------------------------------------------
//! @brief write audio track to MD
//!
//! @param[in] cmd write command
//! @param[in] fName file name of source file
//! @param[in] title track title
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::writeTrack(const NetMDCmd& cmd, const QString& fName, const QString& title)
{
    qInfo() << "send track:" << title << "file:" << fName << "to" << mDevName;
    int ret = netmd::NETMDERR_NO_ERROR;
    netmd::DiskFormat onTheFlyConvert;


    switch(cmd)
    {
    case NetMDCmd::WRITE_TRACK_LP2:
        onTheFlyConvert = netmd::NETMD_DISKFORMAT_LP2;
        ret = netmd::NETMDERR_NO_ERROR;
        break;
    case NetMDCmd::WRITE_TRACK_LP4:
        onTheFlyConvert = netmd::NETMD_DISKFORMAT_LP4;
        ret = netmd::NETMDERR_NO_ERROR;
        break;
    case NetMDCmd::WRITE_TRACK_SP:
    case NetMDCmd::WRITE_TRACK_SP_PREENC: // patch will be automatically applied
        onTheFlyConvert = netmd::NO_ONTHEFLY_CONVERSION;
        ret = netmd::NETMDERR_NO_ERROR;
        break;
    case NetMDCmd::WRITE_TRACK_SP_MONO:
        // netmd++ applies the PCM to mono patch (or uses native mono upload) itself
        onTheFlyConvert = netmd::NETMD_DISKFORMAT_SP_MONO;
        ret = netmd::NETMDERR_NO_ERROR;
        break;
    default:
        qCritical() << "Wrong command given:" << static_cast<int>(cmd);
        ret = netmd::NETMDERR_OTHER;
        break;
    }

    if (ret == netmd::NETMDERR_NO_ERROR)
    {
        ret = waitReady();
    }

    if (ret == netmd::NETMDERR_NO_ERROR)
    {
        ret = mpApi->sendAudioFile(fName.toStdString(),
                                   static_cast<const char*>(utf8ToMd(title)),
                                   onTheFlyConvert);
    }

    return ret;
}

//--------------------------------------------------------------------------
//! @brief add MD group
//!
//! @param[in] name group name
//! @param[in] first first track in group
//! @param[in] last last track in group
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::addGroup(const QString& name, int first, int last)
{
    qInfo() << "add group" << name << "first track:" << first << "last track:" << last << "to" << mDevName;
    return mpApi->createGroup(static_cast<const char*>(utf8ToMd(name)), first, last);
}

//--------------------------------------------------------------------------
//! @brief rename MD
//!
//! @param[in] name new MD name
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::renameDisc(const QString& name)
{
    qInfo() << "rename MD to" << name << "on" << mDevName;
    return mpApi->setDiscTitle(static_cast<const char*>(utf8ToMd(name)));
}

//--------------------------------------------------------------------------
//! @brief rename MD track
//!
//! @param[in] name new MD track name
//! @param[in] trackNo track number
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::renameTrack(const QString& name, int trackNo)
{
    qInfo() << "rename track" << trackNo << "to" << name << "on" << mDevName;
    return mpApi->setTrackTitle(trackNo, static_cast<const char*>(utf8ToMd(name)));
}

//--------------------------------------------------------------------------
//! @brief rename MD group
//!
//! @param[in] name new MD group name
//! @param[in] groupNo group number
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::renameGroup(const QString& name, int groupNo)
{
    qInfo() << "rename group" << groupNo << "to" << name << "on" << mDevName;
    return mpApi->setGroupTitle(groupNo, static_cast<const char*>(utf8ToMd(name)));
}

//--------------------------------------------------------------------------
//! @brief      erase disc
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::eraseDisc()
{
    qInfo() << "erase disc on" << mDevName;
    return mpApi->eraseDisc();
}

//--------------------------------------------------------------------------
//! @brief delete MD group
//!
//! @param[in] groupNo group number
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::delGroup(int groupNo)
{
    qInfo() << "delete group" << groupNo << "on" << mDevName;
    return mpApi->deleteGroup(groupNo);
}

//--------------------------------------------------------------------------
//! @brief delete MD track
//!
//! @param[in] trackNo track number
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::delTrack(int trackNo)
{
    qInfo() << "delete track" << trackNo << "on" << mDevName;
    return mpApi->deleteTrack(trackNo);
}

//--------------------------------------------------------------------------
//! @brief do TOC manipulation
//!
//! @param[in]  resetDev reset device after TOC edit
//!
//! @return 0 -> success; else -> error
//--------------------------------------------------------------------------
int CNetMD::doTocManip(bool devReset)
{
    CTocManip manip(mpApi);
    return manip.manipulateTOC(mTocData, devReset, mMono);
}

void CNetMD::run()
{
    // this instance's library log (progress is parsed from it)
    netmd::netmd_pp::setThreadLogStream(&mLogStream);

    // a status poll may still talk to the device: wait for it
    QMutexLocker devLock(&mDevMtx);
    try
    {
        runJob();
    }
    catch (const std::exception& e)
    {
        // an unexpected answer of the recorder must not kill the application
        qCritical() << "NetMD job" << static_cast<int>(mCurrJob.mCmd) << "aborted, exception:" << e.what();
        if (mCurrJob.mCmd == NetMDCmd::DISCINFO)
        {
            emit jsonOut(EMPTY_JSON_RESP);
        }
        emit finished(false, -1);
    }
    catch (...)
    {
        qCritical() << "NetMD job" << static_cast<int>(mCurrJob.mCmd) << "aborted, unknown exception";
        if (mCurrJob.mCmd == NetMDCmd::DISCINFO)
        {
            emit jsonOut(EMPTY_JSON_RESP);
        }
        emit finished(false, -1);
    }
    netmd::netmd_pp::setThreadLogStream(nullptr);
}

void CNetMD::runJob()
{
    int ret = 0;

    if (mCurrJob.mCmd == NetMDCmd::WRITE_TITLES)
    {
        // own signal: a title isn't a track transfer
        emit titlesDone(writeTitles());
        return;
    }

    switch(mCurrJob.mCmd)
    {
    case NetMDCmd::DISCINFO:
        ret = getDiscInfo();
        break;

    case NetMDCmd::WRITE_TRACK_SP:
    case NetMDCmd::WRITE_TRACK_SP_MONO:
    case NetMDCmd::WRITE_TRACK_SP_PREENC:
    case NetMDCmd::WRITE_TRACK_LP2:
    case NetMDCmd::WRITE_TRACK_LP4:
        ret = writeTrack(mCurrJob.mCmd, mCurrJob.msTrack, mCurrJob.msTitle);
        break;

    case NetMDCmd::ADD_GROUP:
        ret = addGroup(mCurrJob.msGroup, mCurrJob.miFirst, mCurrJob.miLast);
        break;

    case NetMDCmd::RENAME_DISC:
        ret = renameDisc(mCurrJob.msTitle);
        break;

    case NetMDCmd::RENAME_TRACK:
        ret = renameTrack(mCurrJob.msTrack, mCurrJob.miFirst - 1);
        break;

    case NetMDCmd::RENAME_GROUP:
        ret = renameGroup(mCurrJob.msGroup, mCurrJob.miGroup);
        break;

    case NetMDCmd::ERASE_DISC:
        ret = eraseDisc();
        break;

    case NetMDCmd::DEL_GROUP:
        ret = delGroup(mCurrJob.miGroup);
        break;

    case NetMDCmd::DEL_TRACK:
        ret = delTrack(mCurrJob.miFirst);
        break;

    case NetMDCmd::IMPORT_TITLES:
        ret = importTitles();
        break;

    case NetMDCmd::STOP:
        qInfo() << "send STOP to" << mDevName;
        ret = mpApi->stop();
        break;

    case NetMDCmd::EJECT:
        qInfo() << "send EJECT to" << mDevName;
        ret = mpApi->ejectDisc();
        break;

    case NetMDCmd::TOC_MANIP:
        if (((ret = doTocManip(!!mCurrJob.miFirst)) == 0) && !!mCurrJob.miFirst)
        {
            ret = TOCMANIP_DEV_RESET;
        }
        break;

    default:
        ret = -1;
        break;
    }

    if (ret < 0)
    {
        qCritical() << "libnetmd action returned with error: " << ret;
    }

    if ((mCurrJob.mCmd == NetMDCmd::ERASE_DISC)
        || (mCurrJob.mCmd == NetMDCmd::DEL_TRACK)
        || (mCurrJob.mCmd == NetMDCmd::IMPORT_TITLES)
        || (ret == TOCMANIP_DEV_RESET)) // TOC edit successful, dev reset done
    {
        getDiscInfo();
    }

    qInfo() << "NetMD job" << static_cast<int>(mCurrJob.mCmd) << "done, result:" << ret;
    emit finished(false, ret);
}

bool CNetMD::busy()
{
    return QThread::isRunning();
}

void CNetMD::extractPercent()
{
    if (mfLog.isOpen())
    {
        mLog += QString::fromUtf8(mfLog.readAll());

        // only the progress lines of the library ("... bytes (42%) transferred",
        // "Finalizing TOC: 42%"): a debug log has hex dumps whose text column
        // may show a '%' after a digit
        static const QRegularExpression rx(R"((?:\((\d{1,3})%\) transferred)|(?:Finalizing TOC: (\d{1,3})%))");
        QRegularExpressionMatchIterator it = rx.globalMatch(mLog);
        int percent = -1;
        while (it.hasNext())
        {
            const QRegularExpressionMatch m = it.next();
            percent = (m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).toInt();
        }
        if (percent > -1)
        {
            emit progress(percent);
        }
    }
}

void CNetMD::procEnded(bool, int)
{
    mTReadLog.stop();

    // flush log stream
    mLogStream << std::flush;

    // read all content from log
    if (mfLog.isOpen())
    {
        mLog += QString::fromUtf8(mfLog.readAll());
    }

    if (!mLog.isEmpty())
    {
        qInfo().noquote() << Qt::endl << QString("---- NetMD log %1 ----").arg(mTag) << Qt::endl
                          << static_cast<const char*>(mLog.toUtf8());
    }
}
