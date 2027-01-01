#pragma once

#include <QString>

namespace c2n
{
    // custom: WAV file chosen in the settings; empty or unreadable: built-in sound

    /// play the short "transfer / download done" chime (non-blocking)
    void playDoneSound(const QString& custom);

    /// play the duck quack: transfer / download failed (non-blocking)
    void playErrorSound(const QString& custom);
}
