#pragma once

#include <QString>

namespace Timecode {

// HH:MM:SS:FF for integer frame rates; rounded for fractional ones.
inline QString format(int frame, double fps, bool withFrames = true)
{
    if (frame < 0) frame = 0;
    const int f = qMax(1, qRound(fps));
    const int totalSec = frame / f;
    const QString hms = QString("%1:%2:%3")
                            .arg(totalSec / 3600, 2, 10, QChar('0'))
                            .arg((totalSec / 60) % 60, 2, 10, QChar('0'))
                            .arg(totalSec % 60, 2, 10, QChar('0'));
    if (!withFrames) return hms;
    return hms + QString(":%1").arg(frame % f, 2, 10, QChar('0'));
}

} // namespace Timecode
