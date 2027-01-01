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
#include "cmusicbrainzdlg.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonArray>
#include <QUrl>
#include <QTimer>
#include <QDateTime>
#include <QLineEdit>
#include <QTreeWidget>
#include <QHeaderView>
#include <QLabel>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QSplitter>
#include <QPalette>
#include <QKeyEvent>
#include <QSpinBox>
#include <algorithm>

namespace
{
    // MusicBrainz asks for a meaningful user agent; no personal data in it
    constexpr const char* MB_AGENT = "NetMDWizardPRO/1.0 ( netmd-wizard )";
    constexpr const char* MB_BASE  = "https://musicbrainz.org/ws/2/";
    constexpr int MB_PACE_MS = 1100;   // at most one request a second

    QString mmss(int secs)
    {
        return (secs <= 0) ? QString("-") : QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
    }

    // quote a value for the Lucene search syntax
    QString luceneQuoted(QString s)
    {
        s.replace('\\', "\\\\").replace('"', "\\\"");
        return QString("\"%1\"").arg(s);
    }
}

CMusicBrainzDlg::CMusicBrainzDlg(const QVector<int>& secs, const QString& hint, const QString& target, QWidget* parent)
    : QDialog(parent), mAllSecs(secs), mSecs(secs), mpNet(new QNetworkAccessManager(this))
{
    setWindowTitle(tr("Find titles online (MusicBrainz)"));
    resize(960, 560);

    mpArtist   = new QLineEdit(this);
    mpAlbum    = new QLineEdit(this);
    mpSearch   = new QPushButton(tr("Search"), this);
    mpByLength = new QPushButton(tr("Search by track lengths"), this);
    mpRecognise = new QPushButton(tr("Recognise"), this);
    mpRecognise->setEnabled(false);
    mpTargetLabel = new QLabel(tr("Titles for:"), this);
    mpTarget      = new QComboBox(this);
    mpTarget->addItems({tr("MiniDisc"), tr("File list")});
    mpTargetLabel->hide();
    mpTarget->hide();
    mpArtist->setPlaceholderText(tr("Artist"));
    mpAlbum->setPlaceholderText(tr("Album"));

    const int split = hint.indexOf(" - ");
    if (split > 0)
    {
        mpArtist->setText(hint.left(split).trimmed());
        mpAlbum->setText(hint.mid(split + 3).trimmed());
    }
    else
    {
        mpAlbum->setText(hint.trimmed());
    }

    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(mpTargetLabel);
    searchRow->addWidget(mpTarget);
    searchRow->addWidget(new QLabel(tr("Artist:"), this));
    searchRow->addWidget(mpArtist, 2);
    searchRow->addWidget(new QLabel(tr("Album:"), this));
    searchRow->addWidget(mpAlbum, 3);
    searchRow->addWidget(mpSearch);
    searchRow->addWidget(mpByLength);
    searchRow->addWidget(mpRecognise);

    mpReleases = new QTreeWidget(this);
    mpReleases->setHeaderLabels({tr("Album"), tr("Artist"), tr("Release"), tr("Tracks"), tr("Match")});
    mpReleases->setRootIsDecorated(false);
    mpReleases->setAlternatingRowColors(true);
    mpReleases->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    mpReleases->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    mpReleases->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    mpReleases->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    mpReleases->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    mpReleases->header()->setStretchLastSection(false);

    mpTracks = new QTreeWidget(this);
    mpTracks->setHeaderLabels({tr("#"), tr("Title"), tr("Length"), tr("On disc")});
    mpTracks->setRootIsDecorated(false);
    mpTracks->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    mpTracks->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    mpTracks->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    mpTracks->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    mpTracks->header()->setStretchLastSection(false);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(mpReleases);
    splitter->addWidget(mpTracks);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    mpStatus     = new QLabel(this);
    mpStart = new QSpinBox(this);
    mpStart->setRange(1, qMax(1, secs.size()));
    mpStart->setValue(1);
    mpStart->setToolTip(tr("Disc track that gets the first title of the release: to combine several "
                           "releases on one disc (e.g. album on tracks 1-10, bonus tracks from another release)"));
    mpSetDisc    = new QCheckBox(tr("Set the disc title"), this);
    mpSetDisc->setChecked(true);
    mpDiscArtist = new QCheckBox(tr("Disc title: \"Artist - Album\""), this);
    mpWithArtist = new QCheckBox(tr("Track title: \"Artist - Title\" when the track artist differs (compilations)"), this);
    mpDiscArtist->setChecked(true);
    mpWithArtist->setChecked(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    mpApply = buttons->addButton(target, QDialogButtonBox::AcceptRole);
    mpApply->setEnabled(false);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(searchRow);
    lay->addWidget(splitter, 1);
    lay->addWidget(mpStatus);
    auto* optRow = new QHBoxLayout;
    optRow->addWidget(new QLabel(tr("Titles start at disc track:"), this));
    optRow->addWidget(mpStart);
    optRow->addSpacing(20);
    optRow->addWidget(mpSetDisc);
    optRow->addSpacing(20);
    optRow->addWidget(mpDiscArtist);
    optRow->addStretch(1);
    lay->addLayout(optRow);
    lay->addWidget(mpWithArtist);
    lay->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(mpSearch, &QPushButton::clicked, this, &CMusicBrainzDlg::search);
    connect(mpArtist, &QLineEdit::returnPressed, this, &CMusicBrainzDlg::search);
    connect(mpAlbum, &QLineEdit::returnPressed, this, &CMusicBrainzDlg::search);
    connect(mpByLength, &QPushButton::clicked, this, &CMusicBrainzDlg::lookupToc);
    connect(mpRecognise, &QPushButton::clicked, this, [this]() { done(RECOGNISE); });
    connect(mpTarget, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
        if (i != mpTarget->property("current").toInt())
        {
            done(SWITCH_TARGET);
        }
    });
    connect(mpReleases, &QTreeWidget::currentItemChanged, this, &CMusicBrainzDlg::showCandidate);
    connect(mpWithArtist, &QCheckBox::toggled, this, &CMusicBrainzDlg::showCandidate);
    connect(mpSetDisc, &QCheckBox::toggled, mpDiscArtist, &QCheckBox::setEnabled);
    connect(mpStart, QOverload<int>::of(&QSpinBox::valueChanged), this, &CMusicBrainzDlg::startChanged);

    const bool lengthsKnown = !mSecs.isEmpty() && (mSecs.size() <= 99)
                              && std::all_of(mSecs.cbegin(), mSecs.cend(), [](int s) { return s > 0; });
    mpByLength->setEnabled(lengthsKnown);
    // Enter in a field searches (returnPressed): no default button, or it would
    // search twice / close the dialog
    for (QPushButton* b : findChildren<QPushButton*>())
    {
        b->setAutoDefault(false);
        b->setDefault(false);
    }

    // start right away: by lengths if possible, else by the current title
    if (lengthsKnown)
    {
        QTimer::singleShot(0, this, &CMusicBrainzDlg::lookupToc);
    }
    else if (!hint.trimmed().isEmpty())
    {
        QTimer::singleShot(0, this, &CMusicBrainzDlg::search);
    }
    else
    {
        mpStatus->setText(tr("Enter artist and / or album, then Search."));
    }
}

