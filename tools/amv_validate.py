#!/usr/bin/env python3
"""Validate the PSP AMV1 format; not the unrelated commercial AMV format."""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import io
import json
from pathlib import Path
import struct
import sys
import warnings
from typing import BinaryIO

HEADER = struct.Struct("<4s7I")
RECORD = struct.Struct("<2I")
MAX_JPEG_BYTES = 128 * 1024
MAX_FRAMES = 18000
MAX_WIDTH = 480
MAX_HEIGHT = 272
MAX_SAMPLES = 4096
MAX_FILE_BYTES = 0x7FFFFFFF  # PSP stdio uses signed 32-bit seek offsets.


class AMVError(ValueError):
    """Invalid, truncated, or unsupported media."""


@dataclass(frozen=True)
class AMVHeader:
    width: int
    height: int
    fps: int
    frame_count: int
    sample_rate: int
    channels: int
    samples_per_frame: int

    @property
    def pcm_bytes(self) -> int:
        return self.samples_per_frame * 4

    @property
    def video_seconds(self) -> float:
        return self.frame_count / self.fps

    @property
    def audio_seconds(self) -> float:
        return self.frame_count * self.samples_per_frame / self.sample_rate

    def pack(self) -> bytes:
        return HEADER.pack(b"AMV1", self.width, self.height, self.fps,
                           self.frame_count, self.sample_rate, self.channels,
                           self.samples_per_frame)


@dataclass(frozen=True)
class FrameInfo:
    offset: int
    jpeg_size: int
    pcm_size: int


@dataclass(frozen=True)
class AMVInfo:
    header: AMVHeader
    frames: tuple[FrameInfo, ...]
    file_bytes: int
    max_jpeg_bytes: int

    def summary(self) -> dict:
        result = asdict(self.header)
        result.update(file_bytes=self.file_bytes,
                      max_jpeg_bytes=self.max_jpeg_bytes,
                      video_seconds=self.header.video_seconds,
                      audio_seconds=self.header.audio_seconds)
        return result


def parse_header(data: bytes) -> AMVHeader:
    if len(data) != HEADER.size:
        raise AMVError("AMV1 header must be exactly 32 bytes")
    magic, *values = HEADER.unpack(data)
    if magic != b"AMV1":
        raise AMVError("bad AMV1 magic")
    header = AMVHeader(*values)
    if not 1 <= header.width <= MAX_WIDTH or not 1 <= header.height <= MAX_HEIGHT:
        raise AMVError("dimensions must be within 480 x 272")
    if not 1 <= header.fps <= 60:
        raise AMVError("fps must be between 1 and 60")
    if not 1 <= header.frame_count <= MAX_FRAMES:
        raise AMVError("frame count must be between 1 and 18000")
    if header.sample_rate != 44100 or header.channels != 2:
        raise AMVError("PCM must be 44100 Hz, stereo, signed little-endian 16-bit")
    if not 64 <= header.samples_per_frame <= MAX_SAMPLES or header.samples_per_frame % 64:
        raise AMVError("samples_per_frame must be 64-aligned and at most 4096")
    return header


def _jpeg_header(data: bytes, header: AMVHeader) -> None:
    """Check baseline SOF dimensions before a decoder can allocate pixels."""
    if len(data) < 4 or data[:2] != b"\xff\xd8" or data[-2:] != b"\xff\xd9":
        raise AMVError("JPEG must have complete SOI and EOI markers")
    offset = 2
    saw_sof = False
    component_count = 0
    while offset < len(data) - 2:
        if data[offset] != 0xFF:
            raise AMVError("invalid JPEG marker")
        while offset < len(data) and data[offset] == 0xFF:
            offset += 1
        if offset >= len(data):
            raise AMVError("truncated JPEG marker")
        marker = data[offset]
        offset += 1
        if marker in (0, 0xD8, 0xD9) or 0xD0 <= marker <= 0xD7:
            raise AMVError("unexpected JPEG marker before scan")
        if offset + 2 > len(data):
            raise AMVError("truncated JPEG segment")
        length = int.from_bytes(data[offset:offset + 2], "big")
        if length < 2 or length > len(data) - offset:
            raise AMVError("invalid JPEG segment length")
        payload = data[offset + 2:offset + length]
        offset += length
        if marker in (0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                      0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF, 0xCC):
            raise AMVError("only baseline, Huffman JPEG is supported")
        if marker == 0xC0:
            if saw_sof or len(payload) < 6:
                raise AMVError("invalid JPEG SOF")
            precision = payload[0]
            height = int.from_bytes(payload[1:3], "big")
            width = int.from_bytes(payload[3:5], "big")
            component_count = payload[5]
            if precision != 8 or (width, height) != (header.width, header.height):
                raise AMVError("JPEG dimensions/precision differ from AMV1 header")
            if component_count not in (1, 3) or len(payload) != 6 + 3 * component_count:
                raise AMVError("unsupported JPEG components")
            for index in range(component_count):
                sampling = payload[7 + 3 * index]
                if not 1 <= sampling >> 4 <= 2 or not 1 <= sampling & 15 <= 2:
                    raise AMVError("unsupported JPEG sampling factors")
            saw_sof = True
        if marker == 0xDA:
            if not saw_sof or len(payload) < 1 or payload[0] != component_count:
                raise AMVError("JPEG must have one interleaved baseline scan")
            if len(payload) != 1 + component_count * 2 + 3 or payload[-3:] != b"\x00\x3f\x00":
                raise AMVError("invalid baseline JPEG scan")
            return
    raise AMVError("JPEG has no image scan")


