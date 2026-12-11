# PSP AMV1 video playback

The player decodes baseline JPEG frames with libjpeg and plays signed 16-bit stereo PCM through PSPSDK audio. It runs in user mode. It does not decode H.264, MP4, or commercial anime streams. The backend must finish downloading a seekable `.amv` file before calling the player; this is local-file playback, not network streaming.

The included `test.amv` is generated entirely from FFmpeg `testsrc2` and a quiet 440 Hz sine. No third-party footage, music, or copyrighted episodes are included. Convert only video you own or have permission to use. AMV1 is this project's small custom container, not the unrelated AMV format used by some portable media players.

## Generate and validate media

The desktop tools require Python 3.10 or newer, FFmpeg, ffprobe, and Pillow. They use argument lists with `subprocess.run`, never a shell. Source paths are resolved to local absolute paths. Install Pillow if needed:

```sh
python3 -m pip install Pillow
```

Run these commands from the repository root:

```sh
# Generate eight nominal seconds of lawful synthetic video and sine audio.
# Writes both psp-client/assets/test.amv and backend/media/test.amv.
python3 tools/amv_convert.py --generate-test

# Convert a local video you own or are licensed to use.
python3 tools/amv_convert.py "/path/to/owned source.mp4" "backend/media/owned.amv"

# Explicit output flag and smaller JPEGs are also supported.
python3 tools/amv_convert.py "/path/to/owned source.mkv" \
  --output "backend/media/owned.amv" --quality 8

# Generate a separate fixture without replacing the backend sample.
python3 tools/amv_convert.py --generate-test \
  --output /tmp/test.amv --no-backend-copy

# Full validation includes decoding every JPEG with Pillow.
python3 tools/amv_validate.py psp-client/assets/test.amv --json

# Header/record/JPEG-marker checks only; no entropy decoding.
python3 tools/amv_validate.py psp-client/assets/test.amv --structure-only

python3 -m unittest discover -s tools -p 'test_amv.py' -v
```

The converter outputs 15 fps and a 480 × 272 canvas. It preserves source aspect ratio by scaling and adding black bars. It writes baseline MJPEG with 4:2:0 chroma and fixed-size PCM blocks. Sources without audio receive silence. Short audio is padded with silence; audio beyond the converted video is discarded. A source that produces more than 18,000 frames is rejected rather than silently truncated. Higher `--quality` values reduce JPEG size. Outputs are validated and atomically replaced, so a failed conversion preserves an existing output file.

## Exact container layout

All integer fields are unsigned 32-bit **little-endian**. The header is exactly 32 bytes, with no padding:

| Offset | Bytes | Field | Supported value |
| --- | ---: | --- | --- |
| 0 | 4 | Magic | ASCII `AMV1` |
| 4 | 4 | Width | 1–480 |
| 8 | 4 | Height | 1–272 |
| 12 | 4 | Nominal frames per second | 1–60; converter uses 15 |
| 16 | 4 | Frame count | 1–18,000 |
| 20 | 4 | PCM sample rate | 44,100 |
| 24 | 4 | Channels | 2 |
| 28 | 4 | Samples per frame, **per channel** | Multiple of 64, from 64 to 4,096; converter uses 2,944 |

The header is followed by exactly `frame_count` records:

```text
uint32_le jpeg_size
uint32_le pcm_size
uint8     jpeg[jpeg_size]
uint8     pcm[pcm_size]
```

`jpeg_size` must be between 4 and 131,072 bytes. Each JPEG must be a complete 8-bit baseline Huffman-coded image with dimensions equal to the container header. The player rejects progressive JPEG, arithmetic coding, unsupported colors, non-interleaved multiscans, and sampling factors greater than two. Grayscale and ordinary RGB/YCbCr JPEG are accepted. JPEG decoding uses a `setjmp` error handler and a strict source manager; damaged input does not cause libjpeg to terminate the application or silently append an EOI marker.

`pcm_size` must equal `samples_per_frame × 2 channels × 2 bytes`. Samples are interleaved `L, R, L, R, ...`, signed 16-bit little-endian. At the converter's settings, every block is 11,776 bytes. The PSP is little-endian, so these bytes are submitted directly to the stereo audio channel.

There is no file-level index, footer, metadata section, optional empty PCM block, or trailing data. The player builds its own bounded frame-offset index. Files must fit signed 32-bit PSP stdio offsets, at most 2,147,483,647 bytes.

## Audio clock and nominal duration

At 15 fps, 44,100 Hz would require 2,940 samples per frame. PSPSDK's normal audio channel requires a multiple of 64, so the converter uses 2,944. It resamples source audio to 44,160 samples per source second and stores those samples under the container's 44,100 Hz playback rate. Video and audio therefore slow down together slightly instead of accumulating synchronization drift.

The synthetic sample has 120 frames and eight nominal video seconds. Its audio-clock duration is 8.010884 seconds. Seek and saved-position calculations use the integer header fps, while successful audio playback is paced by `sceAudioOutputBlocking`. Two aligned PCM buffers prevent the next frame load from overwriting a chunk that is still playing. The final queued chunk is drained before cleanup. Decode work that takes longer than an audio block can still cause underruns; hardware performance has not been measured.

The initial volume is one eighth of `PSP_AUDIO_VOLUME_MAX`. The synthetic sine is additionally attenuated. Start with the device volume low when testing.

### User-mode frequency limitation

