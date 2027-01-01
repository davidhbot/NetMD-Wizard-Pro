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
#include "ctrackiddlg.h"
#include "cjacktheripper.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QTreeWidget>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace
{
    // application key of NetMD Wizard PRO (https://acoustid.org/new-application).
    // Meant to be shipped with the application; the key of the user never is.
    constexpr const char* ACOUSTID_APP_KEY = "aYGzSYPTI8";

    constexpr const char* ACOUSTID_BASE = "https://api.acoustid.org/v2/";
    constexpr const char* AGENT         = "NetMDWizardPRO/1.0 ( netmd-wizard )";
    constexpr const char* SET_USER_KEY  = "acoustid/user_key";
    constexpr const char* SET_LINKED    = "acoustid/linked";

    constexpr int SAMPLE_SECS    = 120;    // what Chromaprint uses of a track
    constexpr int MD_SECS        = 50;     // fits the memory of the recorder (SP), no second read
    constexpr int MD_SILENCE_MS  = 60000;  // longest silence of the reader, a track takes 10 to 20 s
    constexpr int MIN_SECS       = 7;      // too short to recognise below
    constexpr int PACE_MS        = 400;    // at most 3 requests a second
    constexpr int LINK_POLL_MS   = 4000;
    constexpr double SURE_SCORE  = 0.7;    // ticked from this score on

    constexpr int ERR_BAD_APP_KEY   = 4;
    constexpr int ERR_BAD_USER_KEY  = 6;
    constexpr int ERR_TOO_MANY      = 14;
    constexpr int ERR_NEED_USER_KEY = 21;

    enum Col { COL_NO, COL_OLD, COL_NEW, COL_ALBUM, COL_MATCH, COL_COUNT };

    // the environment overrides are for tests and for people building their own version
    QString setting(const char* env, const char* def)
    {
        const QString s = qEnvironmentVariable(env);
        return s.isEmpty() ? QString(def) : s;
    }
}

