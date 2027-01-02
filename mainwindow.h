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
#include <QMainWindow>
#include <QTemporaryFile>
#include <QDir>
#include <QLabel>
#include <QMovie>
#include <QProcess>
#include <QHash>
#include <QIcon>
#include <QTimer>
#include <QAbstractButton>
#include "cjacktheripper.h"
#include "ccddb.h"
#include "ccddbentriesdialog.h"
#include "ccditemmodel.h"
#include "cnetmd.h"
#include "cxenc.h"
#include "cmdtreemodel.h"
#include "defines.h"
#include "caboutdialog.h"
#include "settingsdlg.h"
#include "cdaoconfdlg.h"
#include "statuswidget.h"
#include "transfermode.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

//------------------------------------------------------------------------------
//! @brief      This class describes a main window.
//------------------------------------------------------------------------------
class MainWindow : public QMainWindow
{
    Q_OBJECT
    using TransferQueue = c2n::TransferQueue;
    using WorkStep      = c2n::WorkStep;

    enum eDiscFlags
    {
        WRITEABLE  = (1 << 4),
        WRITE_LOCK = (1 << 6)
    };

    enum ePopUp
    {
        INFORMATION,
        WARNING,
        CRITICAL
    };

public:
    //--------------------------------------------------------------------------
    //! @brief      creates the object
    //!
    //! @param      parent  The parent
    //--------------------------------------------------------------------------
    //! @param settings  settings dialog shared by all tabs
    //! @param tag       name of this workspace (tab), used in logs
    MainWindow(SettingsDlg* settings, const QString& tag, QWidget *parent = nullptr);

    /// recorder name + progress, for the tab title
    QString statusText() const;

    /// a job (transfer, download, TOC edit ...) is running
    bool isBusy() const;

    /// recording PC -> MD, as shown in the notification area
    enum class RecState
    {
        NONE,       ///< nothing recorded yet, or stopped by the user
        RECORDING,
        DONE,
        FAILED
    };
    RecState recState() const;
    /// overall progress of the running recording: all tracks, all steps (0 ... 99)
    int recPercent() const;
    /// name of the recorder of this tab
    QString recorderName() const;

    /// workspace name
    const QString& tag() const { return mTag; }

    //--------------------------------------------------------------------------
    //! @brief      Destroys the object.
    //--------------------------------------------------------------------------
    ~MainWindow();

    //--------------------------------------------------------------------------
    //! @brief      get ms value for CDDA block count
    //!
    //! @param      blonks  CDDA block count
    //!
    //! @return     time in milliseconds
    //--------------------------------------------------------------------------
    static inline uint32_t blocksToMs(long blocks)
    {
        return std::round((static_cast<double>(blocks) * 1000.0) / static_cast<double>(CDIO_CD_FRAMES_PER_SEC));
    }

protected:

    //--------------------------------------------------------------------------
    //! @brief      app is about to close
    //!
    //! @param[in]  e pointer to close event
    //--------------------------------------------------------------------------
    void closeEvent(QCloseEvent* e) override;

    //--------------------------------------------------------------------------
    //! @brief      re-scan NetMD devices whenever the device list is opened
    //--------------------------------------------------------------------------
    bool eventFilter(QObject* obj, QEvent* ev) override;

    //--------------------------------------------------------------------------
    //! @brief      something changed
    //!
    //! @param[in]  e pointer to event
    //--------------------------------------------------------------------------
    void changeEvent(QEvent* e) override;

    //--------------------------------------------------------------------------
    //! @brief      a CSV project / title file can be dropped anywhere in the tab
    //--------------------------------------------------------------------------
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

    //--------------------------------------------------------------------------
    //! @brief      Adds a md track.
    //!
    //! @param[in]  number  The number
    //! @param[in]  title   The title
    //! @param[in]  length  The length
    //--------------------------------------------------------------------------
    void addMDTrack(int number, const QString &title, double length);
    
    //--------------------------------------------------------------------------
    //! @brief      Sets the md title.
    //!
    //! @param[in]  title  The title
    //--------------------------------------------------------------------------
    void setMDTitle(const QString& title);
    