In the installed PSPSDK, `sceAudioSetFrequency` belongs to the kernel-only `libpspaudio_driver`, not the user-mode `libpspaudio`. Importing that library would defeat the user-mode requirement. The player therefore keeps `sceAudioSetFrequency` as an optional weak reference for a safe integration-supplied shim. When available, it is called with 44,100; otherwise the player uses the normal channel's default 44.1 kHz.

Do **not** link `libpspaudio_driver` to make that weak symbol resolve. There is no kernel-mode code or privilege escalation in this player. A failed shim, failed channel reservation, or failed audio output switches playback to silent timer pacing. Timer mode uses the nominal header fps and displays a notice. The player cannot force a globally changed hardware audio frequency back to 44.1 kHz through the normal user-mode channel API.

## Player API and integration

The caller must initialize the existing renderer and keep its system exit callback active. The public declaration is in `psp-client/include/player.h`:

```c
int player_run(const char *path, int start_seconds, int *end_seconds);
```

| Return | Meaning |
| ---: | --- |
| `0` | Finished, including a resume request at or beyond the end |
| `1` | User exited with Cross or START |
| `-1` | File, validation, allocation, seek, or JPEG failure; error screen acknowledged |

A negative start position is clamped to zero. A position at or beyond the frame count returns finished without decoding a frame. A non-null `end_seconds` receives the next unplayed frame's whole-second position, `floor(frame / fps)`. The caller owns persistence of that returned position. If the header cannot be validated, the nonnegative requested position is retained. This interface does not write a save file itself.

The player centers the decoded frame at its original size on a black 480 × 272 screen. There is no runtime scaling. The converter normally fills that canvas; a valid 320 × 180 container would be centered with black bars. A pause/timer notice is drawn at the bottom. Normal audio-backed playback leaves the image unobscured.

| PSP button | Action |
| --- | --- |
| Circle | Toggle pause/play |
| Cross | Exit and return position |
| START | Exit and return position |
| D-pad Left | Seek back five nominal seconds, clamped to the beginning |
| D-pad Right | Seek forward five nominal seconds, clamped to the last frame |

Input is polled with `sceCtrlPeekBufferPositive` and acted on only at a new press edge. Held buttons do not repeat, and buttons held while entering playback must first be released. Pause stops submitting audio; the already queued chunk can finish. Seeking drains that chunk before showing the target. Seeking while paused previews the target without submitting PCM.

The parent application needs the player object and user-mode libraries in its build. The delegated module does not modify the project's Makefile, renderer, or main module. Integration normally adds `src/player/player.o` to `OBJS` and `-ljpeg -lpspaudio -lpspctrl` to `LIBS`, alongside the application's other existing libraries.

The player object was compiled with the installed SDK using:

```sh
export PSPDEV=/home/ubuntu/pspdev
export PATH="$PSPDEV/bin:$PATH"
cd psp-client
psp-gcc -O2 -G0 -Wall -Wextra -Werror -std=gnu99 \
  -Iinclude -I"$PSPDEV/psp/include" -I"$PSPDEV/psp/sdk/include" \
  -c src/player/player.c -o src/player/player.o
```

## Validation and memory bounds

The player reads and validates the header and every record length before allocating media buffers. It checks file offsets by subtracting available bytes before adding record lengths, preventing unsigned-wraparound attacks. A second pass fills the bounded index. Each playback read rechecks sizes against the next recorded offset, detects short reads, and validates JPEG dimensions before decompression.

The variable application-owned buffers total at most 758,080 bytes: a 72,000-byte frame index, a 522,240-byte RGBA frame, one 131,072-byte compressed JPEG buffer, and two PCM buffers totaling 32,768 bytes. The small decoder object, libjpeg state, libc file buffer, and renderer framebuffers are additional. Only one JPEG is decoded at a time. The libjpeg memory-manager hint is 2 MiB; it is not a universal hard heap cap. Rejecting progressive/multiscan images and bounding dimensions and sampling limits normal baseline decoder work. All allocated buffers, file handles, decoder state, and reserved audio channels are released on completion, user exit, or failure. Error text remains visible until a new Cross/START press acknowledges it.

## Checks performed

The desktop suite passed **53 tests**, with no skips. Tests cover the exact little-endian header, zero/out-of-range values, 32-bit malicious lengths, truncated headers and records, invalid PCM sizes, trailing data, JPEG dimension mismatches, progressive JPEG, malformed JPEG segments, signed PCM round trips, CLI exit codes, atomic-write failure, paths containing shell metacharacters, source conversion with and without audio, and actual eight-second synthetic generation with identical backend copying.

The PSP player object compiled without warnings under `-Werror`. An additional out-of-tree native host smoke harness decoded all 120 fixture JPEGs using the actual player C code and host libjpeg, then passed eight playback scenarios with mocked PSP APIs under AddressSanitizer and UndefinedBehaviorSanitizer. That harness is a host-code check, not PSP emulation.

Both generated media files are **3,017,552 bytes**. Their largest JPEG is 14,647 bytes. The files are byte-identical:

```text
psp-client/assets/test.amv
backend/media/test.amv
SHA-256: a316f6884270588872f620923c289bc9c1f7589372cfb2496fa3864a40085407
```

No PSP hardware or PPSSPP playback test was performed. Controller behavior, audible output, sustained frame rate, and user-mode device loading still require testing on the target. AMV1 is designed for small legal test files; it is storage-heavy and offers no DRM, subtitle, live-streaming, or adaptive-bitrate support.
