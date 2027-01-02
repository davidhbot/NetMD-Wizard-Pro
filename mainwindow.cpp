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
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QMessageBox>
#include <QStringListModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSplitter>
#include <QTimer>
#include "donesound.h"
#include <QStandardItemModel>
#include <QMovie>
#include <QProxyStyle>
#include "git_version.h"
#include <QDialog>
#include <QVBoxLayout>
#include <QPlainTextEdit>
#include <QFontDatabase>
#include <QDialogButtonBox>
#include <QClipboard>
#include <QDateTime>
#include <QPushButton>
#include <QTextDocumentFragment>
#include <QTextDocument>
#include <QListWidgetItem>
#include <QStyle>
#include <QTime>
#include <QFileDialog>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QMap>
#include <QSet>
#include <QKeyEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QAbstractItemView>
#include <QProcess>
#include <QStandardPaths>
#include <QJsonArray>
#include <QMouseEvent>
#include <QGraphicsDropShadowEffect>
#include "shadowtextdelegate.h"
#include <QLabel>
#include <QFrame>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QRadioButton>
#include <QStyleOptionSlider>
#include "cueparser.h"
#include "cmusicbrainzdlg.h"
#include "ctrackiddlg.h"
#include "helpers.h"

using namespace c2n;

namespace
{
    //! slider filter: a left click on the groove jumps there (not only a page step).
    //! An event filter (not a QStyle) so that style sheets / themes still apply.
    class JumpSliderFilter : public QObject
    {
    public:
        using QObject::QObject;
        bool eventFilter(QObject* o, QEvent* e) override
        {
            if (e->type() == QEvent::MouseButtonPress)
            {
                auto* sl = qobject_cast<QSlider*>(o);
                auto* me = static_cast<QMouseEvent*>(e);
                if (sl && (me->button() == Qt::LeftButton))
                {
                    QStyleOptionSlider opt;
                    opt.initFrom(sl);
                    opt.orientation    = sl->orientation();
                    opt.minimum        = sl->minimum();
                    opt.maximum        = sl->maximum();
                    opt.sliderPosition = sl->sliderPosition();
                    opt.sliderValue    = sl->value();
                    opt.upsideDown     = sl->invertedAppearance();
                    const QRect handle = sl->style()->subControlRect(QStyle::CC_Slider, &opt,
                                                                     QStyle::SC_SliderHandle, sl);
                    if (!handle.contains(me->pos()))
                    {
                        // move the handle under the cursor, the normal press then grabs it
                        const int len = sl->width() - handle.width();
                        const int pos = me->pos().x() - handle.width() / 2;
                        sl->setSliderPosition(QStyle::sliderValueFromPosition(sl->minimum(), sl->maximum(),
                                                                              pos, len, opt.upsideDown));
                    }
                }
            }
            return QObject::eventFilter(o, e);
        }
    };
}

int MainWindow::s_busyTabs = 0;

MainWindow::MainWindow(SettingsDlg* settings, const QString& tag, QWidget *parent)
    : QMainWindow(parent), ui(new Ui::MainWindow), mpRipper(nullptr),
      mpNetMD(nullptr), mpXEnc(nullptr), mpMDmodel(nullptr),
      mpSettings(nullptr), mSpUpload(false), mTocManip(false),
      mPcm2Mono(false), mpSpUpload(nullptr), mpOtfEncode(nullptr),
      mpTocManip(nullptr), mpPcm2Mono(nullptr),
      mTransferMode(TransferMode::TM_UNKNOWN), mTag(tag)
{
    if (parent != nullptr)
    {
        // embedded in a tab, not a window of its own
        setWindowFlags(Qt::Widget);
    }
    qInfo() << "new workspace" << tag;
    ui->setupUi(this);

    setWindowTitle(QString("%1 PRO").arg(PROGRAM_NAME));

    // one settings dialog shared by all tabs
    mpSettings = settings;
    connect(mpSettings, &SettingsDlg::loadingComplete, this, &MainWindow::loadSettings);
    QTimer::singleShot(50, this, &MainWindow::loadSettings);
    mpWaitAni = new QMovie(this);

    if ((mpRipper = new CJackTheRipper(this)) != nullptr)
    {
        connect(mpRipper, &CJackTheRipper::progress, ui->progressRip, &QProgressBar::setValue);
        connect(mpRipper->cddb(), &CCDDB::entries, this, &MainWindow::catchCDDBEntries);
        connect(mpRipper->cddb(), &CCDDB::match, this, &MainWindow::catchCDDBEntry);
        connect(mpRipper, &CJackTheRipper::match, this, &MainWindow::catchCDDBEntry);
        connect(mpRipper, &CJackTheRipper::finished, this, &MainWindow::ripFinished);
        connect(mpRipper, &CJackTheRipper::parseCue, this, &MainWindow::parseCueFile);
    }

    if ((mpNetMD = new CNetMD(this)) != nullptr)
    {
        connect(mpNetMD, &CNetMD::progress, ui->progressMDTransfer, &QProgressBar::setValue);
        connect(mpNetMD, &CNetMD::jsonOut, this, &MainWindow::catchJson);
        connect(mpNetMD, &CNetMD::devStatus, this, &MainWindow::showDevStatus);
        connect(mpNetMD, &CNetMD::finished, this, &MainWindow::transferFinished);
        connect(mpNetMD, &CNetMD::finished, this, &MainWindow::netMdJobDone);
        connect(mpNetMD, &CNetMD::titlesDone, this, [this](int errors) {
            if (mIdReload)
            {
                // show the recognised titles as they are on the disc
                mIdReload = false;
                QTimer::singleShot(500, this, [this]() { if (!isBusy()) on_pushLoadMD_clicked(); });
            }
            if (errors > 0)
            {
                logMessage(ePopUp::WARNING, tr("Titles"),
                           tr("The recorder refused %1 title(s): re-load the MD to see what is on the disc.").arg(errors));
            }
        });

        mpNetMD->setTag(mTag);

        // restore the last chosen NetMD device, unless another tab uses it:
        // then take the first free one
        QSettings set;
        mWantedDev = set.value("md_device").toString();
        const CNetMD::MDDevices devs = mpNetMD->listDevices();
        auto inOtherTab = [&](const QString& id) {
            for (const auto& d : devs) if ((d.mId == id) && d.mOtherTab) return true;
            return false;
        };
        if (mWantedDev.isEmpty() || inOtherTab(mWantedDev))
        {
            mWantedDev.clear();
            for (const auto& d : devs)
            {
                if (!d.mOtherTab)
                {
                    mWantedDev = d.mId;
                    break;
                }
            }
        }
        mpNetMD->selectDevice(mWantedDev);
    }

    if ((mpXEnc = new CXEnc(this)) != nullptr)
    {
        connect(mpXEnc, &CXEnc::progress, ui->progressExtEnc, &QProgressBar::setValue);
        connect(mpXEnc, &CXEnc::fileDone, this, &MainWindow::encodeFinished);
    }

    connect(ui->treeView, &CMDTreeView::addGroup, this, &MainWindow::addMDGroup);
    connect(ui->treeView, &CMDTreeView::delGroup, this, &MainWindow::delMDGroup);
    connect(ui->treeView, &CMDTreeView::eraseDisc, this, &MainWindow::eraseDisc);
    connect(ui->treeView, &CMDTreeView::delTrack, this, &MainWindow::delTrack);
    connect(ui->treeView, &CMDTreeView::playTrack, this, &MainWindow::playMDTrack);

    // MD player
    {
        // a click anywhere on the time line jumps there (not only page steps)
        ui->sliderPlayPos->installEventFilter(new JumpSliderFilter(ui->sliderPlayPos));
    }
    // recorder state line, read every second when no job runs
    // (shown in the status bar, next to the recorder flags)
    mpDevStatus = new QLabel(this);
    mpDevStatus->setStatusTip(tr("State of the recorder (read from the device every second)."));
    ui->statusbar->addPermanentWidget(mpDevStatus);

    // bottom band: transfer row, log and progress bars in one frame, so the
    // theme can draw it as one glass band that always holds the log
    {
        auto* main = qobject_cast<QVBoxLayout*>(ui->centralwidget->layout());
        if (main != nullptr)
        {
            auto* bar = new QFrame(ui->centralwidget);
            bar->setObjectName("bottomBar");
            auto* bl  = new QVBoxLayout(bar);
            bl->setContentsMargins(8, 8, 8, 4);
            for (QLayout* l : {static_cast<QLayout*>(ui->horizontalLayout_4),
                               static_cast<QLayout*>(ui->horizontalLayout_8)})
            {
                main->removeItem(l);
                l->setParent(nullptr);
                bl->addLayout(l);
            }

            // the log takes the height the band gets
            ui->listMessages->setMaximumHeight(QWIDGETSIZE_MAX);
            ui->listMessages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            bl->setStretch(0, 1);

            // draggable bar between the lists and the band: height of the log
            auto* split = new QSplitter(Qt::Vertical, ui->centralwidget);
            split->setObjectName("splitterLog");
            split->setChildrenCollapsible(false);
            const int pos = main->indexOf(ui->splitter);
            main->removeWidget(ui->splitter);
            split->addWidget(ui->splitter);
            split->addWidget(bar);
            split->setStretchFactor(0, 1);  // a bigger window makes the lists bigger
            split->setStretchFactor(1, 0);
            main->insertWidget(pos, split, 1);

            QSettings set;
            if (!split->restoreState(set.value("log_splitter").toByteArray()))
            {
                split->setSizes({10000, bar->minimumSizeHint().height()});
            }
            connect(split, &QSplitter::splitterMoved, this, [split]() {
                QSettings().setValue("log_splitter", split->saveState());
            });
        }
    }
    mpStatusTimer = new QTimer(this);
    mpStatusTimer->setInterval(1000);
    connect(mpStatusTimer, &QTimer::timeout, this, &MainWindow::statusTick);
    mpStatusTimer->start();

    mpPlayTimer = new QTimer(this);
    mpPlayTimer->setInterval(700);
    connect(mpPlayTimer, &QTimer::timeout, this, &MainWindow::pollPlayPos);
    connect(ui->pushPlayPause, &QToolButton::clicked, this, [this]() {
        if (!mPlayerActive)
        {
            // nothing started yet: play selected track (or the first one)
            int trk = ui->treeView->currentIndex().sibling(ui->treeView->currentIndex().row(), 0)
                                    .data(CMDTreeModel::TrackNoRole).toInt();
            playMDTrack((trk < 0) ? 0 : trk);
            return;
        }
        if ((mPlaying ? mpNetMD->playerPause() : mpNetMD->playerPlay()) >= 0)
        {
            mPlaying = !mPlaying;
        }
        updatePlayerUi();
    });
    connect(ui->pushStopPlay, &QToolButton::clicked, this, [this]() { stopPlayer(true); });
    connect(ui->sliderPlayPos, &QSlider::sliderReleased, this, [this]() {
        if (mPlayerActive && (mPlayTrack >= 0))
        {
            mpNetMD->playerGotoTime(mPlayTrack, ui->sliderPlayPos->value());
            if (mPlaying)
            {
                mpNetMD->playerPlay();
            }
        }
    });
    connect(ui->sliderPlayPos, &QSlider::valueChanged, this, [this](int v) {
        if (ui->sliderPlayPos->isSliderDown())
        {
            ui->labPlayTime->setText(QString("%1:%2 / %3:%4").arg(v / 60).arg(v % 60, 2, 10, QChar('0'))
                                     .arg(ui->sliderPlayPos->maximum() / 60)
                                     .arg(ui->sliderPlayPos->maximum() % 60, 2, 10, QChar('0')));
        }
    });
    connect(ui->tableViewCD, &CCDTableView::filesDropped, this, &MainWindow::catchDropped);
    connect(ui->tableViewCD, &CCDTableView::audioLength, this, &MainWindow::audioLength);

    mpMDDevice  = new StatusWidget(this, ":main/md", tr("Please re-load MD"));
    mpCDDevice  = new StatusWidget(this, ":buttons/cd", tr("Please re-load CD"));
    mpSpUpload  = new StatusWidget(this, ":label/red", tr("SP"), tr("Marker for SP download"));
    mpOtfEncode = new StatusWidget(this, ":label/red", tr("OTF"), tr("Marker for on-the-fly encoding"));
    mpTocManip  = new StatusWidget(this, ":label/red", tr("TOC"), tr("Marker for TOC manipulation"));
    mpPcm2Mono  = new StatusWidget(this, ":label/red", tr("Mono"), tr("Marker for PCM 2 Mono support"));

    mpRecState  = new StatusWidget(this, ":label/grey", tr("REC"), tr("No recorder loaded"));
    mpRecBlink  = new QTimer(this);
    mpRecBlink->setInterval(500);
    connect(mpRecBlink, &QTimer::timeout, this, [this]() {
        mRecBlinkOn = !mRecBlinkOn;
        mpRecState->setIcon(mRecBlinkOn ? ":label/green" : ":label/grey");
    });

    ui->statusbar->addPermanentWidget(mpRecState);
    ui->statusbar->addPermanentWidget(mpPcm2Mono);
    ui->statusbar->addPermanentWidget(mpTocManip);
    ui->statusbar->addPermanentWidget(mpSpUpload);
    ui->statusbar->addPermanentWidget(mpOtfEncode);
    ui->statusbar->addPermanentWidget(mpCDDevice);
    ui->statusbar->addPermanentWidget(mpMDDevice);

    fillMDDeviceList();
    ui->cbxMDDevice->installEventFilter(this);

    // drop a CSV project / title file anywhere in the tab
    setAcceptDrops(true);
    ui->lineCDTitle->installEventFilter(this);
}

//--------------------------------------------------------------------------
// MD player: the recorder plays the track itself (sound from the recorder)
//--------------------------------------------------------------------------
int MainWindow::mdTrackSecs(int track) const
{
    if (mpMDmodel == nullptr) return 0;
    QModelIndexList l = mpMDmodel->match(mpMDmodel->index(0, 0), CMDTreeModel::TrackNoRole, track, 1,
                                         Qt::MatchExactly | Qt::MatchRecursive);
    return l.isEmpty() ? 0 : l.first().data(CMDTreeModel::TrackSecsRole).toInt();
}

QString MainWindow::mdTrackTitle(int track) const
{
    if (mpMDmodel == nullptr) return QString();
    QModelIndexList l = mpMDmodel->match(mpMDmodel->index(0, 0), CMDTreeModel::TrackNoRole, track, 1,
                                         Qt::MatchExactly | Qt::MatchRecursive);
    return l.isEmpty() ? QString() : l.first().data(Qt::DisplayRole).toString();
}

void MainWindow::playMDTrack(int track)
{
    if (mpNetMD->busy() || !mpNetMD->deviceConnected())
    {
        return;
    }
    if ((mpNetMD->playerGotoTrack(track) < 0) || (mpNetMD->playerPlay() < 0))
    {
        ui->statusbar->showMessage(tr("The recorder didn't accept the play command."), 5000);
        return;
    }
    mPlayerActive = true;
    mPlaying      = true;
    mPlayTrack    = track;
    mPlayErrors   = 0;
    ui->sliderPlayPos->setRange(0, qMax(1, mdTrackSecs(track)));
    ui->sliderPlayPos->setValue(0);
    mpPlayTimer->start();
    updatePlayerUi();
}

void MainWindow::pollPlayPos()
{
    int trk = 0, secs = 0;
    if (mpNetMD->playerPosition(trk, secs) < 0)
    {
        if (++mPlayErrors > 5)
        {
            mpPlayTimer->stop();
        }
        return;
    }
    mPlayErrors = 0;
    if (trk != mPlayTrack)
    {
        // device went on to another track
        mPlayTrack = trk;
        ui->sliderPlayPos->setRange(0, qMax(1, mdTrackSecs(trk)));
    }
    if (!ui->sliderPlayPos->isSliderDown())
    {
        ui->sliderPlayPos->setValue(secs);
        int len = ui->sliderPlayPos->maximum();
        ui->labPlayTime->setText(QString("%1:%2 / %3:%4").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'))
                                 .arg(len / 60).arg(len % 60, 2, 10, QChar('0')));
    }
    updatePlayerUi();
}

//--------------------------------------------------------------------------
//! @brief      recorder state line: app state while a job runs, else ask the device
//--------------------------------------------------------------------------
void MainWindow::statusTick()
{
    if (!mWorkQueue.isEmpty())
    {
        if (tocEditRunning())
        {
            setDevStatusText(tr("TOC edit: don't unplug the recorder!"), true);
        }
        else
        {
            setDevStatusText(mStopRequested ? tr("Stopping the transfer...") : tr("PC -> MD transfer"));
        }
        return;
    }
    if (mpDlProc != nullptr)
    {
        setDevStatusText(tr("MD -> PC download"));
        return;
    }
    if (mpNetMD->busy())
    {
        setDevStatusText(tr("Recorder busy..."));
        return;
    }
    if (mEraseReload)
    {
        // unplugged after the erase: that writes the TOC as well
        const auto devs = mpNetMD->listDevices();
        if (std::none_of(devs.cbegin(), devs.cend(), [](const CNetMD::MDDevice& d) { return d.mModel.contains("NE810"); }))
        {
            eraseReloadDone();
        }
    }
    if (!mpNetMD->deviceConnected())
    {
        mLastDisc     = -1;
        mStatusErrors = 0;
        setDevStatusText(tr("No recorder"));
        return;
    }
    // a recorder which doesn't answer: ask less often, each try blocks the USB access for seconds
    if ((mStatusErrors >= 2) && (++mStatusSkip % 5))
    {
        return;
    }
    mpNetMD->pollStatusAsync();
}

void MainWindow::setDevStatusText(const QString& text, bool warn)
{
    mpDevStatus->setText(text);
    // a warning is white on a red pill, readable on any theme
    mpDevStatus->setStyleSheet(warn ? "color: #ffffff; font-weight: bold; background-color: rgba(205, 35, 35, 215);"
                                      " border-radius: 8px; padding: 1px 8px;"
                                    : "padding: 1px 4px;");
}

//--------------------------------------------------------------------------
//! @brief      recorder state read by CNetMD::pollStatusAsync()
//--------------------------------------------------------------------------
void MainWindow::showDevStatus(int err, int opStatus, bool disc, int track, int secs)
{
    if (!mWorkQueue.isEmpty() || mpNetMD->busy())
    {
        return;     // a job started meanwhile
    }
    if (err < 0)
    {
        // a recorder writing its TOC doesn't answer
        if (++mStatusErrors >= 2)
        {
            setDevStatusText(tr("The recorder doesn't answer (writing its TOC?): don't unplug it"), true);
        }
        return;
    }
    mStatusErrors = 0;

    auto pos = [&]() {
        return (track < 0) ? QString()
                           : tr(" - track %1 - %2:%3").arg(track + 1).arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
    };

    if (opStatus == 0xff24)
    {
        mEraseTocEdit = mEraseReload;
        // seen on the MZ-NE810 (not in Web MiniDisc's list)
        setDevStatusText(tr("TOC edit: don't unplug the recorder!"), true);
        return;
    }

    QString t;
    switch (opStatus)
    {
    case 0xc5ff: t = disc ? tr("Ready") : tr("No disc");         break;
    case 0xc375: t = disc ? tr("Playing") + pos() : tr("Ready"); break;
    case 0xc37d: t = tr("Paused") + pos();                       break;
    case 0xc33f: t = tr("Fast forward") + pos();                 break;
    case 0xc34f: t = tr("Rewind") + pos();                       break;
    case 0xff23: t = tr("Reading the TOC...");                   break;
    case 0xff10: t = tr("No disc");                              break;
    case 0xffff: t = tr("Blank disc");                           break;
    case 0xff27: t = tr("Ready for transfer");                   break;
    default:     t = tr("State 0x%1").arg(opStatus, 4, 16, QChar('0')); break;
    }

    mLastOp = opStatus;

    if (opStatus != 0xff23)     // reading the TOC: wait for the result
    {
        const bool discNow = disc && (opStatus != 0xff10);
        if ((mLastDisc == 0) && discNow && !isBusy())
        {
            // disc inserted: load it (shows the "Disc loaded" message)
            eraseReloadDone();
            mLastDiscInfo.clear();
            on_pushLoadMD_clicked();
        }
        else if ((mLastDisc == 1) && !discNow)
        {
            mLastDiscInfo.clear();
            logMessage(ePopUp::INFORMATION, tr("Disc"), tr("Disc removed."));
        }
        mLastDisc = discNow ? 1 : 0;
    }

    if (mEraseReload && mEraseTocEdit && (opStatus == 0xc5ff) && (mLastDisc == 1))
    {
        // STOP was pressed on the recorder: TOC edit seen, now it is done
        eraseReloadDone();
    }
    if (mEraseReload && (mLastDisc == 1))
    {
        setDevStatusText(tr("Erased: press STOP on the recorder"), true);
        return;
    }
    setDevStatusText(t);
}