    //--------------------------------------------------------------------------
    //! @brief      Enables the dialog items.
    //!
    //! @param[in]  ena   enable or disable
    //--------------------------------------------------------------------------
    void enableDialogItems(bool ena);

    //--------------------------------------------------------------------------
    //! @brief      fill the NetMD device combo box
    //--------------------------------------------------------------------------
    void fillMDDeviceList();
    
    //--------------------------------------------------------------------------
    //! @brief      recreate MD content tree view
    //!
    //! @param[in]  json  The json
    //--------------------------------------------------------------------------
    void recreateTreeView(const QString& json);

    /// update REC indicator and window title from the MD model
    void updateRecState();

    //--------------------------------------------------------------------------
    //! @brief      update count label
    //!
    //! @param      pLabel  The label
    //! @param[in]  step    The step
    //! @param[in]  text    The text
    //--------------------------------------------------------------------------
    void countLabel(QLabel *pLabel, WorkStep step, const QString& text);

    //--------------------------------------------------------------------------
    //! @brief      revert track order changes for DAO
    //--------------------------------------------------------------------------
    void revertCDEntries();

    //--------------------------------------------------------------------------
    //! @brief      show a popup message delayed (asynchronous)
    //!
    //! @param      tp      Popup type
    //! @param[in]  caption window title
    //! @param[in]  msg     message text
    //! @param[in]  wait    delay time in ms
    //--------------------------------------------------------------------------
    void delayedPopUp(ePopUp tp, const QString& caption, const QString& msg, int wait = 500);

    /// add a message to the session message list (newest first)
    void logMessage(ePopUp tp, const QString& caption, const QString& msg);
    bool eraseReloadMissing();
    void eraseReloadDone();

private slots:
    //--------------------------------------------------------------------------
    //! @brief      load settings
    //--------------------------------------------------------------------------
    void loadSettings();

    //--------------------------------------------------------------------------
    //! @brief      get the list of matching CDDB entries
    //!
    //! @param[in]  l     entries
    //--------------------------------------------------------------------------
    void catchCDDBEntries(QStringList l);
    
    //--------------------------------------------------------------------------
    //! @brief      get the one matching CDDB entry
    //!
    //! @param[in]  tracks audio tracks vector
    //--------------------------------------------------------------------------
    void catchCDDBEntry(c2n::AudioTracks tracks);
    
    //--------------------------------------------------------------------------
    //! @brief      get json data from MD
    //!
    //! @param[in]  <unnamed>  json data as string
    //--------------------------------------------------------------------------
    void catchJson(QString);

    //--------------------------------------------------------------------------
    //! @brief      Called when push initialize cd clicked.
    //--------------------------------------------------------------------------
    void on_pushInitCD_clicked();
    
    //--------------------------------------------------------------------------
    //! @brief      Called when push load md clicked.
    //--------------------------------------------------------------------------
    void on_pushLoadMD_clicked();

    //--------------------------------------------------------------------------
    //! @brief      export MD titles to CSV (Web MiniDisc Pro format)
    //--------------------------------------------------------------------------
    void on_pushExportCSV_clicked();
    void on_pushMusicBrainz_clicked();
    bool findTitles(bool forMd, bool both);
    void recogniseList();
    void recogniseMd();
    void writeIdTitles();

    //--------------------------------------------------------------------------
    //! @brief      download MD tracks to FLAC (supported Sony portables)
    //--------------------------------------------------------------------------
    void on_pushDownloadMD_clicked();
    void downloadOutput();
    void downloadFinished(int exitCode, QProcess::ExitStatus status);

    //--------------------------------------------------------------------------
    //! @brief      import MD titles from CSV (Web MiniDisc Pro format)
    //--------------------------------------------------------------------------
    void on_pushImportCSV_clicked();
    void on_pushEraseMD_clicked();
    void on_pushClearCD_clicked();

    //--------------------------------------------------------------------------
    //! @brief      split an existing DAO track on MD using the CD track list
    //--------------------------------------------------------------------------
    void on_pushSplitDAO_clicked();

