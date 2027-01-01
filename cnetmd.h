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
#pragma once
#include <QThread>
#include <QMutex>
#include <atomic>
#include <QFile>
#include <cstdio>
#include <QTimer>
#include <QByteArray>
#include <QVector>
#include <netmd++.h>
#include <fstream>
#include "ctocmanip.h"

//------------------------------------------------------------------------------
//! @brief      This class describes net md handling.
//------------------------------------------------------------------------------
class CNetMD : public QThread
{
    Q_OBJECT
public:
    static constexpr const char* EMPTY_JSON_RESP = R"({
    "device": "unknown",
    "disc_flags": "0x00",
    "groups": [],
    "otf_enc": 0,
    "sp_upload": 0,
    "toc_manip": 0,
    "pcm2mono": 0,
    "t_free": 0,
    "t_total": 0,
    "t_used": 0,
    "title": "No disc / NetMD device found!",
    "tracks": [],
    "trk_count": 0
})";

    /// special marker for TOC edit done + device reset done
    static constexpr int TOCMANIP_DEV_RESET = 999;

    using TocData = CTocManip::TitleVector;

    /// a connected NetMD device
    struct MDDevice
    {
        QString mId;    ///< unique id (USB bus + port path)
        QString mModel; ///< model name
        bool    mOpen;  ///< device is currently in use
        bool    mOtherTab; ///< device is used by another tab
    };

    /// list of connected NetMD devices
    using MDDevices = QVector<MDDevice>;

    /// titles to be written to the MD (CSV import)
    struct TitleImport
    {
        /// a group to create
        struct Group
        {
            QString mName;  ///< group name
            int     mFirst; ///< first track (1-based)
            int     mLast;  ///< last track (1-based)
        };

        QString mDiscTitle;                   ///< disc title
        QVector<Group> mGroups;               ///< groups to create
        QVector<QPair<int, QString>> mTracks; ///< track no. (0-based) + title
    };

    /// actions to be done on NetMD
    enum class NetMDCmd : uint8_t
    {
        DISCINFO,              ///< get disc info
        WRITE_TRACK_SP,        ///< transfer a track as it is (PCM -> SP, LP2 -> LP2, LP4 -> LP4)
        WRITE_TRACK_LP2,       ///< on the fly transfer / encode PCM -> LP2
        WRITE_TRACK_LP4,       ///< on the fly transfer / encode PCM -> LP4
        WRITE_TRACK_SP_MONO,   ///< PCM transfer, Mono conversion on device through PCM to Mono Patch
        WRITE_TRACK_SP_PREENC, ///< preencoded SP transfer, needs SP upload patch
        ADD_GROUP,             ///< add new group
        RENAME_DISC,           ///< rename MD
        RENAME_TRACK,          ///< rename track
        RENAME_GROUP,          ///< rename group
        DEL_GROUP,             ///< delete group
        ERASE_DISC,            ///< erase disc
        DEL_TRACK,             ///< delete track
        TOC_MANIP,             ///< TOC manipulation
        IMPORT_TITLES,         ///< import disc / group / track titles (CSV import)
        WRITE_TITLES,          ///< write the titles queued by queueTitle()
        STOP,                  ///< stop -> device writes TOC to disc
        EJECT,                 ///< eject -> device writes TOC, then ejects (decks)
        UNKNWON                ///< something different
    };

    //--------------------------------------------------------------------------
    //! @brief      startup data structure
    //--------------------------------------------------------------------------
    struct NetMDStartup
    {
        //----------------------------------------------------------------------
        //! @brief      Constructs a new instance.
        //!
        //! @param[in]  cmd    The command
        //! @param[in]  trk    The trk
        //! @param[in]  title  The title
        //! @param[in]  grp    The group
        //! @param[in]  first  The first
        //! @param[in]  last   The last
        //! @param[in]  group  The group
        //----------------------------------------------------------------------
        NetMDStartup(NetMDCmd cmd, const QString& trk = "",
                     const QString& title = "", const QString& grp = "",
                     int16_t first = -1, int16_t last = -1, int16_t group = -1)
            : mCmd(cmd), msTrack(trk), msTitle(title), msGroup(grp),
              miFirst(first), miLast(last), miGroup(group)
        {}

        NetMDCmd mCmd;      ///< command
        QString  msTrack;   ///< track title 
        QString  msTitle;   ///< disc title
        QString  msGroup;   ///< group title
        int16_t  miFirst;   ///< first track
        int16_t  miLast;    ///< last track
        int16_t  miGroup;   ///< group id
    };

    //--------------------------------------------------------------------------
    //! @brief      Constructs a new instance.
    //!
    //! @param      parent  The parent
    //--------------------------------------------------------------------------
    explicit CNetMD(QObject *parent = nullptr);
    
    //--------------------------------------------------------------------------
    //! @brief      Destroys the object.
    //--------------------------------------------------------------------------
    virtual ~CNetMD();

    //--------------------------------------------------------------------------
    //! @brief      store data, start thread
    //!
    //! @param[in]  startup  The startup structure
    //--------------------------------------------------------------------------
    void start(NetMDStartup startup);

    //--------------------------------------------------------------------------
    //! @brief      store data, start thread
    //!
    //! @param[in]  tocData  TOC data for manipulation
    //! @param[in]  resetDev reset device after TOC edit
    //! @param[in]  mono     mono flag for TOC edit
    //--------------------------------------------------------------------------
    void start(const TocData& tocData, bool resetDev, bool mono = false);

    //--------------------------------------------------------------------------
    //! @brief      start title import (wipes all groups, sets disc title,
    //!             creates groups, renames tracks)
    //!
    //! @param[in]  data  titles to write
    //--------------------------------------------------------------------------
    void start(const TitleImport& data);

    //--------------------------------------------------------------------------
    //! @brief      write one edited title (RENAME_xxx) in the background;
    //!             titles edited meanwhile are queued, none gets lost.
    //!             Ends with titlesDone() instead of finished().
    //!
    //! @param[in]  title  the rename job
    //--------------------------------------------------------------------------
    void queueTitle(const NetMDStartup& title);

    //--------------------------------------------------------------------------
    //! @brief      thread function
    //--------------------------------------------------------------------------
    void run() override;

    /// the job itself (run() catches its exceptions)
    void runJob();

    //--------------------------------------------------------------------------
    //! @brief      is thread running
    //!
    //! @return     true if running (busy)
    //--------------------------------------------------------------------------
    bool busy();

    //--------------------------------------------------------------------------
    //! @brief      list connected NetMD devices (call only if not busy)
    //!
    //! @return     device list
    //--------------------------------------------------------------------------
    MDDevices listDevices();

    //--------------------------------------------------------------------------
    //! @brief      select the device used on next (re)load
    //!
    //! @param[in]  id  device id; empty -> first device found
    //--------------------------------------------------------------------------
    void selectDevice(const QString& id);

    //--------------------------------------------------------------------------
    //! @brief      disconnect (release) the device in use (call only if not busy)
    //--------------------------------------------------------------------------
    void disconnectDevice();

    //--------------------------------------------------------------------------
    //! @brief      is a device connected / open?
    //!
    //! @return     true if so
    //--------------------------------------------------------------------------
    bool deviceConnected() const;
    bool canEject() const { return mCanEject; }

    /// firmware known to the homebrew exploits (track download)
    bool homebrew() const { return mHomebrew; }
    QString currentDeviceId() const { return QString::fromStdString(mpApi->getDeviceId()); }

    /// cancel a running track transfer (thread safe); false clears the request
    void cancelTransfer(bool cancel = true) { mCancelWait = cancel; mpApi->cancelTransfer(cancel); }

    // --- playback on the device (synchronous, only while no job is running)
    int playerPlay();
    int playerPause();
    int playerStop();
    int playerGotoTrack(int track);
    int playerGotoTime(int track, int secs);
    int playerPosition(int& track, int& secs);

    //--------------------------------------------------------------------------
    //! @brief      read the recorder state in a background thread (never while a
    //!             job runs); the result comes with the devStatus() signal
    //!
    //! @return     false if not started (job running, poll running, no device)
    //--------------------------------------------------------------------------
    bool pollStatusAsync();
    QString deviceReport();

    /// name of the workspace (tab): log prefix, thread name
    void setTag(const QString& tag) { mTag = tag; setObjectName(tag); }
    const QString& tag() const { return mTag; }