void MainWindow::stopPlayer(bool sendStop)
{
    if (sendStop && mPlayerActive)
    {
        mpNetMD->playerStop();
    }
    mpPlayTimer->stop();
    mPlayerActive = false;
    mPlaying      = false;
    mPlayTrack    = -1;
    ui->sliderPlayPos->setValue(0);
    ui->labPlayTime->setText("0:00 / 0:00");
    updatePlayerUi();
}

//! play / pause / stop icons: white glyphs in glass bubbles with the Aero theme
void MainWindow::setPlayerIcons()
{
    const bool glass = (mpSettings != nullptr) && (mpSettings->theme() == SettingsDlg::Theme::AERO);
    const char* pre  = glass ? ":/aero/" : ":/buttons/";
    ui->pushPlayPause->setIcon(QIcon(QString("%1%2").arg(pre).arg(mPlaying ? "pause" : "play")));
    ui->pushStopPlay->setIcon(QIcon(QString("%1stop").arg(pre)));
}

void MainWindow::updatePlayerUi()
{
    const bool ok = mpNetMD->deviceConnected() && !mpNetMD->busy() && (mpMDmodel != nullptr)
                    && (mdTrackSecs(0) > 0);
    ui->pushPlayPause->setEnabled(ok);
    ui->pushStopPlay->setEnabled(ok && mPlayerActive);
    ui->sliderPlayPos->setEnabled(ok && mPlayerActive);
    setPlayerIcons();
    ui->labPlayTrack->setText(mPlayerActive ? mdTrackTitle(mPlayTrack) : QString("-"));
}