CTrackIdDlg::CTrackIdDlg(const c2n::AudioTracks& tracks, CJackTheRipper* ripper, bool withArtist, QWidget* parent,
                         const MdReader& md)
    : QDialog(parent), mTracks(tracks), mpRipper(ripper), mMatches(tracks.size()),
      mMd(md), mMdSamples(tracks.size(), MdSample::MISSING),
      mpMdWatch(new QTimer(this)),
      mpNet(new QNetworkAccessManager(this)), mpLinkTimer(new QTimer(this)), mStopCd(false),
      mAppKey(setting("NETMDWIZ_ACOUSTID_KEY", ACOUSTID_APP_KEY))
{
    setWindowTitle(tr("Recognise the tracks by their sound (AcoustID / MusicBrainz)"));
    resize(1000, 560);

    mpLinkText = new QLabel(this);
    mpLinkText->setWordWrap(true);
    mpLinkText->setTextInteractionFlags(Qt::TextBrowserInteraction);
    mpLinkText->setOpenExternalLinks(true);
    mpLinkButton = new QPushButton(tr("Connect to AcoustID"), this);

    auto* linkRow = new QHBoxLayout;
    linkRow->addWidget(mpLinkText, 1);
    linkRow->addWidget(mpLinkButton);

    mpList = new QTreeWidget(this);
    mpList->setColumnCount(COL_COUNT);
    mpList->setHeaderLabels({tr("#"), tr("Current title"), tr("Recognised title"), tr("Album"), tr("Match")});
    mpList->setRootIsDecorated(false);
    mpList->setAlternatingRowColors(true);
    mpList->header()->setStretchLastSection(false);
    mpList->header()->setSectionResizeMode(COL_NO, QHeaderView::ResizeToContents);
    mpList->header()->setSectionResizeMode(COL_OLD, QHeaderView::Stretch);
    mpList->header()->setSectionResizeMode(COL_NEW, QHeaderView::Stretch);
    mpList->header()->setSectionResizeMode(COL_ALBUM, QHeaderView::Interactive);
    mpList->header()->setSectionResizeMode(COL_MATCH, QHeaderView::ResizeToContents);
    mpList->setColumnWidth(COL_ALBUM, 200);
    for (int i = 0; i < mTracks.size(); i++)
    {
        auto* it = new QTreeWidgetItem(mpList);
        it->setText(COL_NO, QString::number(i + 1));
        it->setText(COL_OLD, mTracks[i].mTitle);
        it->setToolTip(COL_OLD, mTracks[i].mTitle);
        it->setCheckState(COL_NO, Qt::Checked);
    }

    mpStatus   = new QLabel(this);
    mpStatus->setWordWrap(true);
    mpProgress = new QProgressBar(this);
    mpProgress->setRange(0, qMax(1, mTracks.size()));
    mpProgress->setValue(0);
    mpWithArtist = new QCheckBox(tr("Titles as \"Artist - Title\""), this);
    mpWithArtist->setChecked(withArtist);
    mpAll   = new QCheckBox(tr("All tracks"), this);
    mpStart = new QPushButton(this);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    mpApply = buttons->addButton(mMd.mNode.isEmpty() ? tr("Apply to file list") : tr("Write titles to MD"), QDialogButtonBox::AcceptRole);

    auto* runRow = new QHBoxLayout;
    runRow->addWidget(mpAll);
    runRow->addWidget(mpStart);
    runRow->addWidget(mpProgress, 1);
    runRow->addWidget(mpWithArtist);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(linkRow);
    lay->addWidget(mpList, 1);
    lay->addWidget(mpStatus);
    lay->addLayout(runRow);
    lay->addWidget(buttons);

    for (QPushButton* b : findChildren<QPushButton*>())
    {
        b->setAutoDefault(false);
        b->setDefault(false);
    }

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(mpLinkButton, &QPushButton::clicked, this, &CTrackIdDlg::requestLink);
    connect(mpStart, &QPushButton::clicked, this, [this]() {
        if (mRunning)
        {
            stop(tr("Stopped."));
        }
        else
        {
            start();
        }
    });
    connect(mpWithArtist, &QCheckBox::toggled, this, [this]() {
        for (int i = 0; i < mTracks.size(); i++)
        {
            auto* box = qobject_cast<QComboBox*>(mpList->itemWidget(mpList->topLevelItem(i), COL_NEW));
            for (int m = 0; (box != nullptr) && (m < mMatches[i].size()); m++)
            {
                box->setItemText(m, matchTitle(mMatches[i][m]));
            }
        }
    });
    connect(mpAll, &QCheckBox::clicked, this, [this](bool on) {
        for (int i = 0; i < mTracks.size(); i++)
        {
            mpList->topLevelItem(i)->setCheckState(COL_NO, on ? Qt::Checked : Qt::Unchecked);
        }
    });
    connect(mpList, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem*, int col) {
        if (col == COL_NO)
        {
            updateTicks();
        }
    });
    mpMdWatch->setSingleShot(true);
    mpMdWatch->setInterval(MD_SILENCE_MS);
    connect(mpMdWatch, &QTimer::timeout, this, [this]() {
        if (mpMdProc != nullptr)
        {
            mMdError = tr("the recorder doesn't answer. Unplug its USB cable, plug it in again and re-load the MD.");
            mpMdProc->kill();
        }
    });
    mpLinkTimer->setSingleShot(true);
    connect(mpLinkTimer, &QTimer::timeout, this, &CTrackIdDlg::checkLink);

    mpStart->setText(tr("Recognise"));
    mpStart->setEnabled(false);
    mpApply->setEnabled(false);

    QSettings set;
    mUserKey = set.value(SET_USER_KEY).toString();
    mLinked  = !mUserKey.isEmpty() && set.value(SET_LINKED).toBool();

    if (mAppKey.isEmpty())
    {
        showLink(tr("This build has no AcoustID application key, so tracks can't be recognised."), false);
    }
    else if (!QFileInfo::exists(toolPath("fpcalc")))
    {
        showLink(tr("The fingerprint tool is missing: %1").arg(toolPath("fpcalc")), false);
    }
    else if (mLinked)
    {
        ready();
    }
    else if (!mUserKey.isEmpty())
    {
        // link was requested earlier, maybe approved since
        showLink(tr("Checking the AcoustID connection..."), false);
        QTimer::singleShot(0, this, &CTrackIdDlg::checkLink);
    }
    else
    {
        forgetKey();
    }
}

CTrackIdDlg::~CTrackIdDlg()
{
    mRun++;
    if (mpMdProc != nullptr)
    {
        // only when the application quits: done() normally waits for it
        mpMdProc->disconnect(this);
        stopMdReader();
        if (!mpMdProc->waitForFinished(30000))
        {
            mpMdProc->kill();
            mpMdProc->waitForFinished(2000);
        }
    }
    mStopCd = true;
    if (mCdThread.joinable())
    {
        mCdThread.join();
    }
    if (mpProc != nullptr)
    {
        mpProc->disconnect(this);
        mpProc->kill();
        mpProc->waitForFinished(2000);
    }
}

