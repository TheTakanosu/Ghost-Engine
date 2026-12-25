#pragma once

// Where a volume bar stands, and what mpv is told for it. mpv turns its own
// 0-100 into a cube: 25 is 1.6% of the sound, and the lower third of a bar
// was next to silence. This curve was chosen by ear (Batin, 2026-12-25):
// fuller at the bottom, and still opening up between 75 and 100.
//
// Only the bars speak it. What is saved (music/volume, youtube/volume, their
// volumeBack, mpv.conf's volume) stays in mpv's own numbers, so nobody's
// sound changes with an update, nor with going back to an older version.
namespace volumescale {

double toMpv(double bar);    // a bar's 0-100 (to 130, unchanged) as mpv's volume
double toBar(double mpv);    // and back
int most();                  // where the bars end: 100, or 130 when asked for
bool louder();               // Settings > Playback > Louder than 100%
double step(double bar, int steps);   // a key press or wheel notch: 5, near the bottom 2

} // namespace volumescale
