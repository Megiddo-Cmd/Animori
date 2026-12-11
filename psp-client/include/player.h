#ifndef ANIMORI_PLAYER_H
#define ANIMORI_PLAYER_H

/* Play a completely downloaded, seekable AMV1 file in user mode.
 * start_seconds is clamped to zero; at/past EOF returns finished immediately.
 * end_seconds, when non-NULL, receives the next unplayed frame's whole-second
 * position (floor(frame / fps)), including on user exit or playback failure.
 * If the header is invalid it retains the nonnegative requested position.
 * Returns 0 at EOF, 1 for Cross/START, or -1 after an acknowledged error UI.
 * Circle toggles pause, Left/Right seek five nominal seconds, no key repeats.
 * The caller must initialize render and keep its exit callback active.
 */
int player_run(const char *path, int start_seconds, int *end_seconds);

#endif