//--------------------------------------------------------------------------
//! @brief      external tool next to the application
//--------------------------------------------------------------------------
QString CTrackIdDlg::toolPath(const QString& name)
{
    const QString dir = QApplication::applicationDirPath();
#if defined Q_OS_WIN
    return dir + "/toolchain/" + name + ".exe";
#elif defined Q_OS_MAC
    return dir + "/" + name;
#else
    for (const QString& p : {dir + "/" + name, "/usr/bin/c2n" + name, "/usr/bin/" + name, "/usr/local/bin/" + name})
    {
        if (QFileInfo::exists(p))
        {
            return p;
        }
    }
    return name;
#endif
}

///////////////////////////////////////////////////////////////////////////
// connection of the user (one time): AcoustID wants a user key for lookups
///////////////////////////////////////////////////////////////////////////

void CTrackIdDlg::showLink(const QString& text, bool button)
{
    mpLinkText->setText(text);
    mpLinkText->setVisible(!text.isEmpty());
    mpLinkButton->setVisible(button);
    mpLinkButton->setEnabled(button);
}

void CTrackIdDlg::forgetKey()
{
    QSettings set;
    set.remove(SET_USER_KEY);
    set.remove(SET_LINKED);
    mUserKey.clear();
    mLinked = false;
    mpStart->setEnabled(false);
    showLink(tr("AcoustID (the service MusicBrainz Picard uses) is free but wants to know its users. "
                "Connect once: your browser opens, sign in there, then press the button that authorises \"NetMD Wizard PRO\". "
                "There is nothing to copy back."), true);
}

void CTrackIdDlg::requestLink()
{
    mpLinkButton->setEnabled(false);
    mpStatus->setText(tr("Asking AcoustID for a connection..."));

    QUrlQuery q;
    q.addQueryItem("format", "json");
    q.addQueryItem("device", "NetMD Wizard PRO");
    post("user/request_link", q.toString(QUrl::FullyEncoded).toUtf8(), QString(),
         [this](int err, int, const QJsonObject& o) {
        const QJsonObject user = o.value("user").toObject();
        const QJsonObject link = user.value("link").toObject();
        const QString key      = user.value("apikey").toString();
        if (err || key.isEmpty())
        {
            mpLinkButton->setEnabled(true);
            return;   // status shows the error
        }

        mUserKey = key;
        mLinked  = false;
        mLinkEnd = QDateTime::fromString(link.value("expires").toString(), Qt::ISODate);
        QSettings set;
        set.setValue(SET_USER_KEY, mUserKey);
        set.setValue(SET_LINKED, false);

        QUrl url(link.value("url").toString());
        if ((url.scheme() != "https") || (url.host() != "acoustid.org"))
        {
            url = QUrl();
        }
        const QString code = link.value("code").toString().toHtmlEscaped();
        const QString page = url.isEmpty() ? QString("https://acoustid.org/link") : url.toString(QUrl::FullyEncoded).toHtmlEscaped();
        showLink(tr("Press the button that authorises \"NetMD Wizard PRO\" on <a href=\"%1\">this page</a> (code <b>%2</b>). "
                    "Signed in first and ended up elsewhere? Open the page again with this link.").arg(page, code), true);
        mpStatus->setText(tr("Waiting for your approval..."));
        if (!url.isEmpty())
        {
            QDesktopServices::openUrl(url);
        }
        mpLinkTimer->start(LINK_POLL_MS);
    });
}

void CTrackIdDlg::checkLink()
{
    if (mUserKey.isEmpty())
    {
        return;
    }
    const QString key = mUserKey;
    QUrlQuery q;
    q.addQueryItem("format", "json");
    post("user/link_status", q.toString(QUrl::FullyEncoded).toUtf8(), key,
         [this, key](int err, int, const QJsonObject& o) {
        if (key != mUserKey)
        {
            return;   // another link was requested meanwhile
        }
        const QJsonObject k = o.value("key").toObject();
        const QString state = k.value("state").toString();

        if (err || state.isEmpty())
        {
            // network trouble: try again while the code is valid
            if (mLinkEnd.isValid() && (QDateTime::currentDateTimeUtc() < mLinkEnd))
            {
                mpLinkTimer->start(3 * LINK_POLL_MS);
            }
            else
            {
                showLink(tr("The AcoustID connection couldn't be checked."), true);
            }
        }
        else if (state == "approved")
        {
            mLinked = true;
            QSettings().setValue(SET_LINKED, true);
            ready();
        }
        else if (state == "pending")
        {
            if (!mLinkEnd.isValid())
            {
                mLinkEnd = QDateTime::fromString(k.value("expires").toString(), Qt::ISODate);
                showLink(tr("The connection is not approved yet: approve it on %1, or connect again.")
                         .arg("<a href=\"https://acoustid.org/link\">acoustid.org/link</a>"), true);
            }
            mpStatus->setText(tr("Waiting for your approval..."));
            mpLinkTimer->start(LINK_POLL_MS);
        }
        else   // declined, expired, revoked, unknown
        {
            forgetKey();
            mpStatus->setText((state == "declined") ? tr("The connection was declined.")
                                                    : tr("The AcoustID connection is no longer valid, please connect again."));
        }
    });
}

