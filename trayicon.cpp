#include "trayicon.h"
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

TrayIcon::TrayIcon(QObject* parent)
    : QSystemTrayIcon(parent)
{
    mBlink.setInterval(600);
    connect(&mBlink, &QTimer::timeout, this, [this]() {
        mLit = !mLit;
        redraw();
    });
    redraw();
}

void TrayIcon::setStatus(State state, int percent, const QString& tip)
{
    if (toolTip() != tip)
    {
        setToolTip(tip);
    }

    if ((state == mState) && (percent == mPercent))
    {
        return;
    }

    if (state != mState)
    {
        mLit = true;
        if (state == State::RECORDING)
        {
            mBlink.start();
        }
        else
        {
            mBlink.stop();
        }
    }
    mState   = state;
    mPercent = percent;
    redraw();
}

void TrayIcon::redraw()
{
    setIcon(render(mState, mPercent, mLit));
}

QIcon TrayIcon::render(State state, int percent, bool lit)
{
    if (state == State::IDLE)
    {
        return QIcon(":/main/icon");
    }

    QIcon icon;
    // one drawing per size Windows asks for (100 % ... 300 % scaling): scaled digits get blurry
    for (int sz : {16, 20, 24, 28, 32, 40, 48})
    {
        QPixmap pix(sz, sz);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);

        QColor back(0x1f, 0x9d, 0x3a);              // green: done
        if (state != State::DONE)
        {
            // the dark half of the blinking keeps the number readable
            back = lit ? QColor(0xe0, 0x1b, 0x1b) : QColor(0x5a, 0x0c, 0x0c);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(back);
        p.drawRoundedRect(QRectF(0, 0, sz, sz), sz * 0.2, sz * 0.2);

        if (state == State::DONE)
        {
            QPainterPath check;
            check.moveTo(sz * 0.22, sz * 0.53);
            check.lineTo(sz * 0.42, sz * 0.73);
            check.lineTo(sz * 0.79, sz * 0.29);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::white, sz * 0.14, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(check);
        }
        else
        {
            // glyphs as a path, fitted to the icon: independent of font metrics
            const QString text = (state == State::FAILED) ? QString("!") : QString::number(qBound(0, percent, 99));
            QFont font("Segoe UI");
            font.setBold(true);
            font.setPixelSize(100);
            QPainterPath path;
            path.addText(0, 0, font, text);
            const QRectF box = path.boundingRect();
            const double scale = qMin(sz * 0.88 / box.width(), sz * 0.72 / box.height());
            p.translate(sz / 2.0, sz / 2.0);
            p.scale(scale, scale);
            p.translate(-box.center());
            p.fillPath(path, Qt::white);
        }
        p.end();
        icon.addPixmap(pix);
    }
    return icon;
}