void CMusicBrainzDlg::offerTargets(bool md)
{
    mpTarget->setCurrentIndex(md ? 0 : 1);
    mpTarget->setProperty("current", md ? 0 : 1);
    mpTargetLabel->show();
    mpTarget->show();
}

void CMusicBrainzDlg::setRecognise(bool possible, const QString& tip)
{
    mpRecognise->setEnabled(possible);
    mpRecognise->setToolTip(tip);
}

//--------------------------------------------------------------------------
//! @brief      GET a MusicBrainz web service path (JSON), paced to one request
//!             a second, retried when the server is busy
//--------------------------------------------------------------------------
void CMusicBrainzDlg::get(const QString& path, std::function<void(const QJsonObject&)> done, int retry)
{
    const qint64 now  = QDateTime::currentMSecsSinceEpoch();
    const qint64 when = qMax(now, mLastReq + MB_PACE_MS);
    mLastReq = when;
    mPending++;

    QTimer::singleShot(static_cast<int>(when - now), this, [this, path, done, retry]() {
        QNetworkRequest req(QUrl(QString(MB_BASE) + path));
        req.setHeader(QNetworkRequest::UserAgentHeader, MB_AGENT);
        req.setRawHeader("Accept", "application/json");
        QNetworkReply* reply = mpNet->get(req);

        connect(reply, &QNetworkReply::finished, this, [this, reply, path, done, retry]() {
            reply->deleteLater();
            mPending--;
            const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();

            if (((http == 503) || (http == 429)) && (retry < 4))
            {
                mpStatus->setText(tr("MusicBrainz is busy, retrying..."));
                mLastReq = QDateTime::currentMSecsSinceEpoch() + 1000;
                get(path, done, retry + 1);
                return;
            }
            if ((reply->error() != QNetworkReply::NoError) && (http != 404))
            {
                mpStatus->setText(tr("MusicBrainz error: %1").arg(o.value("error").toString(reply->errorString())));
                return;
            }
            done(o);
        });
    });
}