//--------------------------------------------------------------------------
//! @brief      POST to AcoustID
//!
//! @param[in]  done  called with AcoustID error (0: ok, -1: no answer),
//!                   HTTP status and answer
//--------------------------------------------------------------------------
void CTrackIdDlg::post(const QString& path, const QByteArray& body, const QString& userKey,
                       std::function<void(int, int, const QJsonObject&)> done)
{
    const qint64 now  = QDateTime::currentMSecsSinceEpoch();
    const qint64 when = qMax(now, mLastReq + PACE_MS);
    mLastReq = when;

    QTimer::singleShot(static_cast<int>(when - now), this, [this, path, body, userKey, done]() {
        QNetworkRequest req(QUrl(setting("NETMDWIZ_ACOUSTID_URL", ACOUSTID_BASE) + path));
        req.setHeader(QNetworkRequest::UserAgentHeader, AGENT);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
        req.setRawHeader("Acoustid-App-Key", mAppKey.toLatin1());
        if (!userKey.isEmpty())
        {
            req.setRawHeader("Acoustid-User-Key", userKey.toLatin1());
        }
        QNetworkReply* reply = mpNet->post(req, body);
        QTimer::singleShot(30000, reply, &QNetworkReply::abort);

        connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
            reply->deleteLater();
            const int http      = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
            int err = 0;
            if (o.value("status").toString() != "ok")
            {
                const QJsonObject e = o.value("error").toObject();
                err = e.value("code").toInt(-1);
                mpStatus->setText(tr("AcoustID error: %1").arg(e.value("message").toString(reply->errorString())));
                qWarning() << "AcoustID error" << err << "HTTP" << http << reply->errorString();
            }
            done(err, http, o);
        });
    });
}

///////////////////////////////////////////////////////////////////////////
// recognition: one track after the other
///////////////////////////////////////////////////////////////////////////

int CTrackIdDlg::trackSecs(int row) const
{
    return static_cast<int>(mTracks[row].mLbCount / CDIO_CD_FRAMES_PER_SEC);
}

void CTrackIdDlg::start()
{
    if (mRunning || !mLinked || (mpMdProc != nullptr))
    {
        return;
    }
    mTodo.clear();
    for (int i = 0; i < mTracks.size(); i++)
    {
        if (ticked(i) && mMatches[i].isEmpty())   // recognised ones are kept
        {
            mTodo.append(i);
        }
    }
    if (mTodo.isEmpty())
    {
        return;
    }
    mpProgress->setRange(0, mTodo.size());
    mRunning = true;
    mRun++;
    mPos = -1;
    mRow = -1;
    mpStart->setText(tr("Stop"));
    mpStart->setEnabled(true);
    mpApply->setEnabled(false);
    if (!mMd.mNode.isEmpty())
    {
        startMdReader();
    }
    next();
}

void CTrackIdDlg::stop(const QString& msg)
{
    mRun++;
    mRunning = false;
    mStopCd  = true;
    mMdWait  = false;
    stopMdReader();
    if (mpProc != nullptr)
    {
        mpProc->disconnect(this);
        mpProc->kill();
        mpProc->deleteLater();
        mpProc = nullptr;
    }
    if ((mRow >= 0) && (mRow < mTracks.size()) && mMatches[mRow].isEmpty())
    {
        mpList->topLevelItem(mRow)->setText(COL_MATCH, QString());
    }
    finishRun();
    mpStatus->setText(msg);
}

bool CTrackIdDlg::ticked(int row) const
{
    return mpList->topLevelItem(row)->checkState(COL_NO) == Qt::Checked;
}