private slots:
    //--------------------------------------------------------------------------
    //! @brief      the thread ended
    //!
    //! @param[in]  <unnamed>
    //! @param[in]  <unnamed>
    //--------------------------------------------------------------------------
    void procEnded(bool, int);
    
    //--------------------------------------------------------------------------
    //! @brief      extract percent from log
    //--------------------------------------------------------------------------
    void extractPercent();

signals:
    
    //--------------------------------------------------------------------------
    //! @brief      signal json data
    //!
    //! @param[in]  <unnamed>  json data as string
    //--------------------------------------------------------------------------
    void jsonOut(QString);

    //! recorder state: err < 0 -> no answer; opStatus see netmd++ getOperatingStatus();
    //! track (0-based) / secs = -1 if unknown
    void devStatus(int err, int opStatus, bool disc, int track, int secs);
    
    //--------------------------------------------------------------------------
    //! @brief      signal that thread finished
    //!
    //! @param[in]  <unnamed>  false 
    //! @param[in]  <unnamed>  return value of last action
    //--------------------------------------------------------------------------
    void finished(bool, int);

    //--------------------------------------------------------------------------
    //! @brief      all queued titles were written
    //!
    //! @param[in]  errors  number of titles the recorder refused
    //--------------------------------------------------------------------------
    void titlesDone(int errors);
    
    //--------------------------------------------------------------------------
    //! @brief      signal thread progress in percent
    //!
    //! @param[in]  <unnamed>  percent
    //--------------------------------------------------------------------------
    void progress(int);

