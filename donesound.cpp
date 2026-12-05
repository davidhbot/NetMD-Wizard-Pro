// short pan flute arpeggio when all tracks are on the MiniDisc
// (kept apart from mainwindow.cpp: windows.h macros)
#include "donesound.h"
#include <QApplication>
#include <QByteArray>
#include <QFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace c2n
{
    void playDoneSound()
    {
        // PlaySound(SND_MEMORY | SND_ASYNC) needs the buffer to stay alive
        static QByteArray wav;
        if (wav.isEmpty())
        {
            QFile f(":/sound/done");
            if (f.open(QIODevice::ReadOnly))
            {
                wav = f.readAll();
            }
        }

#ifdef Q_OS_WIN
        if (!wav.isEmpty()
            && PlaySoundA(wav.constData(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT))
        {
            return;
        }
#endif
        QApplication::beep();
    }
}