//! connected to AcoustID: the user picks the tracks and starts
void CTrackIdDlg::ready()
{
    showLink(QString(), false);
    updateTicks();
    mpStatus->setText(tr("Tick the tracks to recognise, then click \"Recognise\"."));
}

//! a tick means "recognise this track", then "use its title"
void CTrackIdDlg::updateTicks()
{
    bool all = true, todo = false;
    for (int i = 0; i < mTracks.size(); i++)
    {
        all  = all && ticked(i);
        todo = todo || (ticked(i) && mMatches[i].isEmpty());
    }
    mpAll->setChecked(all);
    if (!mRunning)
    {
        mpStart->setEnabled(mLinked && todo && (mpMdProc == nullptr) && !mClosing);
        mpApply->setEnabled(!mClosing && !titles().join(QString()).isEmpty());
    }
}

void CTrackIdDlg::next()
{
    mPos++;
    mpProgress->setValue(mPos);
    if (mPos >= mTodo.size())
    {
        mRow     = -1;
        mRunning = false;
        finishRun();
        const int found = static_cast<int>(std::count_if(mTodo.cbegin(), mTodo.cend(),
                                           [this](int row) { return !mMatches[row].isEmpty(); }));
        mpStatus->setText(tr("%1 of %2 tracks recognised. Check the titles; only the ticked ones are applied.")
                          .arg(found).arg(mTodo.size()));
        return;
    }
    mRow = mTodo[mPos];

    QTreeWidgetItem* it = mpList->topLevelItem(mRow);
    mpList->scrollToItem(it);
    if (trackSecs(mRow) < MIN_SECS)
    {
        rowDone(tr("too short"));
        return;
    }
    mpStatus->setText(tr("Track %1 of %2: reading the music...").arg(mPos + 1).arg(mTodo.size()));
    it->setText(COL_MATCH, tr("listening..."));
    sample();
}

void CTrackIdDlg::rowDone(const QString& state)
{
    mpList->topLevelItem(mRow)->setText(COL_MATCH, state);
    if (mMatches[mRow].isEmpty())
    {
        mpList->topLevelItem(mRow)->setCheckState(COL_NO, Qt::Unchecked);   // nothing to apply
    }
    // not recursive: a list full of short tracks is fine as well
    const int run = mRun;
    QTimer::singleShot(0, this, [this, run]() {
        if (run == mRun)
        {
            next();
        }
    });
}

void CTrackIdDlg::finishRun()
{
    mpStart->setText(tr("Recognise"));
    updateTicks();
}

//--------------------------------------------------------------------------
//! @brief      get the first two minutes of the track as sample.wav
//--------------------------------------------------------------------------
void CTrackIdDlg::sample()
{
    if (!mMd.mNode.isEmpty())
    {
        sampleMd();
        return;
    }
    QFile::remove(mTmp.filePath("sample.wav"));
    if (mTracks.listType() == c2n::AudioTracks::CD)
    {
        sampleCd();
    }
    else
    {
        sampleFile();
    }
}

void CTrackIdDlg::sampleCd()
{
    // a stopped read ends within a fraction of a second
    mStopCd = true;
    if (mCdThread.joinable())
    {
        mCdThread.join();
    }
    mStopCd = false;

    const int run       = mRun;
    const int track     = mTracks[mRow].mCDTrackNo;
    const QString fName = mTmp.filePath("sample.wav");
    mCdThread = std::thread([this, run, track, fName]() {
        const bool ok = mpRipper->readSample(track, fName, SAMPLE_SECS, mStopCd);
        QMetaObject::invokeMethod(this, [this, run, ok]() {
            if (run != mRun)
            {
                return;
            }
            if (ok)
            {
                fingerprint();
            }
            else
            {
                rowDone(tr("CD read error"));
            }
        }, Qt::QueuedConnection);
    });
}

void CTrackIdDlg::sampleFile()
{
    const c2n::STrackInfo& t = mTracks[mRow];
    QStringList args;
    args << "-v" << "error" << "-nostdin" << "-y";
    if (t.mStartLba > 0)   // cue sheet: many tracks in one file
    {
        args << "-ss" << QString::number(static_cast<double>(t.mStartLba) / CDIO_CD_FRAMES_PER_SEC, 'f', 3);
    }
    args << "-i" << t.mFileName << "-vn" << "-t" << QString::number(qMin(SAMPLE_SECS, trackSecs(mRow)))
         << "-acodec" << "pcm_s16le" << "-ar" << "44100" << "-ac" << "2" << "-f" << "wav" << mTmp.filePath("sample.wav");

    runTool("ffmpeg", args, [this](bool ok, const QByteArray& out) {
        if (ok)
        {
            fingerprint();
        }
        else
        {
            qWarning() << "ffmpeg:" << out;
            rowDone(tr("can't read the file"));
        }
    });
}