    //--------------------------------------------------------------------------
    //! @brief      send STOP -> device writes the TOC to disc
    //--------------------------------------------------------------------------
    void on_pushWriteTOC_clicked();

    //--------------------------------------------------------------------------
    //! @brief      disconnect the NetMD device in use
    //--------------------------------------------------------------------------
    void on_pushDisconnectMD_clicked();

    //--------------------------------------------------------------------------
    //! @brief      another NetMD device was chosen
    //!
    //! @param[in]  index  combo box index
    //--------------------------------------------------------------------------
    void on_cbxMDDevice_activated(int index);

    //--------------------------------------------------------------------------
    //! @brief      refresh device list after a NetMD job (if idle)
    //--------------------------------------------------------------------------
    void netMdJobDone(bool, int);

    //--------------------------------------------------------------------------
    //! @brief      MD titling
    //!
    //! @param[in]  role   The role
    //! @param[in]  title  The title
    //! @param[in]  no     number
    //--------------------------------------------------------------------------
    void mdTitling(CMDTreeModel::ItemRole role, QString title, int no);

    //--------------------------------------------------------------------------
    //! @brief      Called when push transfer clicked.
    //--------------------------------------------------------------------------
    void on_pushTransfer_clicked();
    void checkStopDone();

    //--------------------------------------------------------------------------
    //! @brief      rip of one track finsihed
    //--------------------------------------------------------------------------
    void ripFinished();
    
    //--------------------------------------------------------------------------
    //! @brief      one encode finished.
    //!
    //! @param[in]  checkBusy  The check busy
    //--------------------------------------------------------------------------
    void encodeFinished(bool checkBusy = false);
    
    //--------------------------------------------------------------------------
    //! @brief      one transfer finished
    //!
    //! @param[in]  checkBusy  The check busy
    //! @param[in]  ret        if given return value from last transfer
    //--------------------------------------------------------------------------
    void transferFinished(bool checkBusy, int ret);
    
    //--------------------------------------------------------------------------
    //! @brief      Adds a md group.
    //!
    //! @param[in]  title  The title
    //! @param[in]  first  The first
    //! @param[in]  last   The last
    //--------------------------------------------------------------------------
    void addMDGroup(const QString& title, int16_t first, int16_t last);
    
    //--------------------------------------------------------------------------
    //! @brief      delete one MD group
    //!
    //! @param[in]  number  The group number
    //--------------------------------------------------------------------------
    void delMDGroup(int16_t number);
    
    //--------------------------------------------------------------------------
    //! @brief      delete track
    //!
    //! @param[in]  <unnamed>  track number
    //--------------------------------------------------------------------------
    void delTrack(int16_t);
    
    //--------------------------------------------------------------------------
    //! @brief      erase MD
    //--------------------------------------------------------------------------
    void eraseDisc();

    //--------------------------------------------------------------------------
    //! @brief      Called when push about clicked.
    //--------------------------------------------------------------------------
    void on_pushAbout_clicked();

    //--------------------------------------------------------------------------
    //! @brief      Called when push settings clicked.
    //--------------------------------------------------------------------------
    void on_pushSettings_clicked();

    //--------------------------------------------------------------------------
    //! @brief      Called when load image button was clicked.
    //--------------------------------------------------------------------------
    void on_pushLoadImg_clicked();

    //--------------------------------------------------------------------------
    //! @brief      catch dropped files from cd table view
    //!
    //! @param[in]  sl  string list with file pathes
    //--------------------------------------------------------------------------
    void catchDropped(QStringList sl);

    //--------------------------------------------------------------------------
    //! @brief      catch new audio length in list
    //!
    //! @param      length in blocks
    //--------------------------------------------------------------------------
    void audioLength(long blocks);

    //--------------------------------------------------------------------------
    //! @brief      parse cue file
    //!
    //! @param[in]  fileName cue sheet file name
    //--------------------------------------------------------------------------
    int parseCueFile(QString fileName);

    void on_pushHelp_clicked();

    void on_pushLog_clicked();
    void on_pushDevInfo_clicked();

