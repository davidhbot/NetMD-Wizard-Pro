// short pan flute arpeggio when a transfer or download is done,
// duck quack when it failed
// (kept apart from mainwindow.cpp: windows.h macros)
#include "donesound.h"
#include <QApplication>
#include <QByteArray>
#include <QDebug>
#include <QFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace
{
    /// read a WAV file, empty if it can't be read or isn't one
    QByteArray readWav(const QString& name)
    {
        QFile f(name);
        if (!name.isEmpty() && f.open(QIODevice::ReadOnly))
        {
            const QByteArray wav = f.readAll();
            if (wav.startsWith("RIFF") && (wav.mid(8, 4) == "WAVE"))
            {
                return wav;
            }
        }
        return QByteArray();
    }

    void playWav(const QString& custom, const char* builtIn)
    {
#ifdef Q_OS_WIN
        // PlaySound(SND_MEMORY | SND_ASYNC) reads from the buffer while it
        // plays: stop the running sound before the buffer changes
        static QByteArray wav;
        PlaySoundA(nullptr, nullptr, 0);

        for (const QString& name : {custom, QString(builtIn)})
        {
            wav = readWav(name);
            if (!wav.isEmpty()
                && PlaySoundA(wav.constData(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT))
            {
                return;
            }
            if (!name.isEmpty())
            {
                qWarning() << "Can't play sound" << name;
            }
        }
#else
        Q_UNUSED(custom)
        Q_UNUSED(builtIn)
#endif
        QApplication::beep();
    }
}

namespace c2n
{
    void playDoneSound(const QString& custom)
    {
        playWav(custom, ":/sound/done");
    }

    void playErrorSound(const QString& custom)
    {
        playWav(custom, ":/sound/error");
    }
}
