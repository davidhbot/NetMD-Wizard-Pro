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

    // notification area: progress of this tab's recording; a click shows the tab
    auto* tray = new TrayIcon(this);
    mTrays.insert(w, tray);
    connect(tray, &QSystemTrayIcon::activated, w, [this, w](QSystemTrayIcon::ActivationReason r) {
        if ((r == QSystemTrayIcon::Trigger) || (r == QSystemTrayIcon::DoubleClick))
        {
            mpTabs->setCurrentWidget(w);
            setWindowState(windowState() & ~Qt::WindowMinimized);
            show();
            raise();
            activateWindow();
        }
    });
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
    delete mTrays.take(w);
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
//! @brief      one icon per tab. The first tab always has its icon, the
//!             others only once they record (no row of idle icons)
//--------------------------------------------------------------------------
void AppTabs::refreshTray()
{
    for (int i = 0; i < mpTabs->count(); i++)
    {
        MainWindow* w    = workspace(i);
        TrayIcon*   tray = mTrays.value(w);
        if (tray == nullptr)
        {
            continue;
        }

        TrayIcon::State state   = TrayIcon::State::IDLE;
        int             percent = 0;
        QString         tip     = QString("%1 PRO").arg(c2n::PROGRAM_NAME);
        const QString   name    = QString("%1 - %2").arg(w->tag()).arg(w->recorderName());
        switch (w->recState())
        {
        case MainWindow::RecState::RECORDING:
            state   = TrayIcon::State::RECORDING;
            percent = w->recPercent();
            tip     = tr("%1: recording, %2 %").arg(name).arg(percent);
            break;
        case MainWindow::RecState::DONE:
            state = TrayIcon::State::DONE;
            tip   = tr("%1: recording done").arg(name);
            break;
        case MainWindow::RecState::FAILED:
            state = TrayIcon::State::FAILED;
            tip   = tr("%1: recording failed!").arg(name);
            break;
        default:
            break;
        }
        tray->setStatus(state, percent, tip);

        const bool show = (i == 0) || (state != TrayIcon::State::IDLE);
        if (tray->isVisible() != show)
        {
            tray->setVisible(show);
        }
    }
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
    for (TrayIcon* tray : mTrays)
    {
        tray->hide();
    }
    QMainWindow::closeEvent(e);
}
