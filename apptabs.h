#pragma once
//------------------------------------------------------------------------------
//! @brief      top level window: one tab per recorder workspace
//!             (each tab is a complete MainWindow with its own NetMD
//!             connection, CD / file list, transfer queue and messages)
//------------------------------------------------------------------------------
#include <QMainWindow>
#include <QTabWidget>
#include <QTimer>
#include "trayicon.h"

class MainWindow;
class SettingsDlg;

class AppTabs : public QMainWindow
{
    Q_OBJECT

public:
    explicit AppTabs(QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* e) override;

private slots:
    MainWindow* addWorkspace();
    void closeWorkspace(int index);
    void refreshTitles();
    void refreshTray();

private:
    MainWindow* workspace(int index) const;

    QTabWidget*  mpTabs     = nullptr;
    SettingsDlg* mpSettings = nullptr;
    QTimer       mTitleTimer;
    int          mNextNo    = 1;
    TrayIcon*    mpTray     = nullptr;  ///< overall recording progress of all tabs
    bool         mRecording = false;    ///< at least one tab was recording at the last look
};
