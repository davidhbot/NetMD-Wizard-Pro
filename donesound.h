#pragma once

namespace c2n
{
    /// play the short "transfer / download done" chime (non-blocking)
    void playDoneSound();

    /// play the duck quack: transfer / download failed (non-blocking)
    void playErrorSound();
}