//--------------------------------------------------------------------------
//! @brief      fuzzy TOC lookup: the track lengths make a CD table of contents
//--------------------------------------------------------------------------
void CMusicBrainzDlg::lookupToc()
{
    QStringList toc;
    int off = 150;   // first track starts after the 2 s pre-gap
    QStringList offsets;
    for (int s : mSecs)
    {
        offsets << QString::number(off);
        off += s * 75;
    }
    toc << "1" << QString::number(mSecs.size()) << QString::number(off) << offsets;

    mpStatus->setText(tr("Searching by track lengths..."));
    get(QString("discid/-?toc=%1&inc=artist-credits+recordings&cdstubs=no&fmt=json").arg(toc.join('+')),
        [this](const QJsonObject& o) {
            const int before = mCands.size();
            addReleases(o, true);
            fillList();
            if (mCands.size() == before)
            {
                mpStatus->setText(mpRecognise->isEnabled()
                    ? tr("No CD with these track lengths found. Click \"Recognise\" to identify each track by its sound, or try artist / album.")
                    : tr("No CD with these track lengths found. Try artist / album."));
            }
        });
}

//--------------------------------------------------------------------------
//! @brief      text search (artist / album)
//--------------------------------------------------------------------------
void CMusicBrainzDlg::search()
{
    const QString artist = mpArtist->text().trimmed();
    const QString album  = mpAlbum->text().trimmed();
    if (artist.isEmpty() && album.isEmpty())
    {
        return;
    }

    QStringList q;
    if (!album.isEmpty())  q << ("release:" + luceneQuoted(album));
    if (!artist.isEmpty()) q << ("artist:" + luceneQuoted(artist));

    mpStatus->setText(tr("Searching \"%1\"...").arg(QStringList({artist, album}).join(' ').trimmed()));
    get(QString("release?query=%1&limit=40&fmt=json")
            .arg(QString::fromLatin1(QUrl::toPercentEncoding(q.join(" AND ")))),
        [this](const QJsonObject& o) {
            addReleases(o, false);
            fillList();
            if (o.value("releases").toArray().isEmpty())
            {
                mpStatus->setText(tr("Nothing found."));
            }
        });
}

QString CMusicBrainzDlg::credit(const QJsonValue& ac)
{
    QString s;
    for (const auto& c : ac.toArray())
    {
        s += c.toObject().value("name").toString() + c.toObject().value("joinphrase").toString();
    }
    return s;
}