//--------------------------------------------------------------------------
//! @brief      tracks of an MD: one helper process reads the start of all of
//!             them into track<n>.wav, the rows follow as they arrive
//--------------------------------------------------------------------------
void CTrackIdDlg::sampleMd()
{
    switch (mMdSamples[mRow])
    {
    case MdSample::READY:
        fingerprint(QString("track%1.wav").arg(mRow));
        break;
    case MdSample::FAILED:
        rowDone(tr("can't read the track"));
        break;
    default:
        mMdWait = true;
        mpStatus->setText(tr("Track %1 of %2: reading the MD, about 10 to 20 seconds a track...").arg(mPos + 1).arg(mTodo.size()));
        break;
    }
}

void CTrackIdDlg::startMdReader()
{
    QJsonArray list;
    mMdJob.clear();
    for (int i : mTodo)
    {
        if (mMdSamples[i] == MdSample::FAILED)
        {
            mMdSamples[i] = MdSample::MISSING;   // another try
        }
        if (mMatches[i].isEmpty() && (mMdSamples[i] == MdSample::MISSING) && (trackSecs(i) >= MIN_SECS))
        {
            QJsonObject t;
            t["track"] = mTracks[i].mCDTrackNo;
            t["out"]   = mTmp.filePath(QString("track%1.wav").arg(i));
            list.append(t);
            mMdJob.append(i);
        }
    }
    if (mMdJob.isEmpty())
    {
        return;
    }

    QJsonObject job;
    job["device"]  = mMd.mDevice;
    job["ffmpeg"]  = toolPath("ffmpeg");
    job["tmpDir"]  = mTmp.path();
    job["seconds"] = MD_SECS;
    job["tracks"]  = list;
    QFile f(mTmp.filePath("job.json"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        f.write(QJsonDocument(job).toJson());
        f.close();
    }

    mMdBuf.clear();
    mMdError.clear();
    mpMdProc = new QProcess(this);
    mpMdProc->setWorkingDirectory(QFileInfo(mMd.mScript).absolutePath());
    connect(mpMdProc, &QProcess::readyReadStandardOutput, this, &CTrackIdDlg::mdOutput);
    connect(mpMdProc, &QProcess::readyReadStandardError, this, [this]() {
        qInfo().noquote() << "md_download:" << QString::fromUtf8(mpMdProc->readAllStandardError()).trimmed();
    });
    connect(mpMdProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &CTrackIdDlg::mdFinished);
    connect(mpMdProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
        {
            mMdError = tr("Can't start %1").arg(mMd.mNode);
            // not from within QProcess::start()
            QTimer::singleShot(0, this, &CTrackIdDlg::mdFinished);
        }
    });
    mpMdWatch->start();
    mpMdProc->start(mMd.mNode, {mMd.mScript, "sample", f.fileName()});
}

//! the helper ends after the track it reads: killed, it would leave the recorder patched
void CTrackIdDlg::stopMdReader()
{
    if ((mpMdProc != nullptr) && (mpMdProc->state() != QProcess::NotRunning))
    {
        mpMdProc->write("stop\n");
    }
}

void CTrackIdDlg::mdOutput()
{
    mpMdWatch->start();
    mMdBuf += mpMdProc->readAllStandardOutput();
    int nl;
    while ((nl = mMdBuf.indexOf('\n')) >= 0)
    {
        const QJsonObject o = QJsonDocument::fromJson(mMdBuf.left(nl)).object();
        mMdBuf.remove(0, nl + 1);
        const QString ev = o.value("ev").toString();
        const int idx    = o.value("index").toInt(-1);
        if (ev == "error")
        {
            mMdError = o.value("msg").toString();
            qWarning().noquote() << "md_download:" << mMdError;
        }
        if (((ev != "done") && (ev != "error")) || (idx < 0) || (idx >= mMdJob.size()))
        {
            continue;
        }
        const int row   = mMdJob[idx];
        mMdSamples[row] = (ev == "done") ? MdSample::READY : MdSample::FAILED;
        if (mMdWait && (row == mRow))
        {
            mMdWait = false;
            sampleMd();
        }
    }
}

