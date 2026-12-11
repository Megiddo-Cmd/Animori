#!/usr/bin/env python3
"""Convert owned/licensed video to the PSP AMV1 MJPEG + PCM test format."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

try:
    from .amv_validate import AMVError, AMVHeader, AMVInfo, MAX_FRAMES, MAX_JPEG_BYTES, validate_amv
except ImportError:
    from amv_validate import AMVError, AMVHeader, AMVInfo, MAX_FRAMES, MAX_JPEG_BYTES, validate_amv

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_TEST = ROOT / "psp-client" / "assets" / "test.amv"
DEFAULT_BACKEND = ROOT / "backend" / "media" / "test.amv"
FPS = 15
WIDTH = 480
HEIGHT = 272
SAMPLE_RATE = 44100
SAMPLES_PER_FRAME = 2944
# Resample input to 44160 samples per source second, then play at 44100.
# Video and audio therefore have the same small (0.136%) playback slowdown.
# Simply splitting 44100-Hz input into 2944-sample blocks would accumulate drift.
ENCODE_RATE = FPS * SAMPLES_PER_FRAME
TEST_SECONDS = 8


class ConversionError(RuntimeError):
    pass


def _run(arguments: list[str]) -> subprocess.CompletedProcess:
    """Arguments are passed as an argv list, never through a shell."""
    try:
        return subprocess.run(arguments, check=True, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True)
    except FileNotFoundError as exc:
        raise ConversionError(f"missing executable: {arguments[0]}") from exc
    except subprocess.CalledProcessError as exc:
        # Keep a failed command readable, even if FFmpeg emits a long diagnostic.
        raise ConversionError(f"{arguments[0]} failed: {exc.stderr[-4000:].strip()}") from exc


def _ffmpeg() -> list[str]:
    return ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
            "-filter_threads", "1"]


def _video_options(directory: Path, quality: int) -> list[str]:
    return ["-map", "0:v:0", "-an", "-vf",
            f"fps={FPS},scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=decrease,"
            f"pad={WIDTH}:{HEIGHT}:(ow-iw)/2:(oh-ih)/2:color=black,setsar=1",
            "-c:v", "mjpeg", "-pix_fmt", "yuvj420p", "-q:v", str(quality),
            "-threads", "1", "-frames:v", str(MAX_FRAMES + 1),
            "-f", "image2", str(directory / "%06d.jpg")]


def _frames(directory: Path) -> list[Path]:
    frames = sorted(directory.glob("*.jpg"))
    if not 1 <= len(frames) <= MAX_FRAMES:
        raise ConversionError("source must produce 1..18000 frames (at most 20 minutes at 15 fps)")
    return frames


def _write_container(frames: list[Path], audio: Path | None, output: Path) -> AMVInfo:
    header = AMVHeader(WIDTH, HEIGHT, FPS, len(frames), SAMPLE_RATE, 2, SAMPLES_PER_FRAME)
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(prefix=output.name + ".", suffix=".tmp",
                                         dir=output.parent, delete=False) as container:
            temporary = Path(container.name)
            container.write(header.pack())
            with (audio.open("rb") if audio is not None else open(os.devnull, "rb")) as pcm:
                for path in frames:
                    # Never load a giant frame even if an encoder behaves unexpectedly.
                    with path.open("rb") as source:
                        jpeg = source.read(MAX_JPEG_BYTES + 1)
                    if not 4 <= len(jpeg) <= MAX_JPEG_BYTES:
                        raise ConversionError(f"{path.name} exceeds the 128 KiB JPEG limit; raise --quality")
                    block = pcm.read(header.pcm_bytes)
                    block += bytes(header.pcm_bytes - len(block))  # silence for absent/short audio
                    container.write(struct.pack("<2I", len(jpeg), len(block)))
                    container.write(jpeg)
                    container.write(block)
            container.flush()
            os.fsync(container.fileno())
        info = validate_amv(temporary)
        os.replace(temporary, output)
        temporary = None
        return info
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def _copy_to_backend(output: Path, backend_copy: Path | None) -> None:
    if backend_copy is None or backend_copy.resolve() == output.resolve():
        return
    destination = backend_copy.resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    # A failed copy must not leave a partially downloadable test file.
    descriptor, name = tempfile.mkstemp(prefix=destination.name + ".", suffix=".tmp",
                                        dir=destination.parent)
    os.close(descriptor)
    temporary = Path(name)
    try:
        shutil.copyfile(output, temporary)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)


def generate_test(output: str | Path = DEFAULT_TEST,
                  backend_copy: str | Path | None = None, quality: int = 4) -> AMVInfo:
    """Make 120 synthetic testsrc2 frames and a quiet 440-Hz sine; no downloaded media."""
    if not 2 <= quality <= 31:
        raise ConversionError("quality must be between 2 and 31")
    output = Path(output)
    with tempfile.TemporaryDirectory(prefix="amv-synthetic-") as name:
        directory = Path(name)
        _run(_ffmpeg() + ["-f", "lavfi", "-i",
                         f"testsrc2=size={WIDTH}x{HEIGHT}:rate={FPS}:duration={TEST_SECONDS}"]
             + _video_options(directory, quality))
        frames = _frames(directory)
        if len(frames) != FPS * TEST_SECONDS:
            raise ConversionError("synthetic generator did not produce exactly 120 frames")
        audio = directory / "audio.pcm"
        _run(_ffmpeg() + ["-f", "lavfi", "-i",
                         f"sine=frequency=440:sample_rate={SAMPLE_RATE}:duration={TEST_SECONDS}",
                         "-af", "volume=0.15", "-ar", str(ENCODE_RATE), "-ac", "2",
                         "-c:a", "pcm_s16le", "-f", "s16le", str(audio)])
        info = _write_container(frames, audio, output)
    _copy_to_backend(output, Path(backend_copy) if backend_copy is not None else None)
    return info


def convert_video(source: str | Path, output: str | Path, quality: int = 4) -> AMVInfo:
    source, output = Path(source).resolve(), Path(output).resolve()
    if not source.is_file():
        raise ConversionError(f"input is not a local file: {source}")
    if source == output:
        raise ConversionError("input and output must be different files")
    if not 2 <= quality <= 31:
        raise ConversionError("quality must be between 2 and 31")
    probe = _run(["ffprobe", "-v", "error", "-show_entries", "stream=codec_type",
                  "-of", "json", str(source)])
    try:
        streams = json.loads(probe.stdout).get("streams", [])
        has_video = any(stream.get("codec_type") == "video" for stream in streams)
        has_audio = any(stream.get("codec_type") == "audio" for stream in streams)
    except (ValueError, TypeError, AttributeError) as exc:
        raise ConversionError("invalid ffprobe stream response") from exc
    if not has_video:
        raise ConversionError("input has no video stream")
    with tempfile.TemporaryDirectory(prefix="amv-convert-") as name:
        directory = Path(name)
        _run(_ffmpeg() + ["-i", str(source)] + _video_options(directory, quality))
        frames = _frames(directory)
        audio: Path | None = None
        if has_audio:
            audio = directory / "audio.pcm"
            _run(_ffmpeg() + ["-i", str(source), "-map", "0:a:0", "-vn",
                             "-af", "aresample=async=1:first_pts=0",
                             "-t", f"{len(frames) / FPS:.9f}",
                             "-ar", str(ENCODE_RATE), "-ac", "2", "-c:a", "pcm_s16le",
                             "-f", "s16le", str(audio)])
        return _write_container(frames, audio, output)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, nargs="?", help="local owned/licensed input video")
    parser.add_argument("target", type=Path, nargs="?", help="output .amv path")
    parser.add_argument("-o", "--output", type=Path, help="output path (alternative to second positional)")
    parser.add_argument("--generate-test", action="store_true", help="generate 8 seconds of testsrc2 + sine")
    parser.add_argument("--no-backend-copy", action="store_true", help="do not copy synthetic test to backend/media")
    parser.add_argument("--quality", type=int, default=4, help="FFmpeg JPEG quality 2..31; larger means smaller files")
    args = parser.parse_args(argv)
    if args.output is not None and args.target is not None:
        parser.error("use either --output or the second positional output, not both")
    output = args.output or args.target
    if args.generate_test:
        if args.input is not None or args.target is not None:
            parser.error("--generate-test takes no positional input; use --output for a custom destination")
        output = output or DEFAULT_TEST
        operation = lambda: generate_test(output, None if args.no_backend_copy else DEFAULT_BACKEND,
                                          args.quality)
    else:
        if args.input is None or output is None:
            parser.error("supply INPUT OUTPUT, or use --generate-test")
        if args.no_backend_copy:
            parser.error("--no-backend-copy applies only to --generate-test")
        operation = lambda: convert_video(args.input, output, args.quality)
    try:
        info = operation()
    except (ConversionError, AMVError, OSError) as exc:
        print(f"Conversion failed: {exc}", file=sys.stderr)
        return 1
    print(f"Wrote {Path(output).resolve()}: {info.header.frame_count} frames, "
          f"{info.file_bytes} bytes, {info.header.audio_seconds:.6f}s audio-clock duration")
    if args.generate_test and not args.no_backend_copy:
        print(f"Copied identical test media to {DEFAULT_BACKEND}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