//--------------------------------------------------------------------------
//! @brief      one candidate per medium (disc) of each release
//--------------------------------------------------------------------------
void CMusicBrainzDlg::addReleases(const QJsonObject& o, bool withTracks)
{
    for (const auto& rv : o.value("releases").toArray())
    {
        const QJsonObject r = rv.toObject();
        const QJsonArray media = r.value("media").toArray();

        Candidate c;
        c.mId     = r.value("id").toString();
        c.mTitle  = r.value("title").toString();
        c.mArtist = credit(r.value("artist-credit"));
        c.mMediaCount = qMax(1, media.size());
        const QString date    = r.value("date").toString();
        const QString country = r.value("country").toString();

        for (int m = 0; m < qMax(1, media.size()); m++)
        {
            const QJsonObject md = (m < media.size()) ? media[m].toObject() : QJsonObject();
            Candidate cm = c;
            cm.mMedium     = md.value("position").toInt(m + 1);
            cm.mTrackCount = md.value("track-count").toInt(r.value("track-count").toInt());
            cm.mInfo       = QStringList({date.left(4), country, md.value("format").toString()}).join(' ').simplified();

            if (withTracks)
            {
                for (const auto& tv : md.value("tracks").toArray())
                {
                    const QJsonObject t = tv.toObject();
                    cm.mTracks.append({t.value("title").toString(), credit(t.value("artist-credit")),
                                       t.value("length").toInt()});
                }
                cm.mLoaded = !cm.mTracks.isEmpty();
                // a TOC hit only fits the medium with the same track count
                if (cm.mTracks.size() != mSecs.size())
                {
                    continue;
                }
            }

            const bool known = std::any_of(mCands.cbegin(), mCands.cend(), [&](const Candidate& x) {
                return (x.mId == cm.mId) && (x.mMedium == cm.mMedium);
            });
            if (!known)
            {
                mCands.append(cm);
            }
        }
    }
}

double CMusicBrainzDlg::score(const Candidate& c) const
{
    // release must fit into the disc tracks left (from the start track on)
    if (!c.mLoaded || c.mTracks.isEmpty() || (c.mTracks.size() > mSecs.size()))
    {
        return -1.0;
    }
    double sum = 0;
    int n = 0;
    for (int i = 0; i < c.mTracks.size(); i++)
    {
        if ((mSecs[i] > 0) && (c.mTracks[i].mMs > 0))
        {
            sum += qAbs(mSecs[i] - c.mTracks[i].mMs / 1000.0);
            n++;
        }
    }
    return (n > 0) ? (sum / n) : -1.0;
}

