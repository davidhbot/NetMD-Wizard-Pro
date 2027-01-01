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
#include <QStringList>
#include <QJsonObject>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QLineEdit;
class QTreeWidget;
class QLabel;
class QCheckBox;
class QComboBox;
class QPushButton;
class QSpinBox;
class QKeyEvent;

//--------------------------------------------------------------------------
//! @brief      find disc / track titles on MusicBrainz:
//!             by track lengths (fuzzy TOC lookup) or by artist / album
//--------------------------------------------------------------------------
class CMusicBrainzDlg : public QDialog
{
    Q_OBJECT

public:
    //! @param secs   track lengths in seconds (0 = unknown)
    //! @param hint   current disc title ("Artist - Album" is split)
    //! @param target what "apply" does (button text)
    CMusicBrainzDlg(const QVector<int>& secs, const QString& hint, const QString& target, QWidget* parent = nullptr);

    //! results besides Accepted / Rejected
    enum Result
    {
        SWITCH_TARGET = 2,   ///< titles for the other list (MD / file list)
        RECOGNISE     = 3,   ///< recognise the tracks by their sound instead
    };

    //! MD and file list both have tracks: let the user choose
    void offerTargets(bool md);

    //! @param possible  false: button disabled
    //! @param tip       tool tip of the button
    void setRecognise(bool possible, const QString& tip);

    QString discTitle() const;   ///< chosen disc title
    QStringList titles() const;  ///< chosen track titles (in order)
    int startTrack() const;      ///< first disc track the titles go to (0-based)

protected:
    void keyPressEvent(QKeyEvent* e) override;

private:
    struct Track
    {
        QString mTitle;
        QString mArtist;
        int     mMs;
    };

    struct Candidate
    {
        QString mId;            ///< release MBID
        QString mTitle;
        QString mArtist;
        QString mInfo;          ///< date, country, format
        int     mMedium = 0;    ///< medium position (1-based)
        int     mMediaCount = 1;
        int     mTrackCount = 0;
        bool    mLoaded = false;
        QVector<Track> mTracks;
    };

    void get(const QString& path, std::function<void(const QJsonObject&)> done, int retry = 0);
    void lookupToc();
    void search();
    void addReleases(const QJsonObject& o, bool withTracks);
    void fillList();
    void startChanged(int first);
    void showCandidate();
    double score(const Candidate& c) const;   ///< mean length difference (s), < 0: unknown
    static QString credit(const QJsonValue& ac);

    QVector<int>          mAllSecs; ///< all disc tracks
    QVector<int>          mSecs;    ///< disc tracks from the start track on
    QVector<Candidate>    mCands;
    QNetworkAccessManager* mpNet;

    qint64                mLastReq = 0;
    int                   mPending = 0;

    QLineEdit*   mpArtist;
    QLineEdit*   mpAlbum;
    QPushButton* mpSearch;
    QPushButton* mpByLength;
    QPushButton* mpRecognise;
    QLabel*      mpTargetLabel;
    QComboBox*   mpTarget;
    QTreeWidget* mpReleases;
    QTreeWidget* mpTracks;
    QLabel*      mpStatus;
    QCheckBox*   mpWithArtist;
    QCheckBox*   mpDiscArtist;
    QCheckBox*   mpSetDisc;
    QSpinBox*    mpStart;
    QPushButton* mpApply;
};
