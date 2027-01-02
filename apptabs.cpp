#include "apptabs.h"
#include "mainwindow.h"
#include "settingsdlg.h"
#include "defines.h"
#include <QCloseEvent>
#include <QMessageBox>
#include <QSettings>
#include <QTabBar>
#include <QToolButton>

AppTabs::AppTabs(QWidget* parent)
    : QMainWindow(parent)
{
    setObjectName("appTabs");   // the Aero theme paints its background here
    // one settings dialog for all tabs (settings are common)
    mpSettings = new SettingsDlg(this);

    mpTabs = new QTabWidget(this);
    mpTabs->setTabsClosable(true);
    mpTabs->setMovable(true);
    mpTabs->setDocumentMode(true);
    setCentralWidget(mpTabs);

    auto* add = new QToolButton(mpTabs);
    add->setText(tr("+ New tab"));
    add->setToolTip(tr("Open a new tab to connect another recorder"));
    add->setAutoRaise(true);
    mpTabs->setCornerWidget(add, Qt::TopRightCorner);
    connect(add, &QToolButton::clicked, this, [this]() {
        mpTabs->setCurrentWidget(addWorkspace());
    });

    connect(mpTabs, &QTabWidget::tabCloseRequested, this, &AppTabs::closeWorkspace);
    connect(mpTabs, &QTabWidget::currentChanged, this, &AppTabs::refreshTitles);

    // tab titles: recorder name + live progress
    mTitleTimer.setInterval(500);
    connect(&mTitleTimer, &QTimer::timeout, this, &AppTabs::refreshTitles);
    connect(&mTitleTimer, &QTimer::timeout, this, &AppTabs::refreshTray);
    mTitleTimer.start();

    // notification area: overall progress of the recording; a click shows the window
    mpTray = new TrayIcon(this);
    connect(mpTray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if ((r == QSystemTrayIcon::Trigger) || (r == QSystemTrayIcon::DoubleClick))
        {
            setWindowState(windowState() & ~Qt::WindowMinimized);
            show();
            raise();
            activateWindow();
        }
    });
    mpTray->show();

    QSettings set;
    if (set.contains("mainwindow"))
    {
        setGeometry(set.value("mainwindow").toRect());
    }
    else
    {
        resize(1280, 800);
    }

    addWorkspace();
    refreshTitles();
    refreshTray();
}

MainWindow* AppTabs::workspace(int index) const
{
    return qobject_cast<MainWindow*>(mpTabs->widget(index));
}

MainWindow* AppTabs::addWorkspace()
{
    const QString tag = tr("Tab %1").arg(mNextNo++);
    auto* w = new MainWindow(mpSettings, tag, mpTabs);
    w->setWindowFlags(Qt::Widget);   // embedded, not a window of its own
    const int idx = mpTabs->addTab(w, tag);
    mpTabs->setTabToolTip(idx, tag);
    mpTabs->tabBar()->setVisible(true);
    return w;
}

void AppTabs::closeWorkspace(int index)
{
    MainWindow* w = workspace(index);
    if (w == nullptr)
    {
        return;
    }

    if (w->isBusy())
    {
        QMessageBox::information(this, tr("Close tab"),
                                 tr("This tab is still working (transfer, download or TOC edit).\n"
                                    "Wait until it is done, then close it."));
        return;
    }

    if (mpTabs->count() == 1)
    {
        // last tab: closing it means closing the program
        close();
        return;
    }

    w->close();          // releases the recorder
    mpTabs->removeTab(index);
    w->deleteLater();
}

void AppTabs::refreshTitles()
{
    for (int i = 0; i < mpTabs->count(); i++)
    {
        if (MainWindow* w = workspace(i))
        {
            const QString txt = w->statusText();
            if (mpTabs->tabText(i) != txt)
            {
                mpTabs->setTabText(i, txt);
                mpTabs->setTabToolTip(i, QString("%1: %2").arg(w->tag()).arg(txt));
            }
        }
    }

    QString title = QString("%1 PRO").arg(c2n::PROGRAM_NAME);
    if (MainWindow* w = workspace(mpTabs->currentIndex()))
    {
        title = QString("%1 - %2").arg(w->statusText()).arg(title);
    }
    if (windowTitle() != title)
    {
        setWindowTitle(title);
    }
}

//--------------------------------------------------------------------------
//! @brief      one icon for all tabs: tabs recording at the same time are
//!             averaged, one which is done counts 100 % until all are done
//--------------------------------------------------------------------------
void AppTabs::refreshTray()
{
    using Rec = MainWindow::RecState;

    bool recording = false;
    for (int i = 0; i < mpTabs->count(); i++)
    {
        MainWindow* w = workspace(i);
        recording = recording || (w && (w->recState() == Rec::RECORDING));
    }

    int count = 0, sum = 0;
    bool failed = false;
    QStringList tip;
    for (int i = 0; i < mpTabs->count(); i++)
    {
        MainWindow* w = workspace(i);
        if (w == nullptr)
        {
            continue;
        }
        if (recording && !mRecording)
        {
            // a new recording starts: forget how the earlier ones ended
            w->clearRecResult();
        }
        switch (w->recState())
        {
        case Rec::RECORDING:
            count++;
            sum += w->recPercent();
            tip << tr("%1: recording, %2 %").arg(w->recorderName()).arg(w->recPercent());
            break;
        case Rec::DONE:
            count++;
            sum += 100;
            tip << tr("%1: recording done").arg(w->recorderName());
            break;
        case Rec::FAILED:
            failed = true;
            tip << tr("%1: recording failed!").arg(w->recorderName());
            break;
        default:
            break;
        }
    }
    mRecording = recording;

    TrayIcon::State state = TrayIcon::State::IDLE;
    if (recording)      state = TrayIcon::State::RECORDING;
    else if (failed)    state = TrayIcon::State::FAILED;
    else if (count > 0) state = TrayIcon::State::DONE;

    tip.prepend(QString("%1 PRO").arg(c2n::PROGRAM_NAME));
    mpTray->setStatus(state, recording ? (sum / count) : 0, tip.join('\n'));
}

void AppTabs::closeEvent(QCloseEvent* e)
{
    QStringList busy;
    for (int i = 0; i < mpTabs->count(); i++)
    {
        if (MainWindow* w = workspace(i); w && w->isBusy())
        {
            busy << w->statusText();
        }
    }

    if (!busy.isEmpty()
        && (QMessageBox::warning(this, tr("Quit"),
                                 tr("Still working:\n%1\n\nQuit anyway? An interrupted transfer can "
                                    "leave the disc in a bad state.").arg(busy.join('\n')),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes))
    {
        e->ignore();
        return;
    }

    QSettings set;
    set.setValue("mainwindow", geometry());

    for (int i = 0; i < mpTabs->count(); i++)
    {
        if (MainWindow* w = workspace(i))
        {
            w->close();
        }
    }
    mTitleTimer.stop();
    mpTray->hide();
    QMainWindow::closeEvent(e);
}