//--------------------------------------------------------------------------
//! @brief      list candidates: best length match first, then same track count
//--------------------------------------------------------------------------
void CMusicBrainzDlg::fillList()
{
    auto rank = [this](const Candidate& c) {
        const double s = score(c);
        // length match first; a release covering fewer tracks ranks a little lower
        if (s >= 0) return s + 0.2 * (mSecs.size() - c.mTracks.size());
        if (c.mTrackCount == mSecs.size()) return 1000.0;
        return (c.mTrackCount < mSecs.size()) ? 1500.0 : 2000.0;
    };
    std::stable_sort(mCands.begin(), mCands.end(), [&](const Candidate& a, const Candidate& b) {
        return rank(a) < rank(b);
    });

    QString curId;
    int curMedium = 0;
    if (QTreeWidgetItem* cur = mpReleases->currentItem())
    {
        const int i = cur->data(0, Qt::UserRole).toInt();
        if ((i >= 0) && (i < mCands.size()))
        {
            curId = cur->data(0, Qt::UserRole + 1).toString();
            curMedium = cur->data(0, Qt::UserRole + 2).toInt();
        }
    }

    mpReleases->blockSignals(true);
    mpReleases->clear();
    QTreeWidgetItem* select = nullptr;
    for (int i = 0; i < mCands.size(); i++)
    {
        const Candidate& c = mCands[i];
        QString album = c.mTitle;
        if (c.mMediaCount > 1)
        {
            album += tr(" (disc %1/%2)").arg(c.mMedium).arg(c.mMediaCount);
        }
        const double s = score(c);
        QString match;
        if (s >= 0)
        {
            match = tr("lengths ±%1 s").arg(s, 0, 'f', 1);
            if (c.mTracks.size() < mSecs.size())
            {
                match += tr(" (%1 of %2)").arg(c.mTracks.size()).arg(mSecs.size());
            }
        }
        else if (c.mTrackCount == mSecs.size())
        {
            match = tr("same track count");
        }

        auto* it = new QTreeWidgetItem({album, c.mArtist, c.mInfo, QString::number(c.mTrackCount), match});
        it->setData(0, Qt::UserRole, i);
        it->setData(0, Qt::UserRole + 1, c.mId);
        it->setData(0, Qt::UserRole + 2, c.mMedium);
        if (c.mTrackCount > mSecs.size())   // doesn't fit
        {
            for (int col = 0; col < 5; col++)
            {
                it->setForeground(col, palette().color(QPalette::Disabled, QPalette::Text));
            }
        }
        mpReleases->addTopLevelItem(it);
        if ((c.mId == curId) && (c.mMedium == curMedium))
        {
            select = it;
        }
    }
    mpReleases->blockSignals(false);

    if (select == nullptr)
    {
        select = mpReleases->topLevelItem(0);
    }
    if (select != nullptr)
    {
        mpReleases->setCurrentItem(select);
        showCandidate();
    }
    if (!mCands.isEmpty() && (mPending == 0))
    {
        mpStatus->setText(tr("%n release(s) found. Pick one and check the titles.", nullptr, mCands.size()));
    }
}

//--------------------------------------------------------------------------
//! @brief      preview the chosen candidate (load its tracks if needed)
//--------------------------------------------------------------------------
void CMusicBrainzDlg::showCandidate()
{
    mpTracks->clear();
    mpApply->setEnabled(false);

    QTreeWidgetItem* cur = mpReleases->currentItem();
    if (cur == nullptr)
    {
        return;
    }
    const int idx = cur->data(0, Qt::UserRole).toInt();
    if ((idx < 0) || (idx >= mCands.size()))
    {
        return;
    }
    const Candidate& c = mCands[idx];

    if (!c.mLoaded)
    {
        mpStatus->setText(tr("Loading tracks of \"%1\"...").arg(c.mTitle));
        const QString id = c.mId;
        get(QString("release/%1?inc=recordings+artist-credits&fmt=json").arg(id), [this, id](const QJsonObject& o) {
            const QJsonArray media = o.value("media").toArray();
            for (auto& cand : mCands)
            {
                if (cand.mId != id) continue;
                for (const auto& mv : media)
                {
                    const QJsonObject md = mv.toObject();
                    if (md.value("position").toInt() != cand.mMedium) continue;
                    cand.mTracks.clear();
                    for (const auto& tv : md.value("tracks").toArray())
                    {
                        const QJsonObject t = tv.toObject();
                        cand.mTracks.append({t.value("title").toString(), credit(t.value("artist-credit")),
                                             t.value("length").toInt()});
                    }
                }
                cand.mLoaded = true;   // even if empty: don't ask again
            }
            fillList();
        });
        return;
    }

    const QColor warn(200, 60, 40);
    const int n = qMax(c.mTracks.size(), mSecs.size());
    for (int i = 0; i < n; i++)
    {
        QString title, len, disc;
        if (i < c.mTracks.size())
        {
            const Track& t = c.mTracks[i];
            title = t.mTitle;
            if (mpWithArtist->isChecked() && !t.mArtist.isEmpty() && (t.mArtist != c.mArtist))
            {
                title = t.mArtist + " - " + title;
            }
            len = mmss(qRound(t.mMs / 1000.0));
        }
        if (i < mSecs.size())
        {
            disc = mmss(mSecs[i]);
        }
        auto* it = new QTreeWidgetItem({QString::number(i + mpStart->value()), title, len, disc});
        const bool off = (i >= c.mTracks.size()) || (i >= mSecs.size())
                         || ((mSecs[i] > 0) && (c.mTracks[i].mMs > 0) && (qAbs(mSecs[i] - c.mTracks[i].mMs / 1000.0) > 5));
        if (off)
        {
            it->setForeground(2, warn);
            it->setForeground(3, warn);
        }
        mpTracks->addTopLevelItem(it);
    }

    const int first = mpStart->value();
    const int used  = qMin(c.mTracks.size(), mSecs.size());
    if (c.mTracks.size() > mSecs.size())
    {
        mpStatus->setText(tr("This release has %1 tracks, the disc %2 from track %3: only the first %4 titles are used.")
                          .arg(c.mTracks.size()).arg(mSecs.size()).arg(first).arg(used));
    }
    else if ((c.mTracks.size() < mSecs.size()) || (first > 1))
    {
        mpStatus->setText(tr("Titles go to disc tracks %1-%2; the other tracks keep their titles.")
                          .arg(first).arg(first + used - 1));
    }
    else if (mPending == 0)
    {
        mpStatus->setText(tr("%n release(s) found. Pick one and check the titles.", nullptr, mCands.size()));
    }
    mpApply->setEnabled(!c.mTracks.isEmpty());
}