    //--------------------------------------------------------------------------
    //! @brief      transfer mode changed
    //!
    //! @param[in]  index new activated index
    //--------------------------------------------------------------------------
    void on_cbxTranferMode_currentIndexChanged(int index);

    //--------------------------------------------------------------------------
    //! @brief      update free time label
    //--------------------------------------------------------------------------
    void updateFreeTimeLabel();

private:
    /// GUI pointer
    Ui::MainWindow *ui;

    /// CD Ripper pointer
    CJackTheRipper *mpRipper;
    
    /// NetMD handling pointer
    CNetMD         *mpNetMD;
    
    /// external encoder pointer
    CXEnc          *mpXEnc;
    
    /// tree model for MD
    CMDTreeModel   *mpMDmodel;
    
    /// job list
    TransferQueue   mWorkQueue;
    
    /// MD device info
    StatusWidget   *mpMDDevice;
    
    /// CD device info
    StatusWidget   *mpCDDevice;
    
    /// settings dialog class
    SettingsDlg    *mpSettings;

    /// keep a clean backup of the tracks
    c2n::AudioTracks mTracksBackup;

    /// can the device SP upload
    bool mSpUpload;

    /// does the device support forced TOC edit
    bool mTocManip;

    /// does the device support pcm2Mono
    bool mPcm2Mono;

    /// a stand-alone DAO split (TOC edit) is running
    bool mSplitRunning = false;
    QStringList mDropArtists;   ///< artists (album artist preferred) of dropped files
    QStringList mDropAlbums;    ///< albums of dropped files
    QString mLastAutoTitle;     ///< last disc title built from tags
    QMap<int, QString> mIdTitles;       ///< recognised titles to write once the MD is loaded (0-based track)
    int  mIdTrackCount = 0;             ///< track count of the MD they belong to
    bool mIdReload     = false;         ///< load the MD again when they are written

    // --- MD player
    QTimer* mpPlayTimer = nullptr;  ///< polls playback position

    // --- MD download (helper process)
    QProcess*   mpDlProc = nullptr;
    QByteArray  mDlBuf;
    QString     mDlJobFile;
    QString     mDlDir;
    QStringList mDlErrors;
    int         mDlCount = 0;
    int         mDlDone  = 0;
    bool mPlayerActive  = false;    ///< a track was started
    bool mPlaying       = false;    ///< playing (not paused)
    int  mPlayTrack     = -1;       ///< current track (0-based)
    int  mPlayErrors    = 0;        ///< consecutive position read errors
    void playMDTrack(int track);
    void pollPlayPos();
    void stopPlayer(bool sendStop);
    void updatePlayerUi();
    int  mdTrackSecs(int track) const;
    QString mdTrackTitle(int track) const;
    QString autoDiscTitle() const;

    /// a STOP (write TOC) command is running
    bool mStopRunning = false;

    /// show SP download support
    StatusWidget   *mpSpUpload;

    /// show on-the-fly support
    StatusWidget   *mpOtfEncode;

    /// show TOC manipulation support
    StatusWidget   *mpTocManip;

    /// show SP Mono support
    StatusWidget   *mpPcm2Mono;

    /// REC: red = disc recordable, green blinking = not recordable
    StatusWidget   *mpRecState;
    QTimer         *mpRecBlink = nullptr;
    bool            mRecBlinkOn = false;

    /// chosen transfer mode
    TransferMode mTransferMode;

    /// workspace (tab) name
    QString mTag;

    /// button icons of the .ui file (restored when leaving the Aero theme)
    QHash<QAbstractButton*, QIcon> mOrigIcons;
    QHash<QAbstractButton*, QSize> mOrigIconSizes;

    //! glass icon set with the Aero theme, original icons otherwise
    void applyIconSet();
    void setPlayerIcons();

    //--------------------------------------------------------------------------
    // projects: Web MiniDisc Pro CSV + source files + transfer mode
    //--------------------------------------------------------------------------
    /// source file of a MD track
    struct SrcFile
    {
        QString mPath;  ///< absolute path
        int     mSecs;  ///< length in seconds (0 = unknown)
    };