//--------------------------------------------------------------------------
//! @brief      re-scan NetMD devices right before the device list opens
//--------------------------------------------------------------------------
bool MainWindow::eventFilter(QObject* obj, QEvent* ev)
{
    if ((obj == ui->cbxMDDevice) && ui->cbxMDDevice->isEnabled())
    {
        bool opens = (ev->type() == QEvent::MouseButtonPress);
        if (ev->type() == QEvent::KeyPress)
        {
            auto* ke = static_cast<QKeyEvent*>(ev);
            opens = (ke->key() == Qt::Key_F4) || (ke->key() == Qt::Key_Space)
                    || ((ke->key() == Qt::Key_Down) && (ke->modifiers() & Qt::AltModifier));
        }
        if (opens && !ui->cbxMDDevice->view()->isVisible())
        {
            fillMDDeviceList();
        }
    }
    else if ((obj == ui->lineCDTitle) && (ev->type() == QEvent::DragEnter))
    {
        auto* de = static_cast<QDragEnterEvent*>(ev);
        if (!droppedCsv(de->mimeData()).isEmpty())
        {
            // the line would insert the path as text: leave it to the main window
            de->ignore();
            return true;
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    // not while a transfer runs: the drop is refused
    if (!isBusy() && !droppedCsv(e->mimeData()).isEmpty())
    {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    else
    {
        e->ignore();
    }
}

void MainWindow::dropEvent(QDropEvent* e)
{
    const QString csv = droppedCsv(e->mimeData());
    if (csv.isEmpty())
    {
        e->ignore();
        return;
    }
    e->setDropAction(Qt::CopyAction);
    e->accept();

    // the import asks questions: let the drag and drop end first,
    // otherwise the file manager is blocked until they are answered
    QTimer::singleShot(0, this, [this, csv]() {
        window()->activateWindow();
        if (isBusy())
        {
            return;
        }
        if (!ui->pushImportCSV->isEnabled())
        {
            logMessage(ePopUp::INFORMATION, tr("Import"),
                       tr("Load a MiniDisc first, then drop %1 again.").arg(QFileInfo(csv).fileName()));
            return;
        }
        importCsvFile(csv);
    });
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (isWindow())
    {
        QSettings set;
        set.setValue("mainwindow", geometry());
    }
    stopPlayer(true);
    if (!mpNetMD->busy() && mpNetMD->deviceConnected())
    {
        // free the recorder for the other tabs
        mpNetMD->disconnectDevice();
    }
    QMainWindow::closeEvent(e);
}


//--------------------------------------------------------------------------
//! @brief      glass icon set (by ptiberius) with the Aero theme,
//!             the icons of the .ui file with all other themes
//--------------------------------------------------------------------------
void MainWindow::applyIconSet()
{
    struct Btn { QAbstractButton* b; const char* alias; };
    const Btn btns[] = {
        {ui->pushSettings, "settings"},    {ui->pushDevInfo, "devinfo"},
        {ui->pushLog, "log"},              {ui->pushHelp, "help"},
        {ui->pushAbout, "about"},          {ui->pushClearCD, "clearlist"},
        {ui->pushInitCD, "cd"},            {ui->pushLoadImg, "cue"},
        {ui->pushEraseMD, "erase"},        {ui->pushSplitDAO, "split"},
        {ui->pushImportCSV, "import"},     {ui->pushExportCSV, "export"},
        {ui->pushMusicBrainz, "lookup"},
        {ui->pushDownloadMD, "download"},  {ui->pushLoadMD, "md"},
        {ui->pushDisconnectMD, "disconnect"}, {ui->pushWriteTOC, "eject"},
        {ui->pushTransfer, "transfer"},
    };

    if (mOrigIcons.isEmpty())
    {
        for (const auto& b : btns)
        {
            mOrigIcons.insert(b.b, b.b->icon());
            mOrigIconSizes.insert(b.b, b.b->iconSize());
        }
    }

    const bool glass = (mpSettings != nullptr) && (mpSettings->theme() == SettingsDlg::Theme::AERO);
    for (const auto& b : btns)
    {
        if (glass)
        {
            QIcon ic;
            for (int s : {24, 32, 64})
            {
                ic.addFile(QString(":/glass/%1_%2").arg(b.alias).arg(s), QSize(s, s));
            }
            b.b->setIcon(ic);
            // pixel art: show the 32 px originals unscaled (bigger buttons keep their size)
            const QSize orig = mOrigIconSizes.value(b.b);
            b.b->setIconSize((orig.width() < 32) ? QSize(32, 32) : orig);
        }
        else
        {
            b.b->setIcon(mOrigIcons.value(b.b));
            b.b->setIconSize(mOrigIconSizes.value(b.b));
        }
    }

    // soft shadow under the texts: lists, log, buttons and labels
    ShadowTextDelegate::enabled() = glass;
    if (mpBtnShadow == nullptr)
    {
        mpBtnShadow = new ButtonTextShadowFilter(this);
        ui->listMessages->setItemDelegate(new ShadowTextDelegate(ui->listMessages));
        for (QPushButton* pb : findChildren<QPushButton*>())
        {
            pb->installEventFilter(mpBtnShadow);
        }
    }
    ui->tableViewCD->viewport()->update();
    ui->treeView->viewport()->update();
    ui->listMessages->viewport()->update();
    for (QLabel* l : findChildren<QLabel*>())
    {
        if (glass)
        {
            if (l->graphicsEffect() == nullptr)
            {
                auto* sh = new QGraphicsDropShadowEffect(l);
                sh->setBlurRadius(4);
                sh->setOffset(1, 1);
                sh->setColor(QColor(0, 35, 80, 170));
                l->setGraphicsEffect(sh);
            }
        }
        else if (qobject_cast<QGraphicsDropShadowEffect*>(l->graphicsEffect()) != nullptr)
        {
            l->setGraphicsEffect(nullptr);
        }
    }
    setPlayerIcons();

    // small round buttons (play, stop, clear list) with the Aero theme
    for (QWidget* w : {static_cast<QWidget*>(ui->pushClearCD),
                       static_cast<QWidget*>(ui->pushPlayPause),
                       static_cast<QWidget*>(ui->pushStopPlay)})
    {
        if (glass)
        {
            w->setFixedSize((w == ui->pushClearCD) ? QSize(32, 32) : QSize(34, 34));
        }
        else
        {
            w->setMinimumSize((w == ui->pushClearCD) ? QSize(32, 28) : QSize(0, 0));
            w->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        }
    }
    if (glass)
    {
        ui->pushClearCD->setIconSize(QSize(22, 22));
        ui->pushPlayPause->setIconSize(QSize(32, 32));
        ui->pushStopPlay->setIconSize(QSize(32, 32));
    }
    else
    {
        ui->pushPlayPause->setIconSize(QSize(24, 24));
        ui->pushStopPlay->setIconSize(QSize(24, 24));
    }

    // a soft drop shadow under every button (Aero theme only)
    for (QAbstractButton* b : findChildren<QAbstractButton*>())
    {
        if (qobject_cast<QCheckBox*>(b) || qobject_cast<QRadioButton*>(b))
        {
            continue;
        }
        if (glass)
        {
            if (qobject_cast<QGraphicsDropShadowEffect*>(b->graphicsEffect()) == nullptr)
            {
                auto* sh = new QGraphicsDropShadowEffect(b);
                sh->setBlurRadius(12);
                sh->setOffset(0, 3);
                sh->setColor(QColor(0, 40, 90, 140));
                b->setGraphicsEffect(sh);
            }
        }
        else if (qobject_cast<QGraphicsDropShadowEffect*>(b->graphicsEffect()) != nullptr)
        {
            b->setGraphicsEffect(nullptr);
        }
    }
}

//! style sheet of the CD table for a theme
static const char* cdTabStyle(SettingsDlg::Theme t)
{
    switch (t)
    {
    case SettingsDlg::Theme::STANDARD: return styles::CD_TAB_STD;
    case SettingsDlg::Theme::AERO:     return styles::CD_TAB_AERO;
    default:                           return styles::CD_TAB_STYLED;
    }
}

//--------------------------------------------------------------------------
//! @brief      something changed
//!
//! @param[in]  e pointer to event
//--------------------------------------------------------------------------
void MainWindow::changeEvent(QEvent *e)
{
    // setupUi() already sends StyleChange (a theme is active) while the
    // constructor hasn't set mpSettings yet: nothing to do at that time
    if ((e->type() == QEvent::StyleChange) && (mpSettings != nullptr))
    {
        ui->tableViewCD->setStyleSheet(cdTabStyle(mpSettings->theme()));
        applyIconSet();
    }
    QMainWindow::changeEvent(e);
}

void MainWindow::catchCDDBEntries(QStringList l)
{
    CCDDBEntriesDialog* pDlg = new CCDDBEntriesDialog(l, this);
    if (pDlg->exec() == QDialog::Accepted)
    {
        qInfo() << "Request CDDB match: " << pDlg->request();
        mpRipper->cddb()->getEntry(pDlg->request());
        delete pDlg;
        return;
    }

    c2n::AudioTracks trks = {{"Request Aborted!"}};
    catchCDDBEntry(trks);
}

//--------------------------------------------------------------------------
//! @brief      revert track order changes for DAO
//--------------------------------------------------------------------------
void MainWindow::revertCDEntries()
{
    c2n::AudioTracks trks = ui->tableViewCD->myModel()->audioTracks();

    // we grab the changed titel, but keep the original order
    for (const auto& t : trks)
    {
        for (auto& b : mTracksBackup)
        {
            if (t.mCDTrackNo == b.mCDTrackNo)
            {
                b.mTitle = t.mTitle;
                break;
            }
        }
    }

    // don't forget the disc title
    mTracksBackup[0].mTitle = ui->lineCDTitle->text();

    catchCDDBEntry(mTracksBackup);
}

//--------------------------------------------------------------------------
//! @brief      get the one matching CDDB entry
//!
//! @param[in]  tracks audio tracks vector
//--------------------------------------------------------------------------
void MainWindow::catchCDDBEntry(c2n::AudioTracks tracks)
{
    // remove all data tracks from model
    for (auto it = tracks.begin(); it != tracks.end();)
    {
        if (it->mTType == c2n::TrackType::DATA)
        {
            it = tracks.erase(it);
        }
        else
        {
            it ++;
        }
    }

    // backup tracks
    mTracksBackup = tracks;

    time_t length = tracks.isEmpty() ? 0 : (tracks.at(0).mLbCount / CDIO_CD_FRAMES_PER_SEC);

    ui->labCDTime->clear();
    ui->labCDTime->setText(tr("Disc Time: %1:%2:%3").arg(length / 3600, 1, 10, QChar('0'))
                           .arg((length % 3600) / 60, 2, 10, QChar('0'))
                           .arg(length % 60, 2, 10, QChar('0')));

    ui->lineCDTitle->setText(tracks.isEmpty() ? "<No Disc>" : tracks.at(0).mTitle);

    // remove disc entry
    if (!tracks.isEmpty())
    {
        tracks.removeFirst();
    }

    CCDItemModel *pModel = ui->tableViewCD->myModel();

    if (pModel != nullptr)
    {
        delete pModel;
    }

    pModel = new CCDItemModel(tracks, this);

    ui->tableViewCD->setModel(pModel);
    int width = ui->tableViewCD->width();

    ui->tableViewCD->setColumnWidth(0, (width / 100) * 80);
    ui->tableViewCD->setColumnWidth(1, (width / 100) * 18);

    mpCDDevice->setText(mpRipper->deviceInfo().isEmpty() ? tr("Please re-load CD") : mpRipper->deviceInfo());
    enableDialogItems(true);
}

void MainWindow::catchJson(QString j)
{
    recreateTreeView(j);
    bool otf = !!mpMDmodel->discConf()->mOTFEnc;

    mpSettings->enaDisaOtf(mpSettings->onthefly(true), otf);

    mTocManip = !!mpMDmodel->discConf()->mTocManip;
    mpSettings->enaDisaDevReset(mpSettings->devReset(true), mTocManip);

    mSpUpload = !!mpMDmodel->discConf()->mSPUpload;
    mPcm2Mono = !!mpMDmodel->discConf()->mPcm2Mono;

    // support label ...
    mpSpUpload->setStatusTip(mSpUpload ? tr("SP download supported by device") : tr("SP download not supported by device"));
    mpSpUpload->setIcon(mSpUpload ? ":label/green" : ":label/red");

    mpOtfEncode->setStatusTip(otf ? tr("on-the-fly encoding supported by device") : tr("on-the-fly encoding not supported by device"));
    mpOtfEncode->setIcon(otf ? ":label/green" : ":label/red");

    mpTocManip->setStatusTip(mTocManip ? tr("TOC manipulation supported by device") : tr("TOC manipulation not supported by device"));
    mpTocManip->setIcon(mTocManip ? ":label/green" : ":label/red");

    mpPcm2Mono->setStatusTip(mPcm2Mono ? tr("SP Mono supported by device") : tr("SP Mono not supported by device"));
    mpPcm2Mono->setIcon(mPcm2Mono ? ":label/green" : ":label/red");

    // disc summary: shown when a disc is loaded or its content changed
    // (reloads are frequent, the same summary isn't repeated)
    {
        const auto* dc = mpMDmodel->discConf();
        QString info;
        if (dc->mTotTime > 0)
        {
            auto mmss = [](int s) {
                return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
            };
            // SP capacity of a blank disc is a bit above its nominal length (74 min -> 74:59)
            const int     totMin = dc->mTotTime / 60;
            const QString kind   = (totMin < 66) ? QString("60") : (totMin < 77) ? QString("74")
                                 : (totMin < 82) ? QString("80") : QString::number(totMin);
            QString title = QJsonDocument::fromJson(j.toUtf8()).object().value("title").toString();
            if (title == "<untitled>") title.clear();

            // the used time is the music length (LP tracks count 2x / 4x their disc space),
            // the free time is disc space in SP: give the free time for each mode
            const int n = dc->mTrkCount;
            QString tracks = (n == 0) ? tr("empty") : (n == 1) ? tr("1 track") : tr("%1 tracks").arg(n);
            if (n > 0)
            {
                tracks += tr(" (%1 of music)").arg(mmss(dc->mUsedTime));
            }

            info = tr("%1-minute disc%2: %3, free: %4 SP / %5 LP2 / %6 LP4.")
                       .arg(kind)
                       .arg(title.isEmpty() ? QString() : QString(" \"%1\"").arg(title))
                       .arg(tracks)
                       .arg(mmss(dc->mFreeTime))
                       .arg(mmss(dc->mFreeTime * 2))
                       .arg(mmss(dc->mFreeTime * 4));
        }

        if (info != mLastDiscInfo)
        {
            mLastDiscInfo = info;
            if (!info.isEmpty())
            {
                logMessage(ePopUp::INFORMATION, tr("Disc loaded"), info);
            }
        }
    }

    if (!mIdTitles.isEmpty())
    {
        QTimer::singleShot(0, this, &MainWindow::writeIdTitles);
    }

    // the recorder is still reading the disc (TOC): no capacity, flags are
    // meaningless -> don't report "not writeable", reload a bit later
    const auto* dcf = mpMDmodel->discConf();
    const bool notReady = (dcf->mTotTime <= 0) && !dcf->mDevice.isEmpty() && (dcf->mDevice != "unknown")
                          && mpNetMD->deviceConnected();
    if (!notReady)
    {
        mNotReadyTries = 0;
    }
    else if (mLastOp == 0xff10)
    {
        mNotReadyTries = 0;
        setDevStatusText(tr("No disc"));
    }
    else if (++mNotReadyTries <= 15)
    {
        if (mNotReadyTries == 1)
        {
            logMessage(ePopUp::INFORMATION, tr("Disc"),
                       tr("The recorder is still reading the disc: the MD is reloaded automatically."));
        }
        QTimer::singleShot(2000, this, [this]() {
            if (!isBusy() && mWorkQueue.isEmpty() && mpNetMD->deviceConnected())
            {
                on_pushLoadMD_clicked();
            }
        });
    }
    else
    {
        mNotReadyTries = 0;
        logMessage(ePopUp::WARNING, tr("Disc"), tr("No disc, or the recorder can't read it."));
    }

    if (notReady)
    {
        // nothing to say about the disc yet
    }
    else if (!(mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITEABLE))
    {
        // read only disc
        delayedPopUp(ePopUp::INFORMATION, tr("Information"), tr("The MD in your drive isn't writeable.\n"
                                                                "Replace it with a writeable disc and reload the MD!"));
    }
    else if (mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITE_LOCK)
    {
        // write lock
        delayedPopUp(ePopUp::INFORMATION, tr("Information"), tr("The MD in your drive is write locked.\n"
                                                                "Remove the write lock and reload the MD!"));
    }

    int idx = ui->cbxTranferMode->currentIndex();
    idx = (idx < 0) ? 0 : idx;

    ui->cbxTranferMode->clear();

    for (int m = TransferMode::TM_TAO_START; m < TransferMode::TM_DAO_END; m++)
    {
        TransferMode tMode(m);

        if (tMode && tMode.supports(mTocManip, mSpUpload, mPcm2Mono))
        {
            QString name = tMode.name();
            if (tMode.isDao())
            {
                name += tr(" (Disc at once)");
            }
            ui->cbxTranferMode->addItem(QIcon(tMode.iconSrc()), name, m);
        }
    }

    ui->cbxTranferMode->setCurrentIndex(idx);

    enableDialogItems(true);
}

void MainWindow::on_pushInitCD_clicked()
{
    enableDialogItems(false);
    mpRipper->init(mpSettings->cddb());
}

void MainWindow::on_pushLoadMD_clicked()
{
    enableDialogItems(false);
    mpNetMD->start({CNetMD::NetMDCmd::DISCINFO});
}

//--------------------------------------------------------------------------
//! @brief      fill the NetMD device combo box
//--------------------------------------------------------------------------
void MainWindow::fillMDDeviceList()
{
    if (mpNetMD->busy())
    {
        return;
    }

    const QString wanted = mWantedDev;
    const CNetMD::MDDevices devs = mpNetMD->listDevices();
    bool wantedFound = wanted.isEmpty();

    ui->cbxMDDevice->blockSignals(true);
    ui->cbxMDDevice->clear();
    ui->cbxMDDevice->addItem(tr("Automatic (first device found)"), QString());

    for (const auto& d : devs)
    {
        QString text = QString("%1  [USB %2]").arg(d.mModel).arg(d.mId);
        if (d.mOpen)
        {
            text += QString("  - %1").arg(tr("connected"));
        }
        else if (d.mOtherTab)
        {
            text += QString("  - %1").arg(tr("used in another tab"));
        }
        ui->cbxMDDevice->addItem(QIcon(d.mOpen ? ":label/green" : (d.mOtherTab ? ":label/grey" : ":label/red")), text, d.mId);
        if (d.mOtherTab)
        {
            // can't be chosen here: it belongs to the other tab
            if (auto* m = qobject_cast<QStandardItemModel*>(ui->cbxMDDevice->model()))
            {
                if (QStandardItem* it = m->item(ui->cbxMDDevice->count() - 1))
                {
                    it->setFlags(it->flags() & ~Qt::ItemIsEnabled);
                }
            }
        }
        wantedFound = wantedFound || (d.mId == wanted);
    }

    if (!wantedFound)
    {
        // remembered device isn't plugged in -> keep it selectable
        ui->cbxMDDevice->addItem(QIcon(":label/red"), tr("%1 (not found)").arg(wanted), wanted);
    }

    int idx = ui->cbxMDDevice->findData(wanted);
    ui->cbxMDDevice->setCurrentIndex((idx < 0) ? 0 : idx);
    ui->cbxMDDevice->blockSignals(false);

    ui->pushDisconnectMD->setEnabled(ui->pushLoadMD->isEnabled() && mpNetMD->deviceConnected());
}


//--------------------------------------------------------------------------
// CSV title export / import, compatible with Web MiniDisc Pro
//--------------------------------------------------------------------------
namespace {
    //! transfer mode as stored in a project: the combo text ("SP", "LP2", ...) is the
    //! same for track and disc at once modes, so DAO modes get a "DAO " prefix
    QString modeKey(const QComboBox* cb, int idx)
    {
        if ((idx < 0) || (idx >= cb->count()))
        {
            return QString();
        }
        const TransferMode tm(cb->itemData(idx).toInt());
        return (tm.isDao() ? QString("DAO ") : QString()) + cb->itemText(idx);
    }

    //! combo index of a stored mode (-1: not supported); old files have no
    //! "DAO " prefix and mean the track at once mode
    int findModeKey(const QComboBox* cb, const QString& key)
    {
        for (int i = 0; i < cb->count(); i++)
        {
            if (modeKey(cb, i).compare(key.trimmed(), Qt::CaseInsensitive) == 0)
            {
                return i;
            }
        }
        return -1;
    }
    /// Web MiniDisc Pro CSV header (first entry is written, all are accepted)
    const QVector<QStringList> WMD_CSV_HEADER = {
        {"INDEX"}, {"GROUP RANGE"}, {"GROUP NAME"}, {"GROUP FULL WIDTH NAME"},
        {"NAME"}, {"FULL WIDTH NAME"}, {"HIMD ALBUM", "ALBUM"}, {"HIMD ARTIST", "ARTIST"},
        {"DURATION"}, {"ENCODING"}, {"BITRATE"}
    };

    /// old Web MiniDisc CSV header
    const QStringList WMD_CSV_HEADER_OLD = {
        "INDEX", "GROUP RANGE", "GROUP NAME", "GROUP FULL WIDTH NAME",
        "NAME", "FULL WIDTH NAME", "DURATION", "ENCODING"
    };

    /// placeholder used in the tree view for empty titles
    const QString UNTITLED = "<untitled>";

    /// project files: marker in the 12th field of the disc row (Web MiniDisc Pro
    /// ignores fields after BITRATE in data rows, so the file stays importable there)
    /// disc row:  ..., BITRATE, <marker>, <transfer mode>
    /// track row: ..., BITRATE, <absolute source path>, <source path relative to the CSV>
    const QString PROJECT_MARK = "NETMD-WIZARD-PRO-PROJECT-1";

    QString realTitle(const nlohmann::json& j, const char* key)
    {
        if (j.find(key) == j.end() || !j[key].is_string())
        {
            return QString();
        }
        QString s = QString::fromStdString(j[key].get<std::string>());
        return (s == UNTITLED) ? QString() : s;
    }

    int jsonInt(const nlohmann::json& j, const char* key, int def = 0)
    {
        return ((j.find(key) != j.end()) && j[key].is_number()) ? j[key].get<int>() : def;
    }

    //! normalize a codec description: SPS, SPM, LP2, LP4 (empty = unknown)
    QString codecKind(const QString& codec, int kbps)
    {
        const QString c = codec.trimmed().toUpper();
        if (c.isEmpty()) return QString();
        if ((c == "SP") || (c == "SPS") || (c == "SP STEREO")) return "SPS";
        if ((c == "SPM") || (c == "MONO") || (c == "SP MONO")) return "SPM";
        if (c == "LP2") return "LP2";
        if (c == "LP4") return "LP4";
        if (c.startsWith("AT3") || c.startsWith("ATRAC3"))
        {
            if (kbps == 132) return "LP2";
            if (kbps == 66)  return "LP4";
            if (kbps == 105) return "LP105";
            return "AT3";
        }
        return c;
    }

    QString secsToText(int s)
    {
        return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
    }
}

void MainWindow::on_pushExportCSV_clicked()
{
    if ((mpMDmodel == nullptr) || mpMDmodel->discConf()->mDevice.isEmpty())
    {
        return;
    }

    nlohmann::json md = mpMDmodel->exportJson();
    QVector<QStringList> rows;

    QString discTitle = realTitle(md, "title");

    // disc row
    rows.append({"0", "0-0", "", "", discTitle, "", "", "",
                 QString::number(jsonInt(md, "used_frames")), "", ""});

    // collect tracks
    QMap<int, nlohmann::json> tracks; // key: track number (1-based)
    if (md.find("tracks") != md.end())
    {
        for (const auto& t : md["tracks"])
        {
            tracks.insert(jsonInt(t, "no") + 1, t);
        }
    }

    // groups (1-based first / last)
    struct Grp { QString name; int first; int last; };
    QVector<Grp> groups;
    if (md.find("groups") != md.end())
    {
        for (const auto& g : md["groups"])
        {
            int first = jsonInt(g, "first", -1);
            int last  = jsonInt(g, "last", -1);
            if (first < 1) continue;
            if (last < first) last = first;
            groups.append({realTitle(g, "name"), first, last});
        }
    }

    auto trackRow = [&](int no, const QString& range, const QString& grpName) {
        const nlohmann::json& t = tracks[no];
        int kbps = jsonInt(t, "kbps", -1);
        rows.append({QString::number(no), range, grpName, "",
                     realTitle(t, "name"), "", "", "",
                     QString::number(jsonInt(t, "secs")),
                     realTitle(t, "codec"),
                     (kbps < 0) ? QString() : QString::number(kbps)});
    };

    // ungrouped tracks first (like Web MiniDisc), then the groups
    for (auto it = tracks.cbegin(); it != tracks.cend(); it++)
    {
        bool grouped = false;
        for (const auto& g : groups)
        {
            if ((it.key() >= g.first) && (it.key() <= g.last)) { grouped = true; break; }
        }
        if (!grouped)
        {
            trackRow(it.key(), "", "");
        }
    }

    for (const auto& g : groups)
    {
        // Web MiniDisc writes 0-based track indexes in the group range
        QString range = QString("%1-%2").arg(g.first - 1).arg(g.last - 1);
        for (int no = g.first; no <= g.last; no++)
        {
            if (tracks.contains(no))
            {
                trackRow(no, range, g.name);
            }
        }
    }

    // blank MD: the project comes from the file list (titles in memory, files, transfer mode)
    QMap<int, QString> listSrc;
    const bool fromList = tracks.isEmpty();
    if (fromList)
    {
        rows.clear();
        if (!rowsFromFileList(rows, listSrc))
        {
            logMessage(ePopUp::WARNING, tr("Export"), tr("Nothing to export: the MD and the file list are empty."));
            return;
        }
        discTitle = rows[0][4];
    }

    // default name: artist-album-nmdwp.csv (disc title "Artist - Album[ - Suffix]")
    QStringList parts;
    for (const QString& part : (discTitle.isEmpty() ? QString("Disc") : discTitle).split(" - "))
    {
        if (!part.trimmed().isEmpty()) parts << part.trimmed();
    }
    // only artist and album: a suffix ("Artist - Album - Suffix") is dropped
    parts = parts.mid(0, 2);
    parts << "nmdwp";
    QString fName = parts.join('-');
    fName.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");

    QSettings set;
    QString dir = set.value("csv_dir", QDir::homePath()).toString();
    fName = QFileDialog::getSaveFileName(this, tr("Export project / titles"),
                                         QString("%1/%2.csv").arg(dir).arg(fName),
                                         tr("CSV files (*.csv)"));
    if (fName.isEmpty())
    {
        return;
    }
    set.setValue("csv_dir", QFileInfo(fName).absolutePath());

    // project part: source files of the tracks (if known) + transfer mode
    QMap<int, QString> src;
    QString mode;
    if (fromList)
    {
        src  = listSrc;
        mode = modeKey(ui->cbxTranferMode, ui->cbxTranferMode->currentIndex());
    }
    else
    {
        QMap<int, int> mdSecs;
        for (auto it = tracks.cbegin(); it != tracks.cend(); it++)
        {
            mdSecs.insert(it.key(), jsonInt(it.value(), "secs"));
        }
        src  = mdSourceFiles(mdSecs);
        mode = mMdSourcesMode.isEmpty() ? modeKey(ui->cbxTranferMode, ui->cbxTranferMode->currentIndex()) : mMdSourcesMode;
    }
    const QDir csvDir = QFileInfo(fName).absoluteDir();

    if (!src.isEmpty())
    {
        rows[0] << PROJECT_MARK << mode;
        for (int i = 1; i < rows.size(); i++)
        {
            const int no = rows[i][0].toInt();
            if (src.contains(no))
            {
                rows[i] << QDir::fromNativeSeparators(src[no])
                        << QDir::fromNativeSeparators(csvDir.relativeFilePath(src[no]));
            }
        }
    }

    QStringList lines;
    QStringList hdr;
    for (const auto& h : WMD_CSV_HEADER)
    {
        hdr << h.first();
    }
    lines << hdr.join(',');

    for (const auto& r : rows)
    {
        QStringList esc;
        for (const auto& f : r)
        {
            esc << QString(f).replace(",", "\\,");
        }
        lines << esc.join(',');
    }

    QSaveFile f(fName);
    if (f.open(QIODevice::WriteOnly))
    {
        f.write(lines.join('\n').toUtf8());
        if (f.commit())
        {
            if (src.isEmpty())
            {
                logMessage(ePopUp::INFORMATION, tr("Export"),
                           tr("Titles exported to %1 (source files unknown: titles only).").arg(fName));
            }
            else
            {
                logMessage(ePopUp::INFORMATION, tr("Export"),
                           tr("Project exported to %1 (%2 of %3 tracks with source file, mode %4).")
                           .arg(fName).arg(src.size()).arg(rows.size() - 1).arg(mode));
            }
            return;
        }
    }
    logMessage(ePopUp::CRITICAL, tr("Error"), tr("Can't write file %1!").arg(fName));
}

void MainWindow::on_pushSplitDAO_clicked()
{
    if ((mpMDmodel == nullptr) || mpNetMD->busy() || !mpNetMD->deviceConnected())
    {
        return;
    }

    if (!mTocManip)
    {
        logMessage(ePopUp::WARNING, tr("Split DAO track"), tr("Your device doesn't support TOC manipulation."));
        return;
    }

    CCDItemModel* pCD = ui->tableViewCD->myModel();
    if ((pCD == nullptr) || (pCD->rowCount() < 2))
    {
        logMessage(ePopUp::WARNING, tr("Split DAO track"),
                             tr("Please load the CD (or the CUE sheet) the DAO track was made from first."));
        return;
    }

    nlohmann::json md = mpMDmodel->exportJson();
    if ((md.find("tracks") == md.end()) || (md["tracks"].size() != 1))
    {
        logMessage(ePopUp::WARNING, tr("Split DAO track"),
                             tr("The MD has to contain exactly one track (the DAO track) to be split."));
        return;
    }

    // DAO is done from the original CD -> revert any change in track order / count
    if (mTracksBackup.listType() == c2n::AudioTracks::CD)
    {
        revertCDEntries();
        pCD = ui->tableViewCD->myModel();
    }

    const nlohmann::json mdTrack = md["tracks"][0];
    const int mdSecs = jsonInt(mdTrack, "secs");
    const bool mono  = (realTitle(mdTrack, "codec") == "SPM");

    CNetMD::TocData tocData;
    double cdSecs = 0.0;

    for (int r = 0; r < pCD->rowCount(); r++)
    {
        const QModelIndex idxTitle = pCD->index(r, 0);
        const QModelIndex idxTime  = pCD->index(r, 1);
        const double len = idxTime.data(Qt::UserRole).toDouble();
        const std::time_t tStamp = idxTime.data(CCDItemModel::TSTAMP_ROLE).toDateTime().toTime_t();

        if (tocData.isEmpty())
        {
            // disc title / -length first
            tocData.append({static_cast<const char*>(utf8ToMd(ui->lineCDTitle->text())),
                            blocksToMs(pCD->audioLength()), tStamp});
        }

        tocData.append({static_cast<const char*>(utf8ToMd(idxTitle.data().toString())),
                        static_cast<uint32_t>(std::round(len * 1000.0)), tStamp});
        cdSecs += len;
    }

    QString question = tr("Split the MD track into %1 tracks using the track list on the left?\n"
                          "The TOC of the MD will be rewritten.").arg(pCD->rowCount());

    if (qAbs(cdSecs - mdSecs) >= 2.0)
    {
        question += "\n\n" + tr("Warning: the MD track lasts %1, the track list %2. "
                                "Make sure it is the CD the DAO track was made from!")
                                .arg(secsToText(mdSecs)).arg(secsToText(static_cast<int>(cdSecs + 0.5)));
    }

    if (QMessageBox::question(this, tr("Split DAO track"), question) != QMessageBox::Yes)
    {
        return;
    }

    enableDialogItems(false);
    ui->labMDTransfer->setText(tr("TOC edit: "));
    ui->progressMDTransfer->setValue(0);
    mSplitRunning = true;
    // always reset the device after the TOC edit: without reset the device keeps
    // the old TOC in memory and may write it back to disc (-> TOC error)
    mpNetMD->start(tocData, true, mono);
}

void MainWindow::on_pushWriteTOC_clicked()
{
    if (mpNetMD->busy() || !mpNetMD->deviceConnected())
    {
        return;
    }
    enableDialogItems(false);
    mStopRunning = true;
    mpNetMD->start({CNetMD::NetMDCmd::EJECT});
}

//--------------------------------------------------------------------------
// Download tracks from MD to FLAC (toolchain/md_download helper, Node.js,
// netmd-exploits = Web MiniDisc Pro homebrew download code)
//--------------------------------------------------------------------------
namespace
{
    QString mdHelperScript()
    {
#ifdef Q_OS_MAC
        // in the app bundle the helper's scripts live in Contents/Resources
        return QDir(QApplication::applicationDirPath() + "/../Resources/md_download").absolutePath() + "/md_download.js";
#else
        return QApplication::applicationDirPath() + "/toolchain/md_download/md_download.js";
#endif
    }

    QString mdHelperNode()
    {
#ifdef Q_OS_WIN
        const QString node = QApplication::applicationDirPath() + "/toolchain/node.exe";
#else
        const QString node = QApplication::applicationDirPath() + "/toolchain/node";     // bundled in the Mac app
#endif
        return QFile::exists(node) ? node : QString("node");
    }

    QString cleanFileName(QString s)
    {
        s.replace(QRegularExpression(R"([<>:"/\\|?*\x00-\x1f])"), "_");
        s = s.simplified();
        while (s.endsWith('.') || s.endsWith(' ')) s.chop(1);
        return s;
    }
}

void MainWindow::on_pushDownloadMD_clicked()
{
    if ((mpMDmodel == nullptr) || mpNetMD->busy() || !mpNetMD->deviceConnected() || (mpDlProc != nullptr))
    {
        return;
    }

    const QString appDir = QApplication::applicationDirPath();
    const QString script = mdHelperScript();
    const QString dlDir  = QFileInfo(script).absolutePath();
    const QString node   = mdHelperNode();
    if (!QFile::exists(script))
    {
        logMessage(ePopUp::WARNING, tr("Download tracks"), tr("Helper not found:<br>%1").arg(script));
        c2n::playErrorSound(mpSettings->errorSound());
        return;
    }

    nlohmann::json md = mpMDmodel->exportJson();

    // disc title "Artist - Album[ - suffix]" -> artist / album
    QString discArtist, discAlbum;
    {
        QStringList parts = realTitle(md, "title").split(" - ");
        if (parts.size() >= 2)
        {
            discArtist = parts.at(0).trimmed();
            discAlbum  = parts.at(1).trimmed();
        }
        else if (!parts.isEmpty())
        {
            discAlbum = parts.at(0).trimmed();
        }
    }

    // tracks: selected ones, else all
    QSet<int> selected;
    for (const auto& idx : ui->treeView->selectionModel()->selectedIndexes())
    {
        int no = idx.sibling(idx.row(), 0).data(CMDTreeModel::TrackNoRole).toInt();
        if (no >= 0) selected.insert(no);
    }

    QMap<int, QString> titles; // 0-based track -> title
    if (md.find("tracks") != md.end())
    {
        for (const auto& t : md["tracks"])
        {
            titles.insert(jsonInt(t, "no"), realTitle(t, "name"));
        }
    }
    if (titles.isEmpty())
    {
        return;
    }

    QSettings set;
    QString dir = QFileDialog::getExistingDirectory(this, tr("Download tracks to ..."),
                                                    set.value("download_dir", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString());
    if (dir.isEmpty())
    {
        return;
    }
    set.setValue("download_dir", dir);

    const int total  = titles.size();
    const int digits = (total > 99) ? 3 : 2;

    nlohmann::json job;
    job["device"] = mpNetMD->currentDeviceId().toStdString();
    job["ffmpeg"] = QDir::toNativeSeparators(appDir + "/toolchain/ffmpeg.exe").toStdString();
    job["tmpDir"] = QDir::tempPath().toStdString();
    job["tracks"] = nlohmann::json::array();

    for (auto it = titles.cbegin(); it != titles.cend(); ++it)
    {
        if (!selected.isEmpty() && !selected.contains(it.key())) continue;

        QString title  = it.value().trimmed();
        QString artist = discArtist;

        // track titles are often "Artist - Title"
        if (!artist.isEmpty() && (artist.compare("Various Artists", Qt::CaseInsensitive) != 0)
            && title.startsWith(artist + " - ", Qt::CaseInsensitive))
        {
            title = title.mid(artist.size() + 3).trimmed();
        }
        else if (title.contains(" - ") && (artist.isEmpty() || (artist.compare("Various Artists", Qt::CaseInsensitive) == 0)))
        {
            artist = title.section(" - ", 0, 0).trimmed();
            title  = title.section(" - ", 1).trimmed();
        }
        if (title.isEmpty()) title = tr("Track %1").arg(it.key() + 1);

        QString num  = QString("%1").arg(it.key() + 1, digits, 10, QChar('0'));
        QString name = (!artist.isEmpty() && !discAlbum.isEmpty())
                     ? QString("%1 %2 - %3 - %4").arg(num, artist, discAlbum, title)
                     : QString("%1 %2").arg(num, title);

        nlohmann::json t;
        t["track"] = it.key();
        t["out"]   = QDir(dir).filePath(cleanFileName(name) + ".flac").toStdString();
        nlohmann::json meta;
        meta["title"] = title.toStdString();
        if (!artist.isEmpty())     meta["artist"] = artist.toStdString();
        if (!discAlbum.isEmpty())  meta["album"]  = discAlbum.toStdString();
        if (!discArtist.isEmpty()) meta["album_artist"] = discArtist.toStdString();
        meta["track"] = QString("%1/%2").arg(it.key() + 1).arg(total).toStdString();
        t["meta"] = meta;
        job["tracks"].push_back(t);
    }

    mDlCount = static_cast<int>(job["tracks"].size());
    if (mDlCount == 0)
    {
        return;
    }

    mDlJobFile = QDir::temp().filePath(QString("netmd_wizard_download_%1.json").arg(uniqueTempTag()));
    QFile jf(mDlJobFile);
    if (!jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        logMessage(ePopUp::WARNING, tr("Download tracks"), tr("Can't write %1").arg(mDlJobFile));
        c2n::playErrorSound(mpSettings->errorSound());
        return;
    }
    jf.write(QByteArray::fromStdString(job.dump(2)));
    jf.close();

    // release the recorder: the helper opens it itself
    enableDialogItems(false);
    mpNetMD->disconnectDevice();
    mpMDDevice->setText(tr("Downloading ..."));
    ui->labMDTransfer->setText(tr("MD-Download: "));
    ui->progressMDTransfer->setValue(0);

    mDlDone = 0;
    mDlErrors.clear();
    mDlBuf.clear();
    mDlDir = dir;

    mpDlProc = new QProcess(this);
    mpDlProc->setWorkingDirectory(dlDir);
    connect(mpDlProc, &QProcess::readyReadStandardOutput, this, &MainWindow::downloadOutput);
    connect(mpDlProc, &QProcess::readyReadStandardError, this, [this]() {
        for (const auto& l : QString::fromUtf8(mpDlProc->readAllStandardError()).split('\n', Qt::SkipEmptyParts))
        {
            qInfo().noquote() << "md_download:" << l.trimmed();
        }
    });
    connect(mpDlProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &MainWindow::downloadFinished);
    qInfo() << "start" << node << script << "download" << mDlJobFile;
    mpDlProc->start(node, {script, "download", mDlJobFile});
    if (!mpDlProc->waitForStarted(5000))
    {
        mDlErrors << tr("Can't start %1").arg(node);
        downloadFinished(-1, QProcess::CrashExit);
    }
}

void MainWindow::downloadOutput()
{
    mDlBuf += mpDlProc->readAllStandardOutput();
    int nl;
    while ((nl = mDlBuf.indexOf('\n')) >= 0)
    {
        QByteArray line = mDlBuf.left(nl).trimmed();
        mDlBuf.remove(0, nl + 1);
        QJsonObject o = QJsonDocument::fromJson(line).object();
        const QString ev = o.value("ev").toString();

        if (ev == "progress")
        {
            const int idx = o.value("index").toInt();
            const int tot = qMax(1, o.value("total").toInt());
            const double part = qBound(0.0, o.value("read").toDouble() / tot, 1.0);
            ui->progressMDTransfer->setValue(qRound((idx + part) * 100.0 / mDlCount));
            ui->labMDTransfer->setText(tr("MD-Download %1/%2: ").arg(idx + 1).arg(mDlCount));
        }
        else if (ev == "status")
        {
            qInfo().noquote() << "md_download:" << o.value("msg").toString();
            ui->statusbar->showMessage(o.value("msg").toString(), 10000);
        }
        else if (ev == "done")
        {
            mDlDone++;
            ui->progressMDTransfer->setValue(qRound((o.value("index").toInt() + 1) * 100.0 / mDlCount));
        }
        else if (ev == "error")
        {
            QString msg = o.value("msg").toString();
            if (o.contains("index")) msg = tr("Track %1: %2").arg(o.value("index").toInt() + 1).arg(msg);
            qWarning().noquote() << "md_download:" << msg;
            mDlErrors << msg;
        }
    }
}

void MainWindow::downloadFinished(int exitCode, QProcess::ExitStatus)
{
    if (mpDlProc != nullptr)
    {
        downloadOutput();
        mpDlProc->deleteLater();
        mpDlProc = nullptr;
    }
    QFile::remove(mDlJobFile);
    qInfo() << "md_download finished, exit code" << exitCode << "done" << mDlDone << "of" << mDlCount;

    QString text = tr("%1 of %2 track(s) saved as FLAC in:<br><b>%3</b>").arg(mDlDone).arg(mDlCount).arg(QDir::toNativeSeparators(mDlDir));
    if (!mDlErrors.isEmpty())
    {
        text += "<br><br>" + mDlErrors.join("<br>");
    }
    // a crashed helper reports no error: count the saved tracks, too
    const bool ok = mDlErrors.isEmpty() && (exitCode == 0) && (mDlDone == mDlCount);
    delayedPopUp(ok ? ePopUp::INFORMATION : ePopUp::WARNING, tr("Download tracks"), text);
    if (ok)
    {
        c2n::playDoneSound(mpSettings->doneSound());
    }
    else
    {
        c2n::playErrorSound(mpSettings->errorSound());
    }

    // reconnect the recorder and reload the disc
    on_pushLoadMD_clicked();
}

void MainWindow::on_pushImportCSV_clicked()
{
    if ((mpMDmodel == nullptr) || mpMDmodel->discConf()->mDevice.isEmpty() || mpNetMD->busy())
    {
        return;
    }

    QSettings set;
    QString fName = QFileDialog::getOpenFileName(this, tr("Import project / titles"),
                                                 set.value("csv_dir", QDir::homePath()).toString(),
                                                 tr("CSV files (*.csv)"));
    if (!fName.isEmpty())
    {
        importCsvFile(fName);
    }
}

void MainWindow::importCsvFile(const QString& fName)
{
    QSettings().setValue("csv_dir", QFileInfo(fName).absolutePath());

    QFile f(fName);
    if (!f.open(QIODevice::ReadOnly))
    {
        logMessage(ePopUp::CRITICAL, tr("Error"), tr("Can't open file %1!").arg(fName));
        return;
    }

    const QString text = QString::fromUtf8(f.readAll());
    f.close();

    // parse: one record per line, ',' separates, '\,' is a literal comma
    QVector<QStringList> records;
    const QRegularExpression sep(R"((?<!\\),)");
    for (QString line : text.split('\n'))
    {
        line = line.trimmed();
        if (line.isEmpty()) continue;
        QStringList fields = line.split(sep);
        for (auto& fld : fields)
        {
            fld.replace("\\,", ",");
        }
        records.append(fields);
    }

    if (records.isEmpty())
    {
        logMessage(ePopUp::WARNING, tr("Import"), tr("Empty CSV file"));
        return;
    }

    // backwards compatibility
    if (records[0] == WMD_CSV_HEADER_OLD)
    {
        records[0].clear();
        for (const auto& h : WMD_CSV_HEADER) records[0] << h.first();
        for (int i = 1; i < records.size(); i++)
        {
            records[i].insert(6, "");  // ALBUM
            records[i].insert(6, "");  // ARTIST
            records[i].append("");     // BITRATE
        }
    }

    bool malformed = records[0].size() > WMD_CSV_HEADER.size();
    for (int i = 0; !malformed && (i < records[0].size()); i++)
    {
        malformed = !WMD_CSV_HEADER[i].contains(records[0][i]);
    }

    if (malformed)
    {
        logMessage(ePopUp::WARNING, tr("Import"), tr("Malformed CSV file"));
        return;
    }

    // a new file replaces titles kept in memory
    mMemo.clear();
    mMemoDisc.clear();

    // project file (source files + transfer mode)? Otherwise / on request: titles only
    if (importProject(records, fName))
    {
        return;
    }

    // blank MD: nothing to rename, keep the titles for the files of the file list
    if (mdTrackCount() == 0)
    {
        for (int r = 1; r < records.size(); r++)
        {
            QStringList rec = records[r];
            while (rec.size() < WMD_CSV_HEADER.size()) rec << "";
            const int index = rec[0].trimmed().toInt();
            if (index == 0)
            {
                mMemoDisc = rec[4];
            }
            else if (index > 0)
            {
                mMemo.append({index, rec[4], QString(rec[1]).remove(' '), rec[2]});
            }
        }
        std::sort(mMemo.begin(), mMemo.end(), [](const MemoTrack& a, const MemoTrack& b) { return a.mIndex < b.mIndex; });

        if (mMemo.isEmpty() && mMemoDisc.isEmpty())
        {
            logMessage(ePopUp::WARNING, tr("Import"), tr("No titles in %1").arg(QFileInfo(fName).fileName()));
            return;
        }

        logMessage(ePopUp::INFORMATION, tr("Import"),
                   tr("The MD is blank: titles of %n track(s) kept in memory. Add the audio files to the "
                      "file list (same order), choose the transfer mode, then Export project to convert "
                      "the file or Transfer.", nullptr, mMemo.size()));
        applyMemoTitles();
        return;
    }

    // current disc content
    nlohmann::json md = mpMDmodel->exportJson();
    QMap<int, nlohmann::json> tracks; // 0-based
    if (md.find("tracks") != md.end())
    {
        for (const auto& t : md["tracks"])
        {
            tracks.insert(jsonInt(t, "no"), t);
        }
    }

    CNetMD::TitleImport imp;
    imp.mDiscTitle = realTitle(md, "title");
    QSet<QString> addedRanges;

    // pass 1: check every track against the disc, then ask once
    QStringList problems;
    QSet<int> mismatching;     // CSV track numbers (1-based)
    int csvTracks = 0;

    for (int r = 1; r < records.size(); r++)
    {
        QStringList rec = records[r];
        while (rec.size() < WMD_CSV_HEADER.size()) rec << "";
        const int index = rec[0].trimmed().toInt();
        if (index == 0) continue;
        csvTracks++;

        const int duration    = rec[8].trimmed().toInt();
        const QString codec   = rec[9].trimmed();
        const QString bitrate = rec[10].trimmed();
        const QString csvDesc = QString("%1 %2%3").arg(secsToText(duration)).arg(codec)
                                    .arg(bitrate.isEmpty() ? QString() : QString(" %1 kbps").arg(bitrate));

        if (!tracks.contains(index - 1))
        {
            problems << tr("Track %1 \"%2\" (%3): not on the disc, skipped").arg(index).arg(rec[4]).arg(csvDesc);
            continue;
        }

        const nlohmann::json& t = tracks[index - 1];
        const int curSecs      = jsonInt(t, "secs");      // 0 = unknown
        const QString curCodec = realTitle(t, "codec");   // empty = unknown
        const int curKbps      = jsonInt(t, "kbps", -1);  // -1 = unknown

        // lengths differ a little from disc to disc: up to 2 s is fine
        const bool badTime  = (curSecs > 0) && (duration > 0) && (qAbs(curSecs - duration) > 2);
        // old Web MiniDisc files say "SP", "LP2", ... instead of "SPS", "AT3" + bitrate
        const QString csvKind = codecKind(codec, bitrate.toInt());
        const QString curKind = codecKind(curCodec, curKbps);
        auto isAt3 = [](const QString& k) { return k.startsWith("LP") || (k == "AT3"); };
        const bool badCodec = !csvKind.isEmpty() && !curKind.isEmpty() && (csvKind != curKind)
                              && !(((csvKind == "AT3") || (curKind == "AT3")) && isAt3(csvKind) && isAt3(curKind));

        if (badTime || badCodec)
        {
            mismatching.insert(index);
            problems << tr("Track %1 \"%2\": file says %3, disc has %4")
                        .arg(index).arg(rec[4]).arg(csvDesc)
                        .arg(QString("%1 %2%3").arg(secsToText(curSecs)).arg(curCodec)
                             .arg((curKbps > 0) ? QString(" %1 kbps").arg(curKbps) : QString()));
        }
    }

    if ((tracks.size() != csvTracks) || !problems.isEmpty())
    {
        QString text;
        if (tracks.size() != csvTracks)
        {
            text = tr("The CSV file describes %1 tracks, the disc has %2 tracks.").arg(csvTracks).arg(tracks.size());
        }
        if (!mismatching.isEmpty())
        {
            if (!text.isEmpty()) text += "\n";
            text += tr("%n track(s) don't match the file (length / mode).", nullptr, mismatching.size());
        }
        text += "\n\n" + tr("Import the titles anyway?");

        QMessageBox box(QMessageBox::Question, tr("Import"), text, QMessageBox::NoButton, this);
        if (problems.size() <= 12)
        {
            box.setInformativeText(problems.join('\n'));
        }
        else
        {
            box.setInformativeText(tr("See details."));
            box.setDetailedText(problems.join('\n'));
        }
        QPushButton* all  = box.addButton(tr("Import all"), QMessageBox::AcceptRole);
        QPushButton* skip = mismatching.isEmpty() ? nullptr
                          : box.addButton(tr("Skip mismatching tracks"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(all);
        box.exec();

        if ((box.clickedButton() != all) && ((skip == nullptr) || (box.clickedButton() != skip)))
        {
            return;
        }
        if (box.clickedButton() == all)
        {
            mismatching.clear();
        }
    }

    // pass 2: build the import
    for (int r = 1; r < records.size(); r++)
    {
        QStringList rec = records[r];
        while (rec.size() < WMD_CSV_HEADER.size()) rec << "";

        const int index      = rec[0].trimmed().toInt();
        const QString gRange = QString(rec[1]).remove(' ');
        const QString grpName = rec[2];
        const QString name    = rec[4];

        if (index == 0)
        {
            imp.mDiscTitle = name;
            continue;
        }

        if (!tracks.contains(index - 1))
        {
            // track isn't part of the disc -> skip
            continue;
        }

        if (mismatching.contains(index))
        {
            continue;
        }

        if (!gRange.isEmpty() && !addedRanges.contains(gRange))
        {
            addedRanges.insert(gRange);
            const QStringList se = gRange.split('-');
            if (se.size() == 2)
            {
                // 0-based in CSV, 1-based in netmd++
                imp.mGroups.append({grpName, se[0].toInt() + 1, se[1].toInt() + 1});
            }
        }

        imp.mTracks.append({index - 1, name});
    }

    enableDialogItems(false);
    mpNetMD->start(imp);
}

int MainWindow::mdTrackCount() const
{
    if (mpMDmodel == nullptr)
    {
        return 0;
    }
    nlohmann::json md = mpMDmodel->exportJson();
    return ((md.find("tracks") != md.end()) && md["tracks"].is_array()) ? static_cast<int>(md["tracks"].size()) : 0;
}

QMap<int, QString> MainWindow::mdSourceFiles(const QMap<int, int>& mdSecs) const
{
    QMap<int, QString> res;
    auto near = [](int a, int b) { return (a <= 0) || (b <= 0) || (qAbs(a - b) <= 2); };

    // 1. tracks transferred in this session (still at their place: same length)
    for (auto it = mMdSources.cbegin(); it != mMdSources.cend(); it++)
    {
        if (mdSecs.contains(it.key()) && near(mdSecs[it.key()], it->mSecs))
        {
            res.insert(it.key(), it->mPath);
        }
    }

    // 2. the file list on the left describes the whole disc (same count, same lengths)
    const CCDItemModel* cd = ui->tableViewCD->myModel();
    if (res.isEmpty() && (cd != nullptr))
    {
        const c2n::AudioTracks at = cd->audioTracks();
        if ((at.listType() == c2n::AudioTracks::FILES) && (at.size() == mdSecs.size()) && !at.isEmpty())
        {
            bool ok = true;
            int i   = 0;
            for (auto it = mdSecs.cbegin(); ok && (it != mdSecs.cend()); it++, i++)
            {
                const int secs = qRound(static_cast<double>(at[i].mLbCount) / CDIO_CD_FRAMES_PER_SEC);
                ok = near(it.value(), secs) && !at[i].mFileName.isEmpty();
            }
            i = 0;
            for (auto it = mdSecs.cbegin(); ok && (it != mdSecs.cend()); it++, i++)
            {
                res.insert(it.key(), at[i].mFileName);
            }
        }
    }
    return res;
}

bool MainWindow::importProject(const QVector<QStringList>& records, const QString& csvFile)
{
    struct PTrack { int mIndex; QString mName; QString mRange; QString mGroup; QString mFile; };

    const QDir csvDir = QFileInfo(csvFile).absoluteDir();
    QString discName, modeName;
    bool isProject = false;
    QVector<PTrack> pt;
    QStringList missing;

    for (int r = 1; r < records.size(); r++)
    {
        QStringList rec = records[r];
        while (rec.size() < (WMD_CSV_HEADER.size() + 2)) rec << "";
        const int index = rec[0].trimmed().toInt();

        if (index == 0)
        {
            discName  = rec[4];
            isProject = (rec[11].trimmed() == PROJECT_MARK);
            modeName  = rec[12].trimmed();
            continue;
        }
        if (index < 0)
        {
            continue;
        }

        QString file;
        const QString abs = rec[11].trimmed();
        const QString rel = rec[12].trimmed();
        if (!abs.isEmpty() && QFileInfo::exists(abs))
        {
            file = QFileInfo(abs).absoluteFilePath();
        }
        else if (!rel.isEmpty() && QFileInfo::exists(csvDir.absoluteFilePath(rel)))
        {
            file = QFileInfo(csvDir.absoluteFilePath(rel)).absoluteFilePath();
        }

        if (file.isEmpty())
        {
            missing << QString("%1. %2").arg(index).arg(rec[4]);
        }
        pt.append({index, rec[4], QString(rec[1]).remove(' '), rec[2], file});
    }

    if (!isProject || pt.isEmpty())
    {
        return false;   // plain title file
    }

    if (eraseReloadMissing())
    {
        return true;    // nothing loaded: import again afterwards
    }

    std::sort(pt.begin(), pt.end(), [](const PTrack& a, const PTrack& b) { return a.mIndex < b.mIndex; });

    const int modeIdx   = findModeKey(ui->cbxTranferMode, modeName);
    const auto* conf    = mpMDmodel->discConf();
    const bool writable = (conf->mDiscFlags & eDiscFlags::WRITEABLE) && !(conf->mDiscFlags & eDiscFlags::WRITE_LOCK);
    const int base      = mdTrackCount();
    const bool canXfer  = missing.isEmpty() && writable && !isBusy();

    // what will happen
    QString text = tr("Project \"%1\": %n track(s), transfer mode %2.", nullptr, pt.size())
                   .arg(discName.isEmpty() ? tr("(no disc title)") : discName)
                   .arg(modeName.isEmpty() ? tr("(unknown)") : modeName);
    if (!missing.isEmpty())
    {
        text += "\n\n" + tr("%n source file(s) not found, the project can't be transferred:", nullptr, missing.size())
                + "\n" + missing.mid(0, 8).join('\n') + ((missing.size() > 8) ? "\n..." : "");
    }
    else if (!writable)
    {
        text += "\n\n" + tr("The MD isn't writeable: only the titles can be imported.");
    }
    else
    {
        if (modeIdx < 0)
        {
            text += "\n\n" + tr("This recorder doesn't support the mode %1, the current mode %2 will be used.")
                              .arg(modeName).arg(modeKey(ui->cbxTranferMode, ui->cbxTranferMode->currentIndex()));
        }
        if (base > 0)
        {
            text += "\n\n" + tr("The MD already holds %n track(s): the project is added after them.", nullptr, base);
        }
        text += "\n\n" + tr("Transfer: the file list on the left is replaced by the project files, "
                             "then the tracks are transferred and the titles and groups are written.");
    }

    QStringList details;
    for (const auto& t : pt)
    {
        details << QString("%1. %2   [%3]").arg(t.mIndex).arg(t.mName)
                   .arg(t.mFile.isEmpty() ? tr("missing") : QFileInfo(t.mFile).fileName());
    }

    QMessageBox box(QMessageBox::Question, tr("Import project"), text, QMessageBox::NoButton, this);
    box.setDetailedText(details.join('\n'));
    QPushButton* xfer   = canXfer ? box.addButton(tr("Transfer project"), QMessageBox::AcceptRole) : nullptr;
    QPushButton* titles = box.addButton(tr("Import titles only"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(xfer ? xfer : titles);
    box.exec();

    if (box.clickedButton() == titles)
    {
        return false;
    }
    if ((xfer == nullptr) || (box.clickedButton() != xfer))
    {
        return true;   // cancelled
    }

    // fill the file list
    QStringList files;
    for (const auto& t : pt)
    {
        files << t.mFile;
    }
    on_pushClearCD_clicked();
    catchDropped(files);

    CCDItemModel* cd = ui->tableViewCD->myModel();
    if ((cd == nullptr) || (cd->rowCount() != pt.size()))
    {
        logMessage(ePopUp::CRITICAL, tr("Import project"),
                   tr("Some project files can't be read as audio, nothing transferred."));
        return true;
    }

    for (int i = 0; i < pt.size(); i++)
    {
        cd->setData(cd->index(i, 0), pt[i].mName, Qt::EditRole);
    }
    ui->tableViewCD->viewport()->update();
    ui->lineCDTitle->setText(discName);

    if (modeIdx >= 0)
    {
        ui->cbxTranferMode->setCurrentIndex(modeIdx);
    }

    // titles + groups to write after the transfer (new tracks come after the present ones)
    nlohmann::json md = mpMDmodel->exportJson();
    CNetMD::TitleImport imp;
    const QString curTitle = realTitle(md, "title");
    imp.mDiscTitle = ((base == 0) || curTitle.isEmpty()) ? discName : curTitle;

    // keep the groups of the tracks already on the disc (the import wipes all groups)
    if (md.find("groups") != md.end())
    {
        for (const auto& g : md["groups"])
        {
            const int first = jsonInt(g, "first", -1);
            const int last  = jsonInt(g, "last", -1);
            if (first > 0)
            {
                imp.mGroups.append({realTitle(g, "name"), first, qMax(first, last)});
            }
        }
    }

    QMap<int, int> newNo;   // CSV index -> new MD track (1-based)
    for (int i = 0; i < pt.size(); i++)
    {
        newNo.insert(pt[i].mIndex, base + i + 1);
        imp.mTracks.append({base + i, pt[i].mName});
    }

    QSet<QString> ranges;
    for (const auto& t : pt)
    {
        if (t.mRange.isEmpty() || ranges.contains(t.mRange)) continue;
        ranges.insert(t.mRange);
        const QStringList se = t.mRange.split('-');
        if (se.size() != 2) continue;
        // 0-based CSV track indexes
        const int a = newNo.value(se[0].toInt() + 1, -1);
        const int b = newNo.value(se[1].toInt() + 1, -1);
        if ((a > 0) && (b >= a))
        {
            imp.mGroups.append({t.mGroup, a, b});
        }
    }

    mPendingProject    = imp;
    mHasPendingProject = true;
    logMessage(ePopUp::INFORMATION, tr("Import project"),
               tr("Project \"%1\" loaded, transfer starts.").arg(discName));

    on_pushTransfer_clicked();

    if (mWorkQueue.isEmpty())
    {
        // transfer didn't start (no space, cancelled, ...)
        mHasPendingProject = false;
    }
    return true;
}

//--------------------------------------------------------------------------
//! @brief      find titles on MusicBrainz: for the MD tracks, or (blank MD)
//!             for the file list
//--------------------------------------------------------------------------
void MainWindow::on_pushMusicBrainz_clicked()
{
    if (mpNetMD->busy())
    {
        return;
    }

    CCDItemModel* cd = ui->tableViewCD->myModel();
    const bool hasDisc = (mpMDmodel != nullptr) && !mpMDmodel->discConf()->mDevice.isEmpty()
                         && (mpMDmodel->discConf()->mDevice != "unknown") && mpNetMD->deviceConnected();
    const bool listOk = (cd != nullptr) && (cd->rowCount() > 0);
    bool mdOk         = hasDisc && (mdTrackCount() > 0);

    if (mdOk && (!(mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITEABLE)
                 || (mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITE_LOCK)))
    {
        logMessage(ePopUp::WARNING, tr("Find titles"), tr("The MD can't be written (protected or not writeable)."));
        if (!listOk)
        {
            return;
        }
        mdOk = false;
    }
    if (!mdOk && !listOk)
    {
        logMessage(ePopUp::INFORMATION, tr("Find titles"), tr("No tracks: load an MD with tracks or fill the file list."));
        return;
    }

    // the dialog can switch between MD and file list
    bool forMd = mdOk;
    while (findTitles(forMd, mdOk && listOk))
    {
        forMd = !forMd;
    }
}

//--------------------------------------------------------------------------
//! @brief      search dialog for the titles of the MD or the file list
//!
//! @param[in]  forMd  MD, else file list
//! @param[in]  both   the user can choose between them
//!
//! @return     true: show the dialog for the other one
//--------------------------------------------------------------------------
bool MainWindow::findTitles(bool forMd, bool both)
{
    CCDItemModel* cd = ui->tableViewCD->myModel();
    QVector<int> secs;
    QString hint;
    nlohmann::json md;
    if (forMd)
    {
        md   = mpMDmodel->exportJson();
        hint = realTitle(md, "title");
        for (const auto& t : md["tracks"])
        {
            secs.append(jsonInt(t, "secs"));
        }
    }
    else
    {
        const c2n::AudioTracks at = cd->audioTracks();
        hint = ui->lineCDTitle->text();
        for (int i = 0; i < at.size(); i++)
        {
            secs.append(qRound(static_cast<double>(at[i].mLbCount) / CDIO_CD_FRAMES_PER_SEC));
        }
    }

    int res;
    QStringList titles;
    QString disc;   // empty: keep the disc title
    int first;      // 0-based
    {
        CMusicBrainzDlg dlg(secs, hint, forMd ? tr("Write titles to MD") : tr("Apply to file list"), this);
        if (both)
        {
            dlg.offerTargets(forMd);
        }
        const bool canRecognise = !forMd || mpNetMD->homebrew();
        dlg.setRecognise(canRecognise, canRecognise
            ? tr("Recognise each track by its sound, like MusicBrainz Picard: for compilations no CD database knows")
            : tr("Not possible with this recorder: put the MD into a Sony portable that can download tracks (e.g. MZ-NE810)."));
        res    = dlg.exec();
        titles = dlg.titles();
        disc   = dlg.discTitle();
        first  = dlg.startTrack();
    }

    if (res == CMusicBrainzDlg::SWITCH_TARGET)
    {
        return true;
    }
    if (res == CMusicBrainzDlg::RECOGNISE)
    {
        if (forMd)
        {
            recogniseMd();
        }
        else
        {
            recogniseList();
        }
        return false;
    }
    if ((res != QDialog::Accepted) || (!forMd && (cd != ui->tableViewCD->myModel())))
    {
        return false;
    }

    const int n = qMin(titles.size(), secs.size() - first);

    if (forMd)
    {
        CNetMD::TitleImport imp;
        imp.mDiscTitle = disc.isEmpty() ? realTitle(md, "title") : disc;
        for (int i = 0; i < n; i++)
        {
            imp.mTracks.append({first + i, titles[i]});
        }
        logMessage(ePopUp::INFORMATION, tr("Find titles"),
                   tr("Writing %n title(s) from MusicBrainz to the MD.", nullptr, n));
        enableDialogItems(false);
        mpNetMD->start(imp);
    }
    else
    {
        for (int i = 0; i < n; i++)
        {
            cd->setData(cd->index(first + i, 0), titles[i], Qt::EditRole);
        }
        if (!disc.isEmpty())
        {
            ui->lineCDTitle->setText(disc);
        }
        ui->tableViewCD->viewport()->update();
        logMessage(ePopUp::INFORMATION, tr("Find titles"),
                   tr("%n title(s) from MusicBrainz set in the file list.", nullptr, n));
    }
    return false;
}

//--------------------------------------------------------------------------
//! @brief      recognise the tracks of the file list by their sound
//--------------------------------------------------------------------------
void MainWindow::recogniseList()
{
    CCDItemModel* cd = ui->tableViewCD->myModel();
    if (isBusy() || (cd == nullptr) || (cd->rowCount() == 0))
    {
        return;
    }

    CTrackIdDlg dlg(cd->audioTracks(), mpRipper, !mpSettings->noArtistInTitle(), this);
    // the list may be replaced while the dialog is open (MD or CD events)
    if ((dlg.exec() != QDialog::Accepted) || (cd != ui->tableViewCD->myModel()))
    {
        return;
    }

    const QStringList titles = dlg.titles();
    int n = 0;
    for (int i = 0; i < qMin(titles.size(), cd->rowCount()); i++)
    {
        if (!titles[i].isEmpty())
        {
            cd->setData(cd->index(i, 0), titles[i], Qt::EditRole);
            n++;
        }
    }
    ui->tableViewCD->viewport()->update();
    logMessage(ePopUp::INFORMATION, tr("Recognise tracks"), tr("%n title(s) set in the file list.", nullptr, n));
}

//--------------------------------------------------------------------------
//! @brief      recognise the tracks of the MD by their sound (recorders that
//!             allow the track download)
//--------------------------------------------------------------------------
void MainWindow::recogniseMd()
{
    if (isBusy() || (mpMDmodel == nullptr) || !mpNetMD->deviceConnected() || !mpNetMD->homebrew() || (mdTrackCount() == 0))
    {
        return;
    }
    if (!(mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITEABLE)
        || (mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITE_LOCK))
    {
        logMessage(ePopUp::WARNING, tr("Recognise tracks"), tr("The MD can't be written (protected or not writeable)."));
        return;
    }

    c2n::AudioTracks tracks;
    const nlohmann::json md = mpMDmodel->exportJson();
    for (const auto& t : md["tracks"])
    {
        c2n::STrackInfo ti(realTitle(t, "name"));
        ti.mCDTrackNo = jsonInt(t, "no");      // 0-based MD track
        ti.mLbCount   = static_cast<long>(jsonInt(t, "secs")) * CDIO_CD_FRAMES_PER_SEC;
        tracks.append(ti);
    }

    CTrackIdDlg::MdReader reader;
    reader.mNode   = mdHelperNode();
    reader.mScript = mdHelperScript();
    reader.mDevice = mpNetMD->currentDeviceId();

    // release the recorder: the helper opens it itself
    enableDialogItems(false);
    mpNetMD->disconnectDevice();

    mIdTitles.clear();
    CTrackIdDlg dlg(tracks, mpRipper, !mpSettings->noArtistInTitle(), this, reader);
    if (dlg.exec() == QDialog::Accepted)
    {
        const QStringList titles = dlg.titles();
        for (int i = 0; i < titles.size(); i++)
        {
            if (!titles[i].isEmpty())
            {
                mIdTitles.insert(tracks[i].mCDTrackNo, titles[i]);
            }
        }
        mIdTrackCount = tracks.size();
    }

    // reconnect; the titles are written when the disc is loaded
    on_pushLoadMD_clicked();
}

//--------------------------------------------------------------------------
//! @brief      write the recognised titles to the MD just loaded
//--------------------------------------------------------------------------
void MainWindow::writeIdTitles()
{
    if (mIdTitles.isEmpty() || (mpMDmodel == nullptr) || !mpNetMD->deviceConnected()
        || (mpMDmodel->discConf()->mTotTime <= 0))
    {
        return;     // not ready yet: the next load tries again
    }

    const QMap<int, QString> titles = mIdTitles;
    mIdTitles.clear();
    if (mdTrackCount() != mIdTrackCount)
    {
        logMessage(ePopUp::WARNING, tr("Recognise tracks"), tr("Another MD was inserted: no title written."));
        return;
    }

    logMessage(ePopUp::INFORMATION, tr("Recognise tracks"), tr("Writing %n title(s) to the MD.", nullptr, titles.size()));
    mIdReload = true;
    for (auto it = titles.cbegin(); it != titles.cend(); ++it)
    {
        mpNetMD->queueTitle({CNetMD::NetMDCmd::RENAME_TRACK, it.value(), "", "", static_cast<int16_t>(it.key() + 1)});
    }
}

void MainWindow::applyMemoTitles()
{
    CCDItemModel* cd = ui->tableViewCD->myModel();
    if ((mMemo.isEmpty() && mMemoDisc.isEmpty()) || (cd == nullptr)
        || (cd->audioTracks().listType() != c2n::AudioTracks::FILES))
    {
        return;
    }

    const int n = qMin(cd->rowCount(), mMemo.size());
    for (int i = 0; i < n; i++)
    {
        cd->setData(cd->index(i, 0), mMemo[i].mName, Qt::EditRole);
    }
    ui->tableViewCD->viewport()->update();

    if (!mMemoDisc.isEmpty())
    {
        ui->lineCDTitle->setText(mMemoDisc);
    }

    if ((cd->rowCount() > 0) && (cd->rowCount() != mMemo.size()))
    {
        logMessage(ePopUp::WARNING, tr("Titles"),
                   tr("The file list has %1 file(s), the titles in memory are for %2 track(s).")
                   .arg(cd->rowCount()).arg(mMemo.size()));
    }
}

bool MainWindow::rowsFromFileList(QVector<QStringList>& rows, QMap<int, QString>& src) const
{
    const CCDItemModel* cd = ui->tableViewCD->myModel();
    if (cd == nullptr)
    {
        return false;
    }
    const c2n::AudioTracks at = cd->audioTracks();
    if ((at.listType() != c2n::AudioTracks::FILES) || at.isEmpty())
    {
        return false;
    }

    const QString disc = ui->lineCDTitle->text().isEmpty() ? mMemoDisc : ui->lineCDTitle->text();
    rows.append({"0", "0-0", "", "", disc, "", "", "", "0", "", ""});

    for (int i = 0; i < at.size(); i++)
    {
        // title: as shown in the file list (memorized titles are already there)
        const QString name = cd->index(i, 0).data(Qt::EditRole).toString();
        const QString range = (i < mMemo.size()) ? mMemo[i].mRange : QString();
        const QString group = (i < mMemo.size()) ? mMemo[i].mGroup : QString();
        const int secs = qRound(static_cast<double>(at[i].mLbCount) / CDIO_CD_FRAMES_PER_SEC);
        rows.append({QString::number(i + 1), range, group, "", name.isEmpty() ? at[i].mTitle : name,
                     "", "", "", QString::number(secs), "", ""});
        if (!at[i].mFileName.isEmpty())
        {
            src.insert(i + 1, at[i].mFileName);
        }
    }
    return true;
}

void MainWindow::writePendingProject()
{
    if (!mHasPendingProject)
    {
        return;
    }

    // the recorder may still be busy (e.g. disc title): wait until it's idle
    auto* t = new QTimer(this);
    t->setInterval(300);
    connect(t, &QTimer::timeout, this, [this, t]() {
        if (mpNetMD->busy())
        {
            return;
        }
        t->stop();
        t->deleteLater();
        if (!mHasPendingProject || !mpNetMD->deviceConnected())
        {
            mHasPendingProject = false;
            return;
        }
        mHasPendingProject = false;
        logMessage(ePopUp::INFORMATION, tr("Import project"), tr("Writing the project titles and groups."));
        enableDialogItems(false);
        mpNetMD->start(mPendingProject);
    });
    t->start();
}

void MainWindow::on_cbxMDDevice_activated(int index)
{
    const QString id = ui->cbxMDDevice->itemData(index).toString();
    QSettings set;
    set.setValue("md_device", id);
    mWantedDev = id;
    mpNetMD->selectDevice(id);

    if (mpNetMD->deviceConnected())
    {
        statusBar()->showMessage(tr("Press \"(Re)-load MD\" to switch to the chosen device."), 5000);
    }
}

void MainWindow::on_pushDisconnectMD_clicked()
{
    if (mpNetMD->busy())
    {
        return;
    }

    stopPlayer(true);
    mpNetMD->disconnectDevice();

    // clear MD view
    recreateTreeView(CNetMD::EMPTY_JSON_RESP);
    mpMDDevice->setText(tr("Please re-load MD"));
    enableDialogItems(true);
    fillMDDeviceList();
}

void MainWindow::netMdJobDone(bool, int ret)
{
    if (mStopRunning)
    {
        mStopRunning = false;
        enableDialogItems(true);
        if (ret < 0)
        {
            delayedPopUp(ePopUp::WARNING, tr("Eject"), tr("The device didn't accept the EJECT command (%1).<br>"
                                                          "Click Disconnect, then press STOP on the device instead.").arg(ret));
        }
        else
        {
            delayedPopUp(ePopUp::INFORMATION, tr("Eject"),
                         tr("EJECT sent. The device writes the TOC (<b>TOC edit</b>) before the disc comes out:<br>"
                            "<b>don't unplug, eject or power off the device until the message disappeared!</b>"));
        }
    }

    if (mSplitRunning)
    {
        mSplitRunning = false;

        if (ret < 0)
        {
            enableDialogItems(true);
            delayedPopUp(ePopUp::CRITICAL, tr("Split DAO track"), tr("Error while editing the TOC (%1). See log file.").arg(ret));
        }
        else if (ret == CNetMD::TOCMANIP_DEV_RESET)
        {
            // device was reset and disc info re-loaded already
            ui->progressMDTransfer->setValue(100);
            delayedPopUp(ePopUp::INFORMATION, tr("Split DAO track"), tr("TOC edit done, the DAO track was split!"));
        }
        else
        {
            ui->progressMDTransfer->setValue(100);
            enableDialogItems(true);
            delayedPopUp(ePopUp::INFORMATION, tr("Split DAO track"),
                         tr("TOC edit done!<br><b>Please re-insert the minidisc in your device</b> and re-load the MD."));
        }
    }

    if (!mpNetMD->busy())
    {
        fillMDDeviceList();
    }
}

void MainWindow::mdTitling(CMDTreeModel::ItemRole role, QString title, int no)
{
    qDebug("Role: %d, Title: %s, Number: %d", static_cast<int>(role), static_cast<const char*>(title.toUtf8()), no);
    switch(role)
    {
    case CMDTreeModel::ItemRole::DISC:
        mpNetMD->queueTitle({CNetMD::NetMDCmd::RENAME_DISC, "", title});
        break;
    case CMDTreeModel::ItemRole::TRACK:
        mpNetMD->queueTitle({CNetMD::NetMDCmd::RENAME_TRACK, title, "", "", static_cast<int16_t>(no)});
        break;
    case CMDTreeModel::ItemRole::GROUP:
        mpNetMD->queueTitle({CNetMD::NetMDCmd::RENAME_GROUP, "", "", title, -1, -1, static_cast<int16_t>(no)});
        break;
    default:
        break;
    }
}

void MainWindow::ripFinished()
{
    if (mStopRequested || mWorkQueue.isEmpty())
    {
        // stopping: start nothing new (checkStopDone() cleans up)
        return;
    }

    using XEncCmd = CXEnc::XEncCmd;
    XEncCmd xencCmd = mTransferMode.xencCmd(useOtf());
    bool    noEnc   = xencCmd == XEncCmd::NONE;

    qInfo() << "Transfer Mode:" << static_cast<const char*>(mTransferMode) << "noEnc:" << noEnc;

    if (mTransferMode.isDao()) // DAO active
    {
        if (mWorkQueue.at(0).mStep == WorkStep::RIP)
        {
            if (xencCmd != XEncCmd::NONE)
            {
                // encoding needed
                mWorkQueue[0].mStep = WorkStep::RIPPED;
            }
            else
            {
                mWorkQueue[0].mStep = WorkStep::ENCODED;
            }
        }

        if (mWorkQueue.at(0).mStep == WorkStep::NONE)
        {
            mWorkQueue[0].mStep = WorkStep::RIP;
            ui->progressRip->setValue(0);
            mpRipper->extractTrack(-1, mWorkQueue.at(0).mFileName, mpSettings->paranoia());
        }
    }
    else
    {
        for (auto& j : mWorkQueue)
        {
            if (j.mStep == WorkStep::RIP)
            {
                j.mStep = noEnc ? WorkStep::ENCODED : WorkStep::RIPPED;
                break;
            }
        }

        for (auto& j : mWorkQueue)
        {
            if (j.mStep == WorkStep::NONE)
            {
                j.mStep = WorkStep::RIP;
                ui->progressRip->setValue(0);
                mpRipper->extractTrack(j.mCDTrackNo, j.mFileName, mpSettings->paranoia());
                break;
            }
        }
    }

    countLabel(ui->labelCDRip, WorkStep::NONE, tr("CD-RIP"));

    // do we need encoding?
    if (noEnc)
    {
        // no encoding
        transferFinished(true, 0);
    }
    else
    {
        // encoding
        encodeFinished(true);
    }
}

void MainWindow::encodeFinished(bool checkBusy)
{
    if (mStopRequested || mWorkQueue.isEmpty())
    {
        return;
    }

    if (!checkBusy || !mpXEnc->busy())
    {
        using XEncCmd = CXEnc::XEncCmd;
        XEncCmd xencCmd = mTransferMode.xencCmd(useOtf());

        if (mTransferMode.isDao())
        {
            if (mWorkQueue.at(0).mStep == WorkStep::ENCODE)
            {
                // atracdenc always misses 100% ;)
                ui->progressExtEnc->setValue(100);

                // mark all tracks as encoded
                for (auto& j : mWorkQueue)
                {
                    j.mStep = WorkStep::ENCODED;
                }
                transferFinished(true, 0);
                return;
            }

            if (mWorkQueue.at(0).mStep == WorkStep::RIPPED)
            {
                mWorkQueue[0].mStep = WorkStep::ENCODE;
                ui->progressExtEnc->setValue(0);
                mpXEnc->start(xencCmd, mWorkQueue,
                              static_cast<double>(ui->tableViewCD->myModel()->audioLength())
                              / static_cast<double>(CDIO_CD_FRAMES_PER_SEC),
                              mpSettings->at3tool());
            }
        }
        else
        {
            for (auto& j : mWorkQueue)
            {
                if (j.mStep == WorkStep::ENCODE)
                {
                    j.mStep = WorkStep::ENCODED;

                    // atracdenc always misses 100% ;)
                    ui->progressExtEnc->setValue(100);
                    break;
                }
            }

            for (auto& j : mWorkQueue)
            {
                if (j.mStep == WorkStep::RIPPED)
                {
                    j.mStep = WorkStep::ENCODE;
                    ui->progressExtEnc->setValue(0);
                    mpXEnc->start(xencCmd, j.mFileName, j.mLength,
                                  mpSettings->at3tool());
                    break;
                }
            }
        }

        countLabel(ui->labelExtEnc, WorkStep::RIPPED, tr("External-Encoder"));
        transferFinished(true, 0);
    }
}

//--------------------------------------------------------------------------
//! @brief      one transfer finished
//!
//! @param[in]  checkBusy  The check busy
//! @param[in]  ret        if given return value from last transfer
//--------------------------------------------------------------------------
void MainWindow::transferFinished(bool checkBusy, int ret)
{
    qInfo() << "checkBusy:" << checkBusy << "ret:" << ret;

    if (mStopRequested && !mWorkQueue.isEmpty())
    {
        // stopping: a track sent completely is on the MD, a cancelled one isn't.
        // Start nothing new (no next track, no TOC edit): checkStopDone() cleans up.
        for (auto& j : mWorkQueue)
        {
            if (j.mStep == WorkStep::TRANSFER)
            {
                j.mStep = (ret == 0) ? WorkStep::DONE : WorkStep::FAILED;
            }
        }
        return;
    }
    if ((!checkBusy || !mpNetMD->busy()) && !mWorkQueue.isEmpty())
    {
        QString labText = tr("MD-Transfer");
        int dc = 0;
        using NetMDCmd = CNetMD::NetMDCmd;
        NetMDCmd netMdCmd  = mTransferMode.netMDCmd(useOtf());

        if (ret < 0)
        {
            mHasPendingProject = false;
            mPendingSrc.clear();
            QString unreadable;     // the track to send was never written: the recorder isn't to blame
            for (auto& t : mWorkQueue)
            {
                if ((t.mStep == WorkStep::TRANSFER) && !QFile::exists(t.mFileName))
                {
                    unreadable = t.mTitle;
                }

                // mark all tracks as failed
                t.mStep = WorkStep::FAILED;

                if (QFile::exists(t.mFileName))
                {
                    QFile::remove(t.mFileName);
                }
            }

            // the transfer is over: the button shows "Transfer" again
            mWorkQueue.clear();
            mRecResult = RecState::FAILED;
            mpRipper->removeTemp();
            enableDialogItems(true);
            if (!unreadable.isNull())
            {
                delayedPopUp(ePopUp::CRITICAL, tr("Transfer Error!"),
                             tr("The audio of \"%1\" couldn't be read, nothing was sent to the recorder. "
                                "Check the audio file, or convert it to another format (e.g. FLAC).").arg(unreadable));
            }
            else if (ret == netmd::NETMDERR_CMD_INVALID)
            {
                // the recorder got all data but refused to record it
                delayedPopUp(ePopUp::CRITICAL, tr("Transfer Error!"),
                             tr("The recorder refused the track after receiving it: it couldn't write it to the disc. "
                                "Check the disc: erase it in the recorder or try another MD."));
            }
            else if (ret == netmd::NETMDERR_NOTREADY)
            {
                delayedPopUp(ePopUp::CRITICAL, tr("Transfer Error!"),
                             tr("The recorder wasn't ready, nothing was sent. If it doesn't answer any more, unplug and "
                                "re-plug its USB cable, re-load the MD, then start the transfer again."));
            }
            else
            {
                delayedPopUp(ePopUp::CRITICAL, tr("Transfer Error!"),
                             tr("The transfer failed: the recorder stopped answering or refused the track. Unplug and re-plug "
                                "its USB cable, re-load the MD, then start the transfer again. If it fails again, check "
                                "the recorder's battery and try another MD."));
            }
            c2n::playErrorSound(mpSettings->errorSound());
            return;
        }

        if (mTransferMode.tocManip())
        {
            if (mWorkQueue.at(0).mStep == WorkStep::DONE)
            {
                ui->progressMDTransfer->setValue(100);

                for (auto& t : mWorkQueue)
                {
                    // mark all tracks as done
                    t.mStep = WorkStep::DONE;
                }

                // add to MD list
                if (ret != CNetMD::TOCMANIP_DEV_RESET) // TOC Manipulation done, device reset done
                {
                    addMDTrack(1, tr("Re-insert MD for content!"), 60.00);
                }
            }
            else if (mWorkQueue.at(0).mStep == WorkStep::TRANSFER)
            {
                mWorkQueue[0].mStep = WorkStep::DONE;

                CNetMD::TocData tocData;

                // add disc name / -length to TOC data
                tocData.append({static_cast<const char*>(utf8ToMd(ui->lineCDTitle->text())),
                                blocksToMs(ui->tableViewCD->myModel()->audioLength()), mWorkQueue[0].mUxTStamp});

                for (auto& t : mWorkQueue)
                {
                    // add track name / -length to TOC data
                    tocData.append({static_cast<const char*>(utf8ToMd(t.mTitle)),
                                    static_cast<uint32_t>(std::round(t.mLength * 1000.0)), t.mUxTStamp});
                }

                labText = tr("TOC edit");
                ui->progressMDTransfer->setValue(0);

                // start TOC manipulation (can't be stopped)
                mpNetMD->start(tocData, useDevReset(), mTransferMode.isMono());
                updateTransferButton();
            }
            else if (mWorkQueue.at(0).mStep == WorkStep::ENCODED)
            {
                auto& disc = mWorkQueue[0];
                disc.mStep = WorkStep::TRANSFER;

                ui->progressMDTransfer->setValue(0);
                mpNetMD->start({netMdCmd, disc.mFileName, "DAO All in One!"});
            }
        }
        else
        {
            for (auto& j : mWorkQueue)
            {
                if (j.mStep == WorkStep::TRANSFER)
                {
                    j.mStep = WorkStep::DONE;
                    addMDTrack(mpMDmodel->discConf()->mTrkCount, j.mTitle, j.mLength);
                    break;
                }
            }

            for (auto& j : mWorkQueue)
            {
                if (j.mStep == WorkStep::ENCODED)
                {
                    j.mStep = WorkStep::TRANSFER;
                    ui->progressMDTransfer->setValue(0);
                    mpNetMD->start({netMdCmd, j.mFileName, j.mTitle});
                    break;
                }
            }
        }

        for (auto& j : mWorkQueue)
        {
            if (j.mStep == WorkStep::DONE)
            {
                dc ++;
            }
        }

        countLabel(ui->labMDTransfer, WorkStep::ENCODED, labText);

        if (dc == mWorkQueue.size())
        {
            if (mTransferMode.isLP())
            {
                if (mpSettings->lpTrackGroup())
                {
                    addMDGroup(ui->lineCDTitle->text(),
                               static_cast<int16_t>(mpMDmodel->discConf()->mTrkCount - mWorkQueue.size() + 1),
                               static_cast<int16_t>(mpMDmodel->discConf()->mTrkCount));
                }
            }
            else
            {
                if (mpSettings->spMdTitle())
                {
                    // title is already set on DAO SP mode through TOC edit
                    if (!mTransferMode.tocManip())
                    {
                        // set disc title
                        mpNetMD->start({CNetMD::NetMDCmd::RENAME_DISC, "", ui->lineCDTitle->text()});
                        setMDTitle(ui->lineCDTitle->text());
                    }
                    else if (ret != CNetMD::TOCMANIP_DEV_RESET)
                    {
                        setMDTitle("DAO TOC Edit");
                    }
                }
            }

            for (auto& j : mWorkQueue)
            {
                if (QFile::exists(j.mFileName))
                {
                    qInfo() << "Delete temp. file" << j.mFileName;
                    QFile::remove(j.mFileName);
                }
            }
            mWorkQueue.clear();
            mRecResult = RecState::DONE;
            mpRipper->removeTemp();
            enableDialogItems(true);
            QString info = tr("All (selected) tracks were transferred to MiniDisc!");
            if (mTransferMode.tocManip() && (ret != CNetMD::TOCMANIP_DEV_RESET))
            {
                info += QString("<br><b>%1</b> %2").arg(tr("TOC edit done!")).arg("Please re-insert the minidisc in your device as soon as possible!");
            }
            delayedPopUp(ePopUp::INFORMATION, tr("Success"), info);
            c2n::playDoneSound(mpSettings->doneSound());

            // sources of the new tracks (project export)
            for (int i = 0; i < mPendingSrc.size(); i++)
            {
                mMdSources.insert(mPendingBase + i + 1, mPendingSrc[i]);
            }
            if (!mPendingSrc.isEmpty())
            {
                mMdSourcesMode = mPendingMode;
            }
            mPendingSrc.clear();

            if (mHasPendingProject)
            {
                if (mTransferMode.tocManip())
                {
                    // the recorder is reset after the TOC edit: titles can't be written now
                    mHasPendingProject = false;
                    logMessage(ePopUp::WARNING, tr("Import project"),
                               tr("Groups weren't written (TOC edit): re-load the MD, then import the same file "
                                  "again and choose \"Import titles only\"."));
                }
                else
                {
                    writePendingProject();
                }
            }
        }
    }
}

void MainWindow::addMDTrack(int number, const QString &title, double length)
{
    QString t = title;
    deUmlaut(t);

    int len = qRound(length);

    QString timeString = QString("%1:%2.%3")
            .arg(len / 60, 2, 10, QChar('0'))
            .arg(len % 60, 2, 10, QChar('0'))
            .arg("00"); // fake frames

    // same fields as read from the device (cnetmd.cpp), needed by
    // CSV import / export, player and download until the MD is re-loaded
    const QString mode = QString::fromUtf8(mTransferMode.trackMode() ? mTransferMode.trackMode() : "");
    QString codec;
    int kbps = -1;
    if (mode == "SP")           { codec = "SPS"; kbps = 292; }
    else if (mode == "SP Mono") { codec = "SPM"; kbps = 146; }
    else if (mode == "LP2")     { codec = "AT3"; kbps = 132; }
    else if (mode == "LP4")     { codec = "AT3"; kbps = 66;  }

    // get the used time (space) on disc
    time_t tUsed = qRound(length / static_cast<double>(mTransferMode.multi()));

    nlohmann::json mdJson = mpMDmodel->exportJson();

    nlohmann::json trk;
    trk["no"]      = number;
    trk["name"]    = t.toStdString();
    trk["bitrate"] = mTransferMode.trackMode();
    trk["time"]    = timeString.toStdString();
    trk["secs"]    = static_cast<int>(std::ceil(length)); // rounded up like Web MiniDisc
    trk["codec"]   = codec.toStdString();
    if (kbps > 0) trk["kbps"] = kbps;
    mdJson["tracks"].push_back(trk);

    mdJson["trk_count"] = mpMDmodel->discConf()->mTrkCount + 1;
    mdJson["t_used"]    = mpMDmodel->discConf()->mUsedTime + tUsed;
    mdJson["t_free"]    = mpMDmodel->discConf()->mFreeTime - tUsed;

    recreateTreeView(QString::fromStdString(mdJson.dump()));
}

void MainWindow::addMDGroup(const QString &title, int16_t first, int16_t last)
{
    QString t = title;
    deUmlaut(t);
    mpNetMD->start({CNetMD::NetMDCmd::ADD_GROUP, "", "", t, first, last});

    nlohmann::json group;
    group["name"]  = t.toStdString();
    group["first"] = first;
    group["last"]  = first == last ? -1 : last;

    nlohmann::json mdJson = mpMDmodel->exportJson();
    mdJson["groups"].push_back(group);

    recreateTreeView(QString::fromStdString(mdJson.dump()));
}

void MainWindow::delMDGroup(int16_t number)
{
    CNetMD::NetMDStartup startUp(CNetMD::NetMDCmd::DEL_GROUP);
    startUp.miGroup = number + 1;
    mpNetMD->start(startUp);

    nlohmann::json mdJson = mpMDmodel->exportJson();

    nlohmann::json::iterator it;

    for (it = mdJson["groups"].begin(); it != mdJson["groups"].end(); it++)
    {
        if (it->at("no").get<int>() == number)
        {
            mdJson["groups"].erase(it);
            break;
        }
    }
    recreateTreeView(QString::fromStdString(mdJson.dump()));
}

void MainWindow::delTrack(int16_t track)
{
    if (QMessageBox::question(this, tr("Question"),
                              tr("Do you really want to delete MD track %1? This can't be undone!").arg(track + 1)) == QMessageBox::Yes)
    {
        enableDialogItems(false);
        CNetMD::NetMDStartup startUp(CNetMD::NetMDCmd::DEL_TRACK);
        startUp.miFirst = track;
        mpNetMD->start(startUp);
    }
}

void MainWindow::setMDTitle(const QString &title)
{
    QString t = title;
    deUmlaut(t);
    nlohmann::json mdJson = mpMDmodel->exportJson();
    mdJson["title"] = t.toStdString();
    recreateTreeView(QString::fromStdString(mdJson.dump()));
}

//--------------------------------------------------------------------------
//! @brief      wait animation: whirling leaves with the Aero theme, GIF otherwise
//--------------------------------------------------------------------------
void MainWindow::startWaitAni()
{
    stopWaitAni();

    if (mpSettings->theme() != SettingsDlg::Theme::AERO)
    {
        mpWaitAni->setFileName(mpSettings->darkTheme() ? ":/dark/wait" : ":/light/wait");
        ui->labAnimation->setMovie(mpWaitAni);
        mpWaitAni->start();
        return;
    }

    if (mLeaves.isEmpty())
    {
        // square frames side by side
        const QPixmap strip(":/aero/leaves");
        const int     sz  = strip.height();
        const qreal   dpr = devicePixelRatioF();
        const int     out = qRound(ui->labAnimation->maximumHeight() * dpr);
        for (int x = 0; (sz > 0) && ((x + sz) <= strip.width()); x += sz)
        {
            QPixmap f = strip.copy(x, 0, sz, sz).scaled(out, out, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            f.setDevicePixelRatio(dpr);
            mLeaves.append(f);
        }
    }
    if (mLeaves.isEmpty())
    {
        return;
    }
    if (mpLeafTimer == nullptr)
    {
        mpLeafTimer = new QTimer(this);
        mpLeafTimer->setInterval(40);
        connect(mpLeafTimer, &QTimer::timeout, this, [this]() {
            mLeafFrame = (mLeafFrame + 1) % mLeaves.size();
            ui->labAnimation->setPixmap(mLeaves.at(mLeafFrame));
        });
    }
    ui->labAnimation->setPixmap(mLeaves.at(mLeafFrame));
    mpLeafTimer->start();
}

void MainWindow::stopWaitAni()
{
    mpWaitAni->stop();
    if (mpLeafTimer != nullptr)
    {
        mpLeafTimer->stop();
    }
    ui->labAnimation->clear();
}

void MainWindow::enableDialogItems(bool ena)
{
    if (mpPlayTimer != nullptr)
    {
        if (!ena)
        {
            // a job takes over the device: stop playback first
            stopPlayer(true);
            ui->pushPlayPause->setEnabled(false);
            ui->pushStopPlay->setEnabled(false);
            ui->sliderPlayPos->setEnabled(false);
        }
        else
        {
            updatePlayerUi();
        }
    }

    if (!ena)
    {
        // reset progress bars and lables
        ui->progressRip->setValue(0);
        ui->progressExtEnc->setValue(0);
        ui->progressMDTransfer->setValue(0);

        ui->labelCDRip->clear();
        ui->labelExtEnc->clear();
        ui->labMDTransfer->clear();

        ui->labelCDRip->setText(tr("CD-RIP: "));
        ui->labelExtEnc->setText(tr("External-Encoder: "));
        ui->labMDTransfer->setText(tr("MD-Transfer: "));

        startWaitAni();
    }
    else
    {
        stopWaitAni();
    }

    // count busy tabs: settings are locked while any tab works
    if (ena == mBusy)
    {
        mBusy = !ena;
        s_busyTabs += mBusy ? 1 : -1;
    }

    ui->tableViewCD->setEnabled(ena);
    ui->lineCDTitle->setEnabled(ena);
    ui->treeView->setEnabled(ena);
    ui->pushSettings->setEnabled(ena);

    ui->pushLoadMD->setEnabled(ena);
    ui->cbxMDDevice->setEnabled(ena);
    {
        const bool hasDisc = (mpMDmodel != nullptr) && !mpMDmodel->discConf()->mDevice.isEmpty()
                             && (mpMDmodel->discConf()->mDevice != "unknown") && mpNetMD->deviceConnected();
        ui->pushExportCSV->setEnabled(ena && hasDisc);
        const bool dlOk = hasDisc && mpNetMD->homebrew();
        ui->pushDownloadMD->setEnabled(ena && dlOk && (mpDlProc == nullptr) && (mdTrackSecs(0) > 0));
        ui->pushDownloadMD->setToolTip((hasDisc && !dlOk)
            ? tr("Not possible with this recorder: track download needs a Sony portable with "
                 "R1.x / S1.x firmware (e.g. MZ-NE810). Decks are not supported.")
            : tr("Copy the selected tracks (or all) from the MiniDisc to FLAC files"));
        ui->pushImportCSV->setEnabled(ena && hasDisc);
        ui->pushMusicBrainz->setEnabled(ena && (hasDisc || (ui->tableViewCD->myModel() && ui->tableViewCD->myModel()->rowCount() > 0)));
        ui->pushEraseMD->setEnabled(ena && hasDisc
                                    && (mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITEABLE)
                                    && !(mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITE_LOCK));
        ui->pushSplitDAO->setEnabled(ena && hasDisc && mTocManip);
        const bool canEject = mpNetMD->deviceConnected() && mpNetMD->canEject();
        ui->pushWriteTOC->setEnabled(ena && canEject);
        ui->pushWriteTOC->setToolTip(canEject
            ? tr("Write the TOC to disc and eject it (decks)")
            : tr("Not supported by this recorder (portables): click Disconnect, then press STOP on the recorder"));
    }
    ui->pushDisconnectMD->setEnabled(ena && mpNetMD->deviceConnected());
    ui->pushInitCD->setEnabled(ena);
    ui->pushClearCD->setEnabled(ena);
    ui->pushLoadImg->setEnabled(ena);
    ui->cbxTranferMode->setEnabled(ena);
    if (ena)
    {
        if ((ui->tableViewCD->model() != nullptr)
            && (ui->tableViewCD->model()->rowCount() > 0)
            && (ui->treeView->model() != nullptr)
            && (ui->treeView->model()->rowCount() > 0)
            && (mpMDmodel && (mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITEABLE))
            && (mpMDmodel && !(mpMDmodel->discConf()->mDiscFlags & eDiscFlags::WRITE_LOCK)))
        {
            ui->pushTransfer->setEnabled(ena);
        }
    }
    else
    {
        ui->pushTransfer->setEnabled(ena);
    }

    // running transfer: the button is the Stop button
    updateTransferButton();
}

void MainWindow::recreateTreeView(const QString &json)
{
    mpMDmodel = static_cast<CMDTreeModel*>(ui->treeView->model());
    if (mpMDmodel != nullptr)
    {
        disconnect(mpMDmodel, &CMDTreeModel::editTitle, this, &MainWindow::mdTitling);
        delete mpMDmodel;
    }

    mpMDmodel = new CMDTreeModel(json, this);
    connect(mpMDmodel, &CMDTreeModel::editTitle, this, &MainWindow::mdTitling);

    ui->treeView->setModel(mpMDmodel);
    ui->treeView->expandAll();

    ui->treeView->setColumnWidth(0, (ui->treeView->width() / 100) * 80);
    ui->treeView->setColumnWidth(1, (ui->treeView->width() / 100) * 15);
    ui->treeView->setColumnWidth(2, (ui->treeView->width() / 100) * 10);

    updateFreeTimeLabel();

    mpMDDevice->setText(mpMDmodel->discConf()->mDevice.isEmpty() ? tr("Please re-load MD") : mpMDmodel->discConf()->mDevice);
    updateRecState();
}

void MainWindow::updateRecState()
{
    const QString appName = QString("%1 PRO").arg(PROGRAM_NAME);
    const auto* conf = (mpMDmodel != nullptr) ? mpMDmodel->discConf() : nullptr;

    if ((conf == nullptr) || conf->mDevice.isEmpty())
    {
        setWindowTitle(appName);
        mpRecBlink->stop();
        mpRecState->setIcon(":label/grey");
        mpRecState->setStatusTip(tr("No recorder loaded"));
        return;
    }

    // recorder name first: easy to tell two app windows apart
    setWindowTitle(QString("%1 - %2").arg(conf->mDevice).arg(appName));

    QString why;
    if (!(conf->mDiscFlags & eDiscFlags::WRITEABLE))
    {
        why = tr("disc not writeable (no disc or pre-recorded disc)");
    }
    else if (conf->mDiscFlags & eDiscFlags::WRITE_LOCK)
    {
        why = tr("disc write protected (check the tab on the disc)");
    }
    else if (conf->mFreeTime <= 0)
    {
        why = tr("disc full");
    }

    if (why.isEmpty())
    {
        mpRecBlink->stop();
        mpRecState->setIcon(":label/red");
        mpRecState->setStatusTip(tr("Disc is recordable"));
    }
    else
    {
        mpRecState->setStatusTip(tr("Can't record: %1").arg(why));
        if (!mpRecBlink->isActive())
        {
            mRecBlinkOn = true;
            mpRecState->setIcon(":label/green");
            mpRecBlink->start();
        }
    }
}

void MainWindow::countLabel(QLabel *pLabel, MainWindow::WorkStep step, const QString &text)
{
    int count = 0;
    for (auto& j : mWorkQueue)
    {
        if (static_cast<uint8_t>(j.mStep) > static_cast<uint8_t>(step))
        {
            count ++;
        }
    }
    int all = mWorkQueue.size();


    if (mTransferMode.isDao() && ((step == MainWindow::WorkStep::NONE) || (step == MainWindow::WorkStep::RIPPED)))
    {
        all = 1;
    }
    // DAO + TOC edit: one MD write is split into all tracks by the TOC edit,
    // so the MD counter runs against all tracks (it showed "8/1" at the end)

    count = qMin(count, all);

    pLabel->clear();
    pLabel->setText(tr("%1: %2/%3").arg(text).arg(count).arg(all));
}

void MainWindow::loadSettings()
{
    QSettings set;
    if (isWindow() && set.contains("mainwindow"))
    {
        setGeometry(set.value("mainwindow").toRect());
    }

    ui->tableViewCD->setStyleSheet(cdTabStyle(mpSettings->theme()));
    applyIconSet();
}

void MainWindow::on_pushClearCD_clicked()
{
    catchCDDBEntry(c2n::AudioTracks());
    ui->lineCDTitle->clear();
    ui->labCDTime->clear();
    mDropArtists.clear();
    mDropAlbums.clear();
    mLastAutoTitle.clear();
    mpRipper->setDeviceInfo("");
    mpCDDevice->setText(tr("Please re-load CD"));
}

void MainWindow::on_pushEraseMD_clicked()
{
    if (!mpNetMD->busy() && mpNetMD->deviceConnected())
    {
        eraseDisc();
    }
}

void MainWindow::eraseDisc()
{
    if (QMessageBox::question(this, tr("Question"), tr("Do you really want to erase the MD? This can't be undone!")) == QMessageBox::Yes)
    {
        enableDialogItems(false);

        // MZ-NE810/NE910: the erase stays pending in the recorder, which says "ready"
        // but hangs when a transfer starts: ask to take the MD out and put it back
        const auto* conf = (mpMDmodel != nullptr) ? mpMDmodel->discConf() : nullptr;
        if ((conf != nullptr) && conf->mDevice.contains("NE810"))
        {
            mEraseReload  = true;
            mEraseTocEdit = false;
            logMessage(ePopUp::WARNING, tr("Erase disc"),
                       tr("After the erase, press STOP on the recorder (or take the MD out and put it back) before the next transfer."));
        }
        mpNetMD->start({CNetMD::NetMDCmd::ERASE_DISC});
    }
}

//--------------------------------------------------------------------------
//! @brief      erased MD without a TOC write seen by the app? Asks the user.
//!             The app can't see a STOP pressed while it is disconnected, so
//!             the user has the last word.
//!
//! @return     true -> don't start a transfer
//--------------------------------------------------------------------------
bool MainWindow::eraseReloadMissing()
{
    if (!mEraseReload)
    {
        return false;
    }

    QMessageBox box(QMessageBox::Question, tr("Transfer"),
                    tr("The MD was just erased. Did you press STOP on the recorder (or take the MD out and put it back)?"),
                    QMessageBox::NoButton, this);
    box.setInformativeText(tr("Without that, this recorder can hang at the start of the transfer."));
    QPushButton* pStart = box.addButton(tr("Yes, start"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(pStart);
    box.exec();

    if (box.clickedButton() != pStart)
    {
        return true;
    }
    eraseReloadDone();

    // the MD may have been put back while the question was open: it is loading now
    return isBusy();
}

//! the TOC was written (STOP pressed), the MD was put back, or the recorder was re-plugged
void MainWindow::eraseReloadDone()
{
    if (mEraseReload)
    {
        mEraseReload = false;
        logMessage(ePopUp::INFORMATION, tr("Erase disc"), tr("The recorder is ready for a transfer again."));
        mRecResult = RecState::NONE;    // takes the "!" of a refused start away
    }
}

void MainWindow::on_pushTransfer_clicked()
{
    if (!mWorkQueue.isEmpty())
    {
        // the button shows "Stop" while a transfer runs
        stopTransfer();
        return;
    }

    if (eraseReloadMissing())
    {
        return;
    }

    QSettings set;

    if (mTransferMode.isDao() && !set.value("dont_show_dao_info", false).toBool())
    {
        CDaoConfDlg* pDaoConf = new CDaoConfDlg(this);

        if (pDaoConf)
        {
            bool leave = pDaoConf->exec() != QDialog::Accepted;
            delete pDaoConf;

            if (leave)
            {
                return;
            }
        }
    }

    if (mTransferMode.isDao() && (mTracksBackup.listType() == c2n::AudioTracks::CD))
    {
        // DAO can only be done from original CD
        // revert any change in track order or count
        revertCDEntries();
    }

    enableDialogItems(false);
    c2n::AudioTracks trks = ui->tableViewCD->myModel()->audioTracks();
    trks.prepend({ui->lineCDTitle->text(), "", "", 0, 0, ui->tableViewCD->myModel()->audioLength()});
    mpRipper->setAudioTracks(trks);
    bool isCD = (trks.listType() == c2n::AudioTracks::CD);

    QModelIndexList selected = ui->tableViewCD->selectionModel()->selectedRows();

    // no selection or drag'n'drop mode means all!
    if (selected.isEmpty() || (trks.listType() == c2n::AudioTracks::FILES) || mTransferMode.isDao())
    {
        ui->tableViewCD->selectAll();
        selected = ui->tableViewCD->selectionModel()->selectedRows();
    }

    double selectionTime = 0;
    mWorkQueue.clear();

    // Multiple rows can be selected
    for(const auto& r : selected)
    {
        int16_t trackNo    = isCD ? trks.at(r.row() + 1).mCDTrackNo : (r.row() + 1);
        QString trackTitle = r.data().toString();
        double  trackTime  = r.sibling(r.row(), 1).data(Qt::UserRole).toDouble();
        std::time_t tStamp = r.sibling(r.row(), 1).data(CCDItemModel::TSTAMP_ROLE).toDateTime().toTime_t();
        selectionTime += trackTime;
        mWorkQueue.append({trackNo,
                           trackTitle,
                           QDir::tempPath() + tempFileName("/cd2netmd.XXXXXX.tmp"),
                           trackTime,
                           WorkStep::NONE,
                           isCD,
                           tStamp});
    }

    // check selection with available time
    selectionTime /= mTransferMode.multi();

    if (mpSettings->sizeCheck() && (selectionTime > mpMDmodel->discConf()->mFreeTime))
    {
        // not enough space left on device
        time_t need = selectionTime - mpMDmodel->discConf()->mFreeTime;
        QString t = QString("%1:%2:%3").arg(need / 3600).arg((need % 3600) / 60, 2, 10, QChar('0')).arg(need % 60, 2, 10, QChar('0'));
        mWorkQueue.clear();
        mRecResult = RecState::FAILED;
        enableDialogItems(true);
        delayedPopUp(ePopUp::WARNING, tr("Error"), tr("No space left on MD to transfer your selected titles. You need %1 more.").arg(t), 100);
        c2n::playErrorSound(mpSettings->errorSound());
    }
    else if (!mWorkQueue.isEmpty())
    {
        // remember the source files: project export after the transfer
        mPendingSrc.clear();
        mPendingBase = mdTrackCount();
        mPendingMode = modeKey(ui->cbxTranferMode, ui->cbxTranferMode->currentIndex());
        if (trks.listType() == c2n::AudioTracks::FILES)
        {
            for (const auto& r : selected)
            {
                mPendingSrc.append({trks.at(r.row() + 1).mFileName,
                                    qRound(r.sibling(r.row(), 1).data(Qt::UserRole).toDouble())});
            }
        }
        mStopRequested = false;
        mRecResult     = RecState::NONE;    // a stop by the user isn't an error
        mpNetMD->cancelTransfer(false);
        ripFinished();
        updateTransferButton();
    }
    else
    {
        mHasPendingProject = false;
    }
}

//--------------------------------------------------------------------------
//! @brief      DAO: the TOC edit runs (after the transfer of the disc track)
//--------------------------------------------------------------------------
bool MainWindow::tocEditRunning() const
{
    return mTransferMode.tocManip() && !mWorkQueue.isEmpty() && (mWorkQueue.at(0).mStep == WorkStep::DONE);
}

//--------------------------------------------------------------------------
//! @brief      the transfer button is a Stop button while a transfer runs
//--------------------------------------------------------------------------
void MainWindow::updateTransferButton()
{
    if (!mWorkQueue.isEmpty())
    {
        if (!mStopShown)
        {
            mTransferIcon = ui->pushTransfer->icon();
            mStopShown    = true;
        }
        ui->pushTransfer->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
        ui->pushTransfer->setText(mStopRequested ? tr("  Stopping...") : tr("  &Stop"));
        ui->pushTransfer->setStatusTip(tocEditRunning()
            ? tr("The TOC edit runs: it can't be stopped.")
            : tr("Stop the running transfer (the track being sent isn't recorded)."));
        ui->pushTransfer->setEnabled(!mStopRequested && !tocEditRunning());
    }
    else if (mStopShown)
    {
        mStopShown = false;
        ui->pushTransfer->setIcon(mTransferIcon);
        ui->pushTransfer->setText(tr("  &Transfer"));
        ui->pushTransfer->setStatusTip(tr("Transfer all/selected tracks from CD to MD."));
    }
}

//--------------------------------------------------------------------------
//! @brief      ask, then stop the running transfer as fast as possible.
//!             The USB transfer stops before its next data packet (~1 s);
//!             a running rip / encode step ends first. The recorder only
//!             adds a track to the TOC once it got all data: the track
//!             being sent isn't recorded, the disc isn't touched.
//--------------------------------------------------------------------------
void MainWindow::stopTransfer()
{
    if (mWorkQueue.isEmpty() || mStopRequested)
    {
        return;
    }

    const QString tocMsg = tr("The TOC edit runs: stopping it could damage the disc. It ends by itself.");
    if (tocEditRunning())
    {
        logMessage(ePopUp::WARNING, tr("Stop"), tocMsg);
        updateTransferButton();
        return;
    }

    QString q = tr("Stop the transfer now?\n\n"
                   "The track being sent isn't recorded. The tracks already transferred stay on the MiniDisc.\n"
                   "The disc isn't damaged: the recorder adds a track to its TOC only once it got all of it.");
    if (mTransferMode.tocManip())
    {
        q += "\n\n" + tr("Disc At Once: nothing is recorded and the TOC isn't edited.");
    }

    if (QMessageBox::question(this, tr("Stop the transfer"), q,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
        return;
    }

    // the transfer went on while the question was open
    if (mWorkQueue.isEmpty() || mStopRequested)
    {
        return;
    }
    if (tocEditRunning())
    {
        logMessage(ePopUp::WARNING, tr("Stop"), tocMsg);
        updateTransferButton();
        return;
    }

    mStopRequested = true;
    mpNetMD->cancelTransfer();
    logMessage(ePopUp::INFORMATION, tr("Stop"), tr("Stopping the transfer..."));
    updateTransferButton();

    if (mpStopTimer == nullptr)
    {
        mpStopTimer = new QTimer(this);
        mpStopTimer->setInterval(200);
        connect(mpStopTimer, &QTimer::timeout, this, &MainWindow::checkStopDone);
    }
    mpStopTimer->start();
}

//--------------------------------------------------------------------------
//! @brief      stop requested: clean up once rip, encoder and recorder are idle
//--------------------------------------------------------------------------
void MainWindow::checkStopDone()
{
    if (mpNetMD->busy() || mpRipper->busy() || mpXEnc->busy())
    {
        return;
    }
    mpStopTimer->stop();

    const bool dao = mTransferMode.tocManip();
    int done = 0;
    for (int i = 0; i < mWorkQueue.size(); i++)
    {
        if (mWorkQueue.at(i).mStep == WorkStep::DONE)
        {
            // project export: sources of the tracks recorded before the stop
            if (!dao && (i < mPendingSrc.size()))
            {
                mMdSources.insert(mPendingBase + done + 1, mPendingSrc.at(i));
                mMdSourcesMode = mPendingMode;
            }
            done++;
        }
    }

    for (auto& j : mWorkQueue)
    {
        if (QFile::exists(j.mFileName))
        {
            QFile::remove(j.mFileName);
        }
    }
    mWorkQueue.clear();
    mpRipper->removeTemp();
    mPendingSrc.clear();
    mHasPendingProject = false;
    mStopRequested     = false;
    mpNetMD->cancelTransfer(false);
    updateTransferButton();

    QString msg;
    if (dao)
    {
        msg = done ? tr("Transfer stopped after the disc track was recorded: it is on the MD as one track, not split (no TOC edit).")
                   : tr("Transfer stopped: nothing was recorded.");
    }
    else
    {
        msg = tr("Transfer stopped: %n track(s) recorded before the stop.", "", done);
    }
    msg += " " + tr("Wait while the state line shows \"TOC edit\". If the recorder then doesn't answer any more, unplug and re-plug its USB cable.");
    logMessage(ePopUp::WARNING, tr("Stop"), msg);

    // show the real content of the MD
    on_pushLoadMD_clicked();
}

void MainWindow::on_pushAbout_clicked()
{
    CAboutDialog* pAbout = new CAboutDialog(this);
    pAbout->exec();
    delete pAbout;
    pAbout = nullptr;
}

void MainWindow::on_pushSettings_clicked()
{
    if (s_busyTabs > 0)
    {
        logMessage(ePopUp::WARNING, tr("Settings"), tr("Settings are locked while a transfer runs (in any tab)."));
        return;
    }
    // the dialog is shared: show what this tab's recorder supports
    mpSettings->enaDisaOtf(mpSettings->onthefly(true), (mpMDmodel != nullptr) && mpMDmodel->discConf()->mOTFEnc);
    mpSettings->enaDisaDevReset(mpSettings->devReset(true), mTocManip);
    mpSettings->show();
}

bool MainWindow::useOtf() const
{
    return mpSettings->onthefly(true) && (mpMDmodel != nullptr) && mpMDmodel->discConf()->mOTFEnc;
}

bool MainWindow::useDevReset() const
{
    return mpSettings->devReset(true) && mTocManip;
}

bool MainWindow::isBusy() const
{
    return mBusy || mpNetMD->busy() || (mpDlProc != nullptr);
}

QString MainWindow::recorderName() const
{
    const auto* conf = (mpMDmodel != nullptr) ? mpMDmodel->discConf() : nullptr;
    return ((conf == nullptr) || conf->mDevice.isEmpty()) ? tr("No recorder") : conf->mDevice;
}

MainWindow::RecState MainWindow::recState() const
{
    return mWorkQueue.isEmpty() ? mRecResult : RecState::RECORDING;
}

//--------------------------------------------------------------------------
//! @brief      overall progress of the recording. Each track counts by its
//!             length; reading / encoding it is the first fifth, sending it
//!             to the recorder (which takes most of the time) the rest.
//!
//! @return     0 ... 99: it is 100 % only when everything is done
//--------------------------------------------------------------------------
int MainWindow::recPercent() const
{
    if (mWorkQueue.isEmpty())
    {
        return 0;
    }

    const double prep = 0.2;
    const bool   enc  = mTransferMode.xencCmd(useOtf()) != CXEnc::XEncCmd::NONE;
    const double rip  = enc ? (prep / 2) : prep;

    auto part = [&](WorkStep step) -> double {
        switch (step)
        {
        case WorkStep::RIP:      return rip * ui->progressRip->value() / 100.0;
        case WorkStep::RIPPED:   return rip;
        case WorkStep::ENCODE:   return rip + (prep - rip) * ui->progressExtEnc->value() / 100.0;
        case WorkStep::ENCODED:  return prep;
        case WorkStep::TRANSFER: return prep + (1.0 - prep) * ui->progressMDTransfer->value() / 100.0;
        case WorkStep::DONE:     return 1.0;
        default:                 return 0.0;
        }
    };

    double all = 0.0, done = 0.0;
    if (mTransferMode.isDao()
        && (mTransferMode.tocManip() || (mWorkQueue.at(0).mStep < WorkStep::ENCODED)))
    {
        // the whole disc is one file, only the first entry of the list is used
        all  = 1.0;
        done = part(mWorkQueue.at(0).mStep);
    }
    else
    {
        for (const auto& j : mWorkQueue)
        {
            const double len = qMax(1.0, j.mLength);
            all  += len;
            done += len * part(j.mStep);
        }
    }
    return qBound(0, static_cast<int>(done * 100.0 / all), 99);
}

QString MainWindow::statusText() const
{
    const QString dev = recorderName();

    if (mpDlProc != nullptr)
    {
        return QString("%1 - %2 %3/%4 %5%").arg(dev).arg(tr("Download")).arg(qMin(mDlDone + 1, mDlCount))
                   .arg(mDlCount).arg(ui->progressMDTransfer->value());
    }
    if (!mWorkQueue.isEmpty())
    {
        int all = mWorkQueue.size(), done = 0;
        for (const auto& j : mWorkQueue)
        {
            if (static_cast<uint8_t>(j.mStep) > static_cast<uint8_t>(WorkStep::ENCODED)) done++;
        }
        return QString("%1 - %2 %3/%4 %5%").arg(dev).arg(tr("Track")).arg(qMin(done + 1, all)).arg(all)
                   .arg(ui->progressMDTransfer->value());
    }
    if (mBusy)
    {
        return QString("%1 - %2").arg(dev).arg(tr("busy"));
    }
    return dev;
}

void MainWindow::on_pushLoadImg_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this, tr("Open Cue Sheet File"), "", tr("Cue Sheet (*.cue)"));
    if (!fileName.isEmpty())
    {
        parseCueFile(fileName);
    }
}

//--------------------------------------------------------------------------
//! @brief      catch dropped files from cd table view
//!
//! @param[in]  sl  string list with file pathes
//--------------------------------------------------------------------------
void MainWindow::catchDropped(QStringList sl)
{
    int length;
    int wholeLength = 0;
    audio::STag tag;
    c2n::STrackInfo trackInfo;
    c2n::AudioTracks tracks;

    if (ui->tableViewCD->myModel() != nullptr)
    {
        tracks      = ui->tableViewCD->myModel()->audioTracks();
        wholeLength = ui->tableViewCD->myModel()->audioLength();
    }

    if (tracks.listType() != c2n::AudioTracks::FILES)
    {
        tracks.clear();
        tracks.setListType(c2n::AudioTracks::FILES);
        ui->lineCDTitle->clear();
        wholeLength = 0;
        mDropArtists.clear();
        mDropAlbums.clear();
        mLastAutoTitle.clear();
    }

    for (const auto& url : sl)
    {
        if (audio::checkAudioFile(url, trackInfo.mConversion, length, &tag) == 0)
        {
            QDateTime tStamp;
            trackInfo.mFileName = url;
            trackInfo.mStartLba = 0;
            trackInfo.mTStamp   = QDateTime::currentDateTime();
            trackInfo.mLbCount  = qRound((static_cast<double>(length) / 1000.0) * static_cast<double>(CDIO_CD_FRAMES_PER_SEC));
            wholeLength        += trackInfo.mLbCount;

            if (!tag.mTitle.isEmpty())
            {
                if (!tag.mArtist.isEmpty() && !mpSettings->noArtistInTitle())
                {
                    trackInfo.mTitle = QString("%1 - %2").arg(tag.mArtist).arg(tag.mTitle);
                }
                else
                {
                    trackInfo.mTitle = tag.mTitle;
                }
            }
            else
            {
                trackInfo.mTitle = titleFromFileName(url);
            }

            QString discArtist = tag.mAlbumArtist.trimmed().isEmpty() ? tag.mArtist.trimmed() : tag.mAlbumArtist.trimmed();
            if (!discArtist.isEmpty())
            {
                mDropArtists.append(discArtist);
            }
            if (!tag.mAlbum.trimmed().isEmpty())
            {
                mDropAlbums.append(tag.mAlbum.trimmed());
            }

            if (tag.mYear > 0)
            {
                qInfo() << "Found year" << tag.mYear << "files ID tags!";
                tStamp.setDate(QDate(tag.mYear, 11, 11));
                tStamp.setTime(QTime(11, 11, 11));
                trackInfo.mTStamp = tStamp;
            }

            tracks.append(trackInfo);
        }
    }

    if (wholeLength > 0)
    {
        // disc "title"
        trackInfo.mFileName = "";
        trackInfo.mStartLba = 0;
        trackInfo.mLbCount  = wholeLength;
        // rebuild the title from tags, unless the user edited it
        if (ui->lineCDTitle->text().isEmpty() || (ui->lineCDTitle->text() == mLastAutoTitle))
        {
            mLastAutoTitle   = autoDiscTitle();
            trackInfo.mTitle = mLastAutoTitle;
        }
        else
        {
            trackInfo.mTitle = ui->lineCDTitle->text();
        }
        tracks.prepend(trackInfo);
    }

    if (!tracks.isEmpty())
    {
        mpRipper->setDeviceInfo("Drag'n'Drop");
        catchCDDBEntry(tracks);
        applyMemoTitles();
    }
}

//--------------------------------------------------------------------------
//! @brief      build disc title from dropped files' tags:
//!             Artist - Album - Suffix (settings); empty parts are skipped,
//!             several artists give "Various Artists"
//!
//! @return     disc title
//--------------------------------------------------------------------------
QString MainWindow::autoDiscTitle() const
{
    // most frequent value (case insensitive), first seen wins on a tie
    auto mostCommon = [](const QStringList& sl, int& distinct) -> QString {
        QStringList keys;
        QList<int> counts;
        QStringList firstSeen;
        for (const auto& v : sl)
        {
            int idx = keys.indexOf(v.toLower());
            if (idx < 0)
            {
                keys.append(v.toLower());
                counts.append(1);
                firstSeen.append(v);
            }
            else
            {
                counts[idx]++;
            }
        }
        distinct = keys.size();
        int best = -1;
        for (int i = 0; i < counts.size(); i++)
        {
            if ((best < 0) || (counts.at(i) > counts.at(best)))
            {
                best = i;
            }
        }
        return (best < 0) ? QString() : firstSeen.at(best);
    };

    int nArtists = 0, nAlbums = 0;
    QString artist = mostCommon(mDropArtists, nArtists);
    QString album  = mostCommon(mDropAlbums, nAlbums);

    if (nArtists > 1)
    {
        artist = "Various Artists";
    }

    QStringList parts;
    for (const auto& p : {artist, album, mpSettings->titleSuffix()})
    {
        if (!p.isEmpty())
        {
            parts.append(p);
        }
    }

    if (parts.isEmpty())
    {
        return tr("(Maybe) Various Artists - Dropped Hits (%1)").arg(QDateTime::currentDateTime().toString());
    }
    return parts.join(" - ");
}

//--------------------------------------------------------------------------
//! @brief      catch new audio length in list
//!
//! @param      length in blocks
//--------------------------------------------------------------------------
void MainWindow::audioLength(long blocks)
{
    time_t length = qRound(static_cast<double>(blocks) / static_cast<double>(CDIO_CD_FRAMES_PER_SEC));

    ui->labCDTime->clear();
    ui->labCDTime->setText(tr("Disc Time: %1:%2:%3").arg(length / 3600, 1, 10, QChar('0'))
                           .arg((length % 3600) / 60, 2, 10, QChar('0'))
                           .arg(length % 60, 2, 10, QChar('0')));
}

//--------------------------------------------------------------------------
//! @brief      parse cue file
//!
//! @param[in]  fileName cue sheet file name
//--------------------------------------------------------------------------
int MainWindow::parseCueFile(QString fileName)
{
    int ret = -1;
    c2n::STrackInfo cueInfo;
    c2n::AudioTracks tracks;
    QFileInfo fi(fileName);
    QDateTime tStamp;
    tracks.setListType(c2n::AudioTracks::CUE_SHEET);


    CueParser* pParser = new CueParser(fileName);
    if (pParser)
    {
        if (pParser->isValid())
        {
            // all well ...
            ret = 0;

            // disc info
            QString discArtist = pParser->discPerfromer();
            if (!discArtist.isEmpty())
            {
                cueInfo.mTitle = discArtist + " - ";
            }
            cueInfo.mTitle += pParser->discTitle();

            // in case no title is stored, use file name
            if (cueInfo.mTitle.isEmpty())
            {
                cueInfo.mTitle = titleFromFileName(fileName);
            }

            if (cueInfo.mTitle.isEmpty())
            {
                cueInfo.mTitle = tr("<untitled>");
            }
            cueInfo.mLbCount = qRound((static_cast<double>(pParser->discLength()) / 1000.0) * 75.0);
            tracks.append(cueInfo);

            if (pParser->discYear() > 0)
            {
                tStamp.setDate(QDate(pParser->discYear(), 11, 11));
                tStamp.setTime(QTime(11, 11, 11));
            }

            // tracks ...
            for (int i = 1; i <= pParser->trackCount(); i++)
            {
                const CueParser::Track& t = pParser->track(i);

                cueInfo.mFileName   = fi.canonicalPath() + "/" + t.mAudioFile;
                cueInfo.mStartLba   = t.mStartLba;
                cueInfo.mLbCount    = t.mLbaCount;
                cueInfo.mCDTrackNo  = t.mNo;
                cueInfo.mConversion = t.mConversion;
                cueInfo.mTType      = t.mType;
                cueInfo.mTitle      = "";
                if (tStamp.isValid())
                {
                    cueInfo.mTStamp = tStamp;
                }

                if (!t.mPerformer.isEmpty() && (t.mPerformer != discArtist))
                {
                    cueInfo.mTitle  = t.mPerformer + " - ";
                }
                cueInfo.mTitle     += t.mTitle;

                // in case no title is stored, use file name
                if (cueInfo.mTitle.isEmpty())
                {
                    cueInfo.mTitle = titleFromFileName(cueInfo.mFileName);
                }

                if (cueInfo.mTitle.isEmpty())
                {
                    cueInfo.mTitle = tr("<untitled>");
                }
                tracks.append(cueInfo);
            }
        }
        delete pParser;
    }

    mpRipper->setDeviceInfo("Cue Sheet");
    catchCDDBEntry(tracks);
    return ret;
}

void MainWindow::on_pushHelp_clicked()
{
    QString sAppDir = QApplication::applicationDirPath();
#ifdef Q_OS_WIN
    QDesktopServices::openUrl(QUrl(QString("file:///%1/help/NetMD Wizard.html").arg(sAppDir)));
#elif defined Q_OS_MAC
    QDir applFolder(sAppDir);
    if (applFolder.cdUp())
    {
        QDesktopServices::openUrl(QUrl(QString("file:///%1/Resources/help/NetMD Wizard.html").arg(applFolder.canonicalPath())));
    }
#elif defined Q_OS_LINUX
    QString sBinName = QFileInfo(QApplication::applicationFilePath()).baseName();
    QDir applFolder(sAppDir);
    if (applFolder.cdUp())
    {
        QDesktopServices::openUrl(QUrl(QString("file:///%1/share/%2/resources/help/NetMD Wizard.html").arg(applFolder.canonicalPath()).arg(sBinName)));
    }
#endif
}

void MainWindow::on_pushLog_clicked()
{
    QDesktopServices::openUrl(QUrl(QString("file:///%1").arg(g_logFileName)));
}

void MainWindow::on_pushDevInfo_clicked()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString report = QString("%1 PRO %2\n%3\n\n").arg(PROGRAM_NAME).arg(GIT_VERSION)
                     .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));

    report += "[NetMD devices on USB]\n";
    for (const auto& d : mpNetMD->listDevices())
    {
        report += QString("%1  [USB %2]%3\n").arg(d.mModel).arg(d.mId).arg(d.mOpen ? "  <- in use" : "");
    }
    report += "\n" + mpNetMD->deviceReport();
    QApplication::restoreOverrideCursor();

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Recorder Info"));
    dlg.resize(760, 640);
    auto* lay  = new QVBoxLayout(&dlg);
    auto* text = new QPlainTextEdit(&dlg);
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text->setPlainText(report);
    lay->addWidget(text);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    QPushButton* copy = btns->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    QPushButton* save = btns->addButton(tr("Save..."), QDialogButtonBox::ActionRole);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(copy, &QPushButton::clicked, &dlg, [report]() { QApplication::clipboard()->setText(report); });
    connect(save, &QPushButton::clicked, &dlg, [this, report, &dlg]() {
        QString fName = QFileDialog::getSaveFileName(&dlg, tr("Save recorder info"),
                            QDir::homePath() + "/recorder_info.txt", tr("Text files (*.txt)"));
        QFile f(fName);
        if (!fName.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            f.write(report.toUtf8());
            statusBar()->showMessage(tr("Recorder info saved to %1").arg(fName), 5000);
        }
    });
    lay->addWidget(btns);
    dlg.exec();
}

//--------------------------------------------------------------------------
//! @brief      show a popup message delayed (asynchronous)
//!
//! @param      tp      Popup type
//! @param[in]  caption window title
//! @param[in]  msg     message text
//! @param[in]  wait    delay time in ms
//--------------------------------------------------------------------------
void MainWindow::delayedPopUp(ePopUp tp, const QString& caption, const QString& msg, int)
{
    // no more pop-ups: messages go to the session message list
    logMessage(tp, caption, msg);
}

void MainWindow::logMessage(ePopUp tp, const QString& caption, const QString& msg)
{
    QString text = msg;
    if (Qt::mightBeRichText(text))
    {
        text = QTextDocumentFragment::fromHtml(QString(text).replace(QChar('\n'), "<br>")).toPlainText();
    }
    text = text.simplified();

    QStyle::StandardPixmap pix = QStyle::SP_MessageBoxInformation;
    if (tp == ePopUp::WARNING)  pix = QStyle::SP_MessageBoxWarning;
    if (tp == ePopUp::CRITICAL) pix = QStyle::SP_MessageBoxCritical;

    auto* item = new QListWidgetItem(style()->standardIcon(pix),
                                     QString("%1  %2: %3").arg(QTime::currentTime().toString("HH:mm"))
                                                          .arg(caption).arg(text));
    item->setToolTip(text);
    if (tp == ePopUp::CRITICAL)
    {
        item->setForeground(QColor(198, 40, 40));
    }
    else if (tp == ePopUp::WARNING)
    {
        item->setForeground(QColor(191, 96, 0));
    }

    // newest first
    ui->listMessages->insertItem(0, item);
    ui->listMessages->scrollToTop();
    qInfo().noquote() << QString("[%1] message:").arg(mTag) << caption << "-" << text;

    if (tp != ePopUp::INFORMATION)
    {
        QApplication::alert(this);
    }
}

//--------------------------------------------------------------------------
//! @brief      transfer mode changed
//!
//! @param[in]  index new activated index
//--------------------------------------------------------------------------
void MainWindow::on_cbxTranferMode_currentIndexChanged(int index)
{
    mTransferMode = ui->cbxTranferMode->itemData(index).toInt();
    updateFreeTimeLabel();
}

//--------------------------------------------------------------------------
//! @brief      update free time label
//--------------------------------------------------------------------------
void MainWindow::updateFreeTimeLabel()
{
    int secs = mpMDmodel->discConf()->mFreeTime * mTransferMode.multi();

    if (secs > 0)
    {
        ui->labFreeTime->clear();
        ui->labFreeTime->setText(tr("Free: %1:%2:%3")
            .arg(secs / 3600, 1, 10, QChar('0'))
            .arg((secs % 3600) / 60, 2, 10, QChar('0'))
            .arg(secs %  60, 2, 10, QChar('0')));
        ui->labFreeTime->show();
    }
}