//--------------------------------------------------------------------------
//! @brief      Enter searches (fields) and never applies: titles are only
//!             written with the button
//--------------------------------------------------------------------------
void CMusicBrainzDlg::keyPressEvent(QKeyEvent* e)
{
    if ((e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter))
    {
        e->accept();
        return;
    }
    QDialog::keyPressEvent(e);
}

//--------------------------------------------------------------------------
//! @brief      new start track: compare the releases with the tracks from there
//--------------------------------------------------------------------------
void CMusicBrainzDlg::startChanged(int first)
{
    mSecs = mAllSecs.mid(first - 1);
    // a 2nd release on later tracks normally doesn't name the disc
    mpSetDisc->setChecked(first == 1);
    const bool lengthsKnown = !mSecs.isEmpty() && (mSecs.size() <= 99)
                              && std::all_of(mSecs.cbegin(), mSecs.cend(), [](int s) { return s > 0; });
    mpByLength->setEnabled(lengthsKnown);
    fillList();
}

int CMusicBrainzDlg::startTrack() const
{
    return mpStart->value() - 1;
}

QString CMusicBrainzDlg::discTitle() const
{
    QTreeWidgetItem* cur = mpReleases->currentItem();
    const int idx = cur ? cur->data(0, Qt::UserRole).toInt() : -1;
    if ((idx < 0) || (idx >= mCands.size()))
    {
        return QString();
    }
    const Candidate& c = mCands[idx];
    if (!mpSetDisc->isChecked())
    {
        return QString();
    }
    QString t = c.mTitle;
    if (c.mMediaCount > 1)
    {
        t += QString(" (CD %1)").arg(c.mMedium);
    }
    if (mpDiscArtist->isChecked() && !c.mArtist.isEmpty())
    {
        t = c.mArtist + " - " + t;
    }
    return t;
}

QStringList CMusicBrainzDlg::titles() const
{
    QStringList res;
    QTreeWidgetItem* cur = mpReleases->currentItem();
    const int idx = cur ? cur->data(0, Qt::UserRole).toInt() : -1;
    if ((idx < 0) || (idx >= mCands.size()))
    {
        return res;
    }
    const Candidate& c = mCands[idx];
    for (const Track& t : c.mTracks)
    {
        if (mpWithArtist->isChecked() && !t.mArtist.isEmpty() && (t.mArtist != c.mArtist))
        {
            res << (t.mArtist + " - " + t.mTitle);
        }
        else
        {
            res << t.mTitle;
        }
    }
    return res;
}