def validate_jpeg(data: bytes, header: AMVHeader, decode: bool = True) -> None:
    _jpeg_header(data, header)
    if not decode:
        return
    try:
        from PIL import Image
    except ImportError as exc:
        raise AMVError("JPEG decoding needs Pillow (python3 -m pip install Pillow)") from exc
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            with Image.open(io.BytesIO(data)) as image:
                if image.format != "JPEG" or image.size != (header.width, header.height):
                    raise AMVError("JPEG dimensions differ from AMV1 header")
                if image.mode not in ("RGB", "L") or image.info.get("progressive"):
                    raise AMVError("unsupported JPEG color mode or progressive scan")
                image.load()  # LOAD_TRUNCATED_IMAGES remains false by default.
    except AMVError:
        raise
    except (OSError, ValueError, SyntaxError, Warning) as exc:
        raise AMVError(f"JPEG decode failed: {exc}") from exc


def validate_stream(stream: BinaryIO, decode_jpeg: bool = True) -> AMVInfo:
    stream.seek(0, 2)
    file_size = stream.tell()
    if file_size > MAX_FILE_BYTES:
        raise AMVError("file exceeds PSP signed 32-bit seek range")
    stream.seek(0)
    header = parse_header(stream.read(HEADER.size))
    minimum = HEADER.size + header.frame_count * (RECORD.size + 4 + header.pcm_bytes)
    if file_size < minimum:
        raise AMVError("file too short for declared records")
    frames: list[FrameInfo] = []
    offset = HEADER.size
    largest = 0
    for frame in range(header.frame_count):
        remaining = file_size - offset
        if remaining < RECORD.size:
            raise AMVError(f"frame {frame}: truncated record header")
        sizes = stream.read(RECORD.size)
        if len(sizes) != RECORD.size:
            raise AMVError(f"frame {frame}: truncated record header")
        jpeg_size, pcm_size = RECORD.unpack(sizes)
        if not 4 <= jpeg_size <= MAX_JPEG_BYTES:
            raise AMVError(f"frame {frame}: JPEG size must be 4..131072 bytes")
        if pcm_size != header.pcm_bytes:
            raise AMVError(f"frame {frame}: incorrect PCM size")
        remaining -= RECORD.size
        if jpeg_size > remaining or pcm_size > remaining - jpeg_size:
            raise AMVError(f"frame {frame}: truncated JPEG or PCM")
        jpeg = stream.read(jpeg_size)
        if len(jpeg) != jpeg_size:
            raise AMVError(f"frame {frame}: short JPEG read")
        try:
            validate_jpeg(jpeg, header, decode_jpeg)
        except AMVError as exc:
            raise AMVError(f"frame {frame}: {exc}") from exc
        # Desktop validation also checks PCM is actually readable, not just seekable.
        pcm = stream.read(pcm_size)
        if len(pcm) != pcm_size:
            raise AMVError(f"frame {frame}: short PCM read")
        frames.append(FrameInfo(offset, jpeg_size, pcm_size))
        largest = max(largest, jpeg_size)
        offset += RECORD.size + jpeg_size + pcm_size
    if offset != file_size or stream.read(1):
        raise AMVError("unexpected trailing file data")
    return AMVInfo(header, tuple(frames), file_size, largest)


def validate_amv(path: str | Path, decode_jpeg: bool = True) -> AMVInfo:
    with Path(path).open("rb") as stream:
        return validate_stream(stream, decode_jpeg)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--json", action="store_true", help="print machine-readable statistics")
    parser.add_argument("--structure-only", action="store_true",
                        help="skip Pillow entropy decoding; checks JPEG headers and AMV1 bounds")
    args = parser.parse_args(argv)
    try:
        info = validate_amv(args.path, decode_jpeg=not args.structure_only)
    except (AMVError, OSError) as exc:
        print(f"Invalid AMV1: {exc}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(info.summary(), indent=2, sort_keys=True))
    else:
        h = info.header
        print(f"Valid AMV1: {h.width}x{h.height}, {h.fps} fps, {h.frame_count} frames, "
              f"{h.video_seconds:.3f}s video / {h.audio_seconds:.3f}s audio, "
              f"{info.file_bytes} bytes; largest JPEG {info.max_jpeg_bytes} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