void CTrackIdDlg::mdFinished()
{
    if (mpMdProc == nullptr)
    {
        return;
    }
    mdOutput();
    mpMdWatch->stop();
    mpMdProc->deleteLater();
    mpMdProc = nullptr;

    if (mClosing)
    {
        QDialog::done(mResult);
        return;
    }
    if (mMdWait)
    {
        // ended without this track
        stop(tr("The MD can't be read: %1").arg(mMdError.isEmpty() ? tr("the reader stopped") : mMdError));
    }
    else if (!mRunning)
    {
        finishRun();
    }
}

void CTrackIdDlg::done(int result)
{
    if (mpMdProc == nullptr)
    {
        QDialog::done(result);
        return;
    }
    if (mClosing)
    {
        return;
    }
    mClosing = true;
    mResult  = result;
    if (mRunning)
    {
        stop(QString());
    }
    stopMdReader();
    for (QPushButton* b : findChildren<QPushButton*>())
    {
        b->setEnabled(false);
    }
    mpStatus->setText(tr("Releasing the recorder, one moment..."));
}

void CTrackIdDlg::fingerprint(const QString& wav)
{
    // relative name: no trouble with accents in the user's folder name
    runTool("fpcalc", {"-json", "-length", QString::number(SAMPLE_SECS), wav},
            [this](bool ok, const QByteArray& out) {
        const QString print = QJsonDocument::fromJson(out).object().value("fingerprint").toString();
        if (!ok || print.isEmpty())
        {
            qWarning() << "fpcalc:" << out;
            rowDone(tr("no fingerprint"));
            return;
        }
        mpStatus->setText(tr("Track %1 of %2: asking AcoustID...").arg(mPos + 1).arg(mTodo.size()));
        lookup(print);
    });
}

void CTrackIdDlg::runTool(const QString& tool, const QStringList& args, std::function<void(bool, const QByteArray&)> done)
{
    auto* proc = new QProcess(this);
    mpProc = proc;
    proc->setWorkingDirectory(mTmp.path());
    proc->setProcessChannelMode(QProcess::MergedChannels);

    auto end = [this, proc, done](bool ok) {
        if (mpProc != proc)
        {
            return;   // already handled
        }
        mpProc = nullptr;
        proc->deleteLater();
        done(ok, proc->readAll());
    };
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [end](int code, QProcess::ExitStatus st) { end((code == 0) && (st == QProcess::NormalExit)); });
    connect(proc, &QProcess::errorOccurred, this, [end](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
        {
            end(false);
        }
    });
    proc->start(toolPath(tool), args);
}

void CTrackIdDlg::lookup(const QString& print, int retry)
{
    const int run = mRun;
    QByteArray body = "format=json&meta=recordings+releasegroups+sources+usermeta+compress&duration=";
    body += QByteArray::number(trackSecs(mRow)) + "&fingerprint=" + QUrl::toPercentEncoding(print);

    post("lookup", body, mUserKey, [this, run, print, retry](int err, int http, const QJsonObject& o) {
        if (run != mRun)
        {
            return;
        }
        if (err == 0)
        {
            mMatches[mRow] = parseMatches(o, trackSecs(mRow));
            if (mMatches[mRow].isEmpty())
            {
                rowDone(o.value("results").toArray().isEmpty() ? tr("not found") : tr("known, but untitled"));
            }
            else
            {
                fillRow(mRow);
                rowDone(tr("%1 %").arg(qRound(mMatches[mRow].first().mScore * 100)));
            }
            return;
        }

        const QString msg = mpStatus->text();
        if ((err == ERR_BAD_USER_KEY) || (err == ERR_NEED_USER_KEY))
        {
            stop(msg);
            mLinked  = false;
            mLinkEnd = QDateTime();
            mpStart->setEnabled(false);
            checkLink();
        }
        else if (err == ERR_BAD_APP_KEY)
        {
            stop(msg);
        }
        else if (((err == ERR_TOO_MANY) || (err == -1) || (http >= 500)) && (retry < 4))
        {
            mpStatus->setText(tr("AcoustID is busy, retrying..."));
            QTimer::singleShot(1500 << retry, this, [this, run, print, retry]() {
                if (run == mRun)
                {
                    lookup(print, retry + 1);
                }
            });
        }
        else
        {
            stop(msg);
        }
    });
}

