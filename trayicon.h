#pragma once
//------------------------------------------------------------------------------
//! @brief      icon in the notification area: overall progress of the recording
//!             red, blinking, with the percentage -> recording
//!             green with a check mark            -> all tracks are on the MD
//!             red with a "!"                     -> the recording failed
//------------------------------------------------------------------------------
#include <QIcon>
#include <QSystemTrayIcon>
#include <QTimer>

class TrayIcon : public QSystemTrayIcon
{
    Q_OBJECT

public:
    enum class State
    {
        IDLE,
        RECORDING,
        DONE,
        FAILED
    };

    explicit TrayIcon(QObject* parent = nullptr);

    //! @param[in]  state    what to show
    //! @param[in]  percent  overall progress (only used while recording)
    //! @param[in]  tip      tool tip
    void setStatus(State state, int percent, const QString& tip);

    //! draw the icon for a state (lit: bright half of the blinking)
    static QIcon render(State state, int percent, bool lit);

private:
    void redraw();

    State  mState   = State::IDLE;
    int    mPercent = 0;
    bool   mLit     = true;
    QTimer mBlink;
};