protected:

    /// a new job must not overwrite the running title job: let it end first
    void waitForTitles();

    /// wait until the recorder is ready for a track (thread); returns 0 or a NetMdErr
    int waitReady();

    /// set by cancelTransfer(), ends waitReady()
    std::atomic<bool> mCancelWait{false};

    /// write all queued titles (thread); returns the number of errors
    int writeTitles();

    //--------------------------------------------------------------------------
    //! @brief init the NetMD device
    //--------------------------------------------------------------------------
    void initNetMdDevice();

    //--------------------------------------------------------------------------
    //! @brief      get MD disc info
    //!
    //! @return 0
    //--------------------------------------------------------------------------
    int getDiscInfo();

    //--------------------------------------------------------------------------
    //! @brief write audio track to MD
    //!
    //! @param[in] cmd write command
    //! @param[in] fName file name of source file
    //! @param[in] title track title
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int writeTrack(const NetMDCmd& cmd, const QString& fName, const QString& title);

    //--------------------------------------------------------------------------
    //! @brief add MD group
    //!
    //! @param[in] name group name
    //! @param[in] first first track in group
    //! @param[in] last last track in group
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int addGroup(const QString& name, int first, int last);

    //--------------------------------------------------------------------------
    //! @brief rename MD
    //!
    //! @param[in] name new MD name
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int renameDisc(const QString& name);

    //--------------------------------------------------------------------------
    //! @brief rename MD track
    //!
    //! @param[in] name new MD track name
    //! @param[in] trackNo track number
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int renameTrack(const QString& name, int trackNo);

    //--------------------------------------------------------------------------
    //! @brief rename MD group
    //!
    //! @param[in] name new MD group name
    //! @param[in] groupNo group number
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int renameGroup(const QString& name, int groupNo);

    //--------------------------------------------------------------------------
    //! @brief      erase disc
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int eraseDisc();

    //--------------------------------------------------------------------------
    //! @brief delete MD group
    //!
    //! @param[in] groupNo group number
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int delGroup(int groupNo);

    //--------------------------------------------------------------------------
    //! @brief delete MD track
    //!
    //! @param[in] trackNo track number
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int delTrack(int trackNo);

    //--------------------------------------------------------------------------
    //! @brief do TOC manipulation
    //!
    //! @param[in]  resetDev reset device after TOC edit
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int doTocManip(bool devReset);

    //--------------------------------------------------------------------------
    //! @brief write imported titles to MD
    //!
    //! @return 0 -> success; else -> error
    //--------------------------------------------------------------------------
    int importTitles();

    //--------------------------------------------------------------------------
    //! @brief netmd_time to time_t
    //!
    //! @param[in] t netmd_time
    //!
    //! @return int
    //--------------------------------------------------------------------------
    static inline int toSec(netmd::NetMdTime* t)
    {
        return (t->hour * 3600) + (t->minute * 60) + t->second;
    }

    /// current job description
    NetMDStartup mCurrJob;

    /// data for TOC manipulation
    TocData mTocData;
    
    /// log file name
    QString mNameFLog;
    QString mTag;
    
    /// log file pointer
    std::ofstream mLogStream;
    
    /// log file
    QFile mfLog;
    
    /// log content
    QString mLog;
    
    /// cyclic log parce trigger
    QTimer mTReadLog;

    /// NetMD device name
    QString mDevName;
    std::atomic_bool mCanEject{false};
    std::atomic_bool mHomebrew{false};

    /// NetMD API
    netmd::netmd_pp* mpApi;

    /// serializes device access of jobs, player commands and the status poll
    QMutex   mDevMtx;
    QThread* mpPollThread = nullptr;

    /// mono flag
    bool mMono;

    /// title import data
    TitleImport mImport;

    /// edited titles waiting for the recorder
    QVector<NetMDStartup> mTitleQueue;
    QMutex mTitleMtx;             ///< protects mTitleQueue and mTitlesRunning
    bool   mTitlesRunning = false; ///< the title job still takes titles from the queue
};