//--------------------------------------------------------------------------
//! @brief      recordings of a lookup answer, best first
//!
//! One fingerprint often belongs to several recordings (remasters, wrong
//! submissions): similar length and many submissions win.
//--------------------------------------------------------------------------
QVector<CTrackIdDlg::Match> CTrackIdDlg::parseMatches(const QJsonObject& o, int secs)
{
    QVector<Match> res;
    for (const auto& rv : o.value("results").toArray())
    {
        const QJsonObject r = rv.toObject();
        const double score  = r.value("score").toDouble();
        for (const auto& cv : r.value("recordings").toArray())
        {
            const QJsonObject c = cv.toObject();
            Match m;
            m.mTitle = c.value("title").toString().trimmed();
            m.mScore = score;
            if (m.mTitle.isEmpty())
            {
                continue;
            }
            const QJsonArray artists = c.value("artists").toArray();
            for (int i = 0; i < artists.size(); i++)
            {
                // titles sent in by users (no MusicBrainz recording) have plain names
                const QJsonObject a = artists[i].toObject();
                m.mArtist += a.value("name").toString(artists[i].toString());
                if (i + 1 < artists.size())
                {
                    m.mArtist += a.value("joinphrase").toString(", ");
                }
            }

            // prefer the original album over compilations
            int best = -1;
            for (const auto& gv : c.value("releasegroups").toArray())
            {
                const QJsonObject g = gv.toObject();
                const int v = ((g.value("type").toString() == "Album") ? 1 : 0)
                              + (g.value("secondarytypes").toArray().isEmpty() ? 2 : 0);
                if (v > best)
                {
                    best     = v;
                    m.mAlbum = g.value("title").toString();
                }
            }

            const double len = c.value("duration").toDouble();
            const bool   mb  = !c.value("id").toString().isEmpty();
            m.mRank = score + 0.1 * std::log10(1.0 + qMax(0.0, c.value("sources").toDouble()));
            if ((len > 0) && (std::fabs(len - secs) > 7))
            {
                m.mRank -= 0.3;
            }
            if (!mb)
            {
                m.mRank -= 0.2;   // not checked by MusicBrainz
            }
            res.append(m);
        }
    }
    std::stable_sort(res.begin(), res.end(), [](const Match& a, const Match& b) { return a.mRank > b.mRank; });

    QVector<Match> uniq;
    QSet<QString> seen;
    for (const Match& m : res)
    {
        const QString id = (m.mArtist + '\n' + m.mTitle).toCaseFolded();
        if (!seen.contains(id) && (uniq.size() < 10))
        {
            seen.insert(id);
            uniq.append(m);
        }
    }
    return uniq;
}

QString CTrackIdDlg::matchTitle(const Match& m) const
{
    return (mpWithArtist->isChecked() && !m.mArtist.isEmpty()) ? (m.mArtist + " - " + m.mTitle) : m.mTitle;
}

void CTrackIdDlg::fillRow(int row)
{
    QTreeWidgetItem* it = mpList->topLevelItem(row);
    const QVector<Match>& ms = mMatches[row];

    auto* box = new QComboBox(mpList);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(10);
    for (const Match& m : ms)
    {
        box->addItem(matchTitle(m));
        box->setItemData(box->count() - 1, tr("%1 - %2 (%3)").arg(m.mArtist, m.mTitle, m.mAlbum), Qt::ToolTipRole);
    }
    connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, it, row](int i) {
        if ((i >= 0) && (i < mMatches[row].size()))
        {
            it->setText(COL_ALBUM, mMatches[row][i].mAlbum);
            it->setText(COL_MATCH, tr("%1 %").arg(qRound(mMatches[row][i].mScore * 100)));
        }
    });
    mpList->setItemWidget(it, COL_NEW, box);
    it->setText(COL_ALBUM, ms.first().mAlbum);
    it->setCheckState(COL_NO, (ms.first().mScore >= SURE_SCORE) ? Qt::Checked : Qt::Unchecked);
}

QStringList CTrackIdDlg::titles() const
{
    QStringList res;
    for (int i = 0; i < mTracks.size(); i++)
    {
        QTreeWidgetItem* it = mpList->topLevelItem(i);
        auto* box = qobject_cast<QComboBox*>(mpList->itemWidget(it, COL_NEW));
        const int idx = (box != nullptr) ? box->currentIndex() : -1;
        const bool use = (it->checkState(COL_NO) == Qt::Checked) && (idx >= 0) && (idx < mMatches[i].size());
        res << (use ? matchTitle(mMatches[i][idx]) : QString());
    }
    return res;
}
