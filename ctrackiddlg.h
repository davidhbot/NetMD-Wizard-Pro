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
#include <QDialog>
#include <QVector>
#include <QString>
#include <QUrl>
#include <QDateTime>
#include <QTemporaryDir>
#include <QJsonObject>
#include <atomic>
#include <functional>
#include <thread>
#include "defines.h"

class QNetworkAccessManager;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QCheckBox;
class QPushButton;
class QProgressBar;
class QProcess;
class QTimer;
class CJackTheRipper;

//--------------------------------------------------------------------------
//! @brief      recognise each track by its sound: Chromaprint fingerprint
//!             (fpcalc), looked up on AcoustID, which knows the MusicBrainz
//!             recordings. Works for compilations no CD database knows.
//--------------------------------------------------------------------------
class CTrackIdDlg : public QDialog
{
    Q_OBJECT

public:
    //! helper that reads the tracks of an MD (md_download.js)
    struct MdReader
    {
        QString mNode;      ///< Node.js; empty: the tracks are not on an MD
        QString mScript;
        QString mDevice;    ///< USB id of the recorder (which must be closed)
    };

    //! @param tracks      tracks of the file list (CD, files or cue sheet) or of the MD
    //! @param ripper      reads the CD tracks
    //! @param withArtist  titles as "Artist - Title"
    //! @param md          reader for the tracks of an MD
    CTrackIdDlg(const c2n::AudioTracks& tracks, CJackTheRipper* ripper, bool withArtist, QWidget* parent = nullptr,
                const MdReader& md = MdReader());
    ~CTrackIdDlg() override;

    //! chosen titles, one per track (empty: keep the title)
    QStringList titles() const;

    //! the recorder is released before the dialog closes
    void done(int result) override;

private:
    struct Match
    {
        QString mTitle;
        QString mArtist;
        QString mAlbum;
        double  mScore;     ///< AcoustID score, 0 ... 1
        double  mRank;
    };

    void start();
    void stop(const QString& msg);
    void next();
    void sample();
    void sampleCd();
    void sampleFile();
    void sampleMd();
    void startMdReader();
    void stopMdReader();
    void mdOutput();
    void mdFinished();
    void fingerprint(const QString& wav = "sample.wav");
    void lookup(const QString& print, int retry = 0);
    void rowDone(const QString& state);
    void finishRun();
    void ready();
    void updateTicks();
    bool ticked(int row) const;
    void runTool(const QString& tool, const QStringList& args, std::function<void(bool, const QByteArray&)> done);

    void requestLink();
    void checkLink();
    void showLink(const QString& text, bool button);
    void forgetKey();

    void post(const QString& path, const QByteArray& body, const QString& userKey,
              std::function<void(int, int, const QJsonObject&)> done);

    void fillRow(int row);
    QString matchTitle(const Match& m) const;
    int trackSecs(int row) const;
    static QVector<Match> parseMatches(const QJsonObject& o, int secs);
    static QString toolPath(const QString& name);

    c2n::AudioTracks        mTracks;
    CJackTheRipper*         mpRipper;
    QVector<QVector<Match>> mMatches;   ///< per track, best first
    QTemporaryDir           mTmp;

    enum class MdSample { MISSING, READY, FAILED };

    MdReader                mMd;
    QVector<MdSample>       mMdSamples;         ///< per track
    QVector<int>            mMdJob;             ///< tracks of the running helper
    QProcess*               mpMdProc  = nullptr;
    QTimer*                 mpMdWatch;          ///< the recorder doesn't answer any more
    QByteArray              mMdBuf;
    QString                 mMdError;
    bool                    mMdWait   = false;  ///< current track isn't read yet
    bool                    mClosing  = false;
    int                     mResult   = 0;

    QNetworkAccessManager*  mpNet;
    QProcess*               mpProc   = nullptr;
    QTimer*                 mpLinkTimer;
    std::thread             mCdThread;
    std::atomic<bool>       mStopCd;

    QString                 mAppKey;
    QString                 mUserKey;
    bool                    mLinked  = false;  ///< user key is approved
    QDateTime               mLinkEnd;          ///< link code expires

    QVector<int>            mTodo;             ///< ticked tracks of this run
    int                     mPos     = -1;     ///< position in mTodo
    int                     mRow     = -1;     ///< track being recognised
    int                     mRun     = 0;      ///< run number, late answers of older runs are ignored
    bool                    mRunning = false;
    qint64                  mLastReq = 0;

    QTreeWidget*  mpList;
    QLabel*       mpLinkText;
    QPushButton*  mpLinkButton;
    QLabel*       mpStatus;
    QProgressBar* mpProgress;
    QCheckBox*    mpWithArtist;
    QCheckBox*    mpAll;
    QPushButton*  mpStart;
    QPushButton*  mpApply;
};
