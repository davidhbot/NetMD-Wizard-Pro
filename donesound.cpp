// short pan flute arpeggio when a transfer or download is done,
// duck quack when it failed
// (kept apart from mainwindow.cpp: windows.h macros)
#include "donesound.h"
#include <QApplication>
#include <QByteArray>
#include <QFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace
{
    /// wav must stay alive: PlaySound(SND_MEMORY | SND_ASYNC) reads from it
    void playWav(QByteArray& wav, const char* resource)
    {
        if (wav.isEmpty())
        {
            QFile f(resource);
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

namespace c2n
{
    void playDoneSound()
    {
        static QByteArray wav;
        playWav(wav, ":/sound/done");
    }

    void playErrorSound()
    {
        static QByteArray wav;
        // a local build may bring its own sound (res/private, not in the repo)
        playWav(wav, QFile::exists(":/private/error") ? ":/private/error" : ":/sound/error");
    }
}