    QMap<int, SrcFile> mMdSources;      ///< MD track (1-based) -> source, transfers of this session
    QString            mMdSourcesMode;  ///< transfer mode of these transfers
    QVector<SrcFile>   mPendingSrc;     ///< sources of the running transfer
    int                mPendingBase = 0;   ///< MD tracks before the running transfer
    QString            mPendingMode;    ///< transfer mode of the running transfer
    bool               mHasPendingProject = false;  ///< write project titles after the transfer
    CNetMD::TitleImport mPendingProject; ///< titles / groups of an imported project

    //! number of tracks on the MD
    int mdTrackCount() const;

    //! source files of the MD tracks (1-based no -> path), md: 1-based no -> length in s
    QMap<int, QString> mdSourceFiles(const QMap<int, int>& mdSecs) const;

    //! import a CSV file (project or titles), chosen or dropped
    void importCsvFile(const QString& fName);

    //! import a project file: true if handled, false to import the titles only
    bool importProject(const QVector<QStringList>& records, const QString& csvFile);

    //! write the titles / groups of an imported project once the recorder is idle
    void writePendingProject();

    /// titles of a plain title file imported while the MD is blank: kept in memory
    /// and given to the files of the file list (same order)
    struct MemoTrack
    {
        int     mIndex;  ///< track no. in the file (1-based)
        QString mName;   ///< title
        QString mRange;  ///< group range (0-based, as in the file)
        QString mGroup;  ///< group name
    };
    QString            mMemoDisc;   ///< disc title
    QVector<MemoTrack> mMemo;       ///< track titles, sorted
    QString            mLastDiscInfo; ///< last "disc loaded" summary (shown once per change)
    bool               mStopRequested = false;   ///< user stopped the running transfer
    QTimer*            mpStopTimer    = nullptr; ///< waits for the running steps to end
    QIcon              mTransferIcon;            ///< transfer button icon (while it shows Stop)
    bool               mStopShown     = false;   ///< transfer button shows Stop

    /// the transfer button becomes a Stop button while a transfer runs
    void updateTransferButton();
    /// ask and stop the running transfer
    void stopTransfer();
    /// DAO: the TOC edit runs (must not be interrupted)
    bool tocEditRunning() const;

    // recorder state line (next to the player)
    QLabel* mpDevStatus    = nullptr;
    QTimer* mpStatusTimer  = nullptr;
    int     mStatusErrors  = 0;
    bool mEraseReload = false;  ///< erased on a MZ-NE810: TOC not written yet (press STOP or take the MD out)
    bool mEraseTocEdit = false; ///< the recorder writes the TOC of this erase now
    int mStatusSkip = 0;   ///< status ticks left out while the recorder does not answer
    int     mLastDisc      = -1;   ///< -1 unknown, 0 no disc, 1 disc
    int     mLastOp        = -1;   ///< last operating status read
    int     mNotReadyTries = 0;    ///< automatic reloads while the disc isn't read yet
    void statusTick();
    void showDevStatus(int err, int opStatus, bool disc, int track, int secs);
    void setDevStatusText(const QString& text, bool warn = false);

    //! give the memorized titles to the files of the file list
    void applyMemoTitles();

    //! export rows built from the file list (blank MD): false if the list is empty
    bool rowsFromFileList(QVector<QStringList>& rows, QMap<int, QString>& src) const;

    /// NetMD device chosen in this tab ("" = first free)
    QString mWantedDev;

    /// this tab is working / number of working tabs
    bool mBusy = false;
    static int s_busyTabs;

    /// own wait animation (the settings one is shared)
    QMovie* mpWaitAni = nullptr;

    /// how the last recording ended
    RecState mRecResult = RecState::NONE;

    /// whirling leaves: wait animation of the Aero theme
    QVector<QPixmap> mLeaves;
    QTimer*          mpLeafTimer = nullptr;
    int              mLeafFrame  = 0;
    void startWaitAni();
    void stopWaitAni();

    QObject* mpBtnShadow = nullptr;   ///< text shadow painter for push buttons (Aero)

    bool useOtf() const;
    bool useDevReset() const;
};
