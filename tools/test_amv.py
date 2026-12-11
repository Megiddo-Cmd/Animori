#!/usr/bin/env python3
"""Run with python3 -m unittest discover -s tools -p 'test_amv.py' -v."""
from __future__ import annotations

import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

from PIL import Image

try:
    from . import amv_convert as convert
    from . import amv_validate as validate
except ImportError:
    import amv_convert as convert
    import amv_validate as validate

ROOT = Path(__file__).resolve().parents[1]


def jpeg_bytes(width: int = 8, height: int = 8, progressive: bool = False) -> bytes:
    output = io.BytesIO()
    Image.new("RGB", (width, height), (30, 90, 150)).save(
        output, format="JPEG", quality=80, progressive=progressive)
    return output.getvalue()


def header_values(**changes: int) -> bytes:
    values = dict(width=8, height=8, fps=15, frame_count=1,
                  sample_rate=44100, channels=2, samples_per_frame=64)
    values.update(changes)
    return validate.AMVHeader(**values).pack()


def container_bytes(jpeg: bytes | None = None, pcm: bytes | None = None,
                    **header_changes: int) -> bytes:
    jpeg = jpeg_bytes() if jpeg is None else jpeg
    pcm = bytes(256) if pcm is None else pcm
    return header_values(**header_changes) + struct.pack("<2I", len(jpeg), len(pcm)) + jpeg + pcm


class HeaderTests(unittest.TestCase):
    def test_exact_header_layout_and_little_endian(self):
        data = header_values(width=480, height=272, samples_per_frame=2944)
        self.assertEqual(len(data), 32)
        self.assertEqual(data[:4], b"AMV1")
        self.assertEqual(data[4:8], b"\xe0\x01\x00\x00")
        header = validate.parse_header(data)
        self.assertEqual((header.width, header.height, header.fps), (480, 272, 15))
        self.assertEqual(header.pcm_bytes, 11776)
        self.assertEqual(header.pack(), data)

    def test_truncated_header(self):
        for length in range(32):
            with self.subTest(length=length), self.assertRaises(validate.AMVError):
                validate.parse_header(header_values()[:length])

    def test_extra_header_bytes(self):
        with self.assertRaises(validate.AMVError):
            validate.parse_header(header_values() + b"\0")

    def test_bad_magic(self):
        with self.assertRaises(validate.AMVError):
            validate.parse_header(b"AMV2" + header_values()[4:])

    def test_valid_boundary_values(self):
        h = validate.parse_header(header_values(width=480, height=272, fps=60,
                                                frame_count=18000, samples_per_frame=4096))
        self.assertEqual(h.frame_count, 18000)
        h = validate.parse_header(header_values(width=1, height=1, fps=1,
                                                samples_per_frame=64))
        self.assertEqual(h.width, 1)


# Each invalid field is a separate counted unittest rather than a hidden subtest.
INVALID_HEADERS = {
    "width_zero": {"width": 0},
    "width_too_large": {"width": 481},
    "height_zero": {"height": 0},
    "height_too_large": {"height": 273},
    "fps_zero": {"fps": 0},
    "fps_too_large": {"fps": 61},
    "count_zero": {"frame_count": 0},
    "count_too_large": {"frame_count": 18001},
    "count_uint32_overflow": {"frame_count": 0xFFFFFFFF},
    "wrong_sample_rate": {"sample_rate": 48000},
    "mono_channels": {"channels": 1},
    "channels_overflow": {"channels": 0xFFFFFFFF},
    "samples_zero": {"samples_per_frame": 0},
    "samples_unaligned": {"samples_per_frame": 2940},
    "samples_too_large": {"samples_per_frame": 4160},
    "samples_uint32_overflow": {"samples_per_frame": 0xFFFFFFFF},
}


def invalid_header_test(changes):
    def test(self):
        with self.assertRaises(validate.AMVError):
            validate.parse_header(header_values(**changes))
    return test


for name, changes in INVALID_HEADERS.items():
    setattr(HeaderTests, "test_reject_" + name, invalid_header_test(changes))


class ContainerTests(unittest.TestCase):
    def check_invalid(self, data: bytes):
        with self.assertRaises(validate.AMVError):
            validate.validate_stream(io.BytesIO(data))

    def test_valid_single_frame_and_index(self):
        data = container_bytes()
        info = validate.validate_stream(io.BytesIO(data))
        self.assertEqual(info.file_bytes, len(data))
        self.assertEqual(info.frames[0].offset, 32)
        self.assertEqual(info.frames[0].pcm_size, 256)
        self.assertEqual(info.header.frame_count, 1)

    def test_valid_multi_frame_index(self):
        one = container_bytes()
        record = one[32:]
        data = header_values(frame_count=3) + record * 3
        info = validate.validate_stream(io.BytesIO(data))
        self.assertEqual([frame.offset for frame in info.frames],
                         [32, 32 + len(record), 32 + len(record) * 2])

    def test_truncated_record_prefix(self):
        self.check_invalid(header_values() + b"\x01" * 7)

    def test_truncated_jpeg(self):
        self.check_invalid(container_bytes()[:-300])

    def test_truncated_pcm(self):
        self.check_invalid(container_bytes()[:-1])

    def test_second_record_truncated(self):
        data = container_bytes()
        self.check_invalid(header_values(frame_count=2) + data[32:] + data[32:40])

    def test_jpeg_size_zero(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", 0, 256) + data[40:])

    def test_jpeg_size_over_limit(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", 131073, 256) + data[40:])

    def test_uint32_record_overflow(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", 0xFFFFFFFF, 0xFFFFFFFF) + data[40:])

    def test_bounded_sizes_but_past_eof(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", 131072, 256) + data[40:])

    def test_pcm_size_zero(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", len(jpeg_bytes()), 0) + data[40:])

    def test_pcm_size_wrong(self):
        data = container_bytes()
        self.check_invalid(data[:32] + struct.pack("<2I", len(jpeg_bytes()), 255) + data[40:])

    def test_trailing_data(self):
        self.check_invalid(container_bytes() + b"unexpected")

    def test_file_exceeds_signed_seek_range(self):
        with tempfile.TemporaryFile() as stream:
            stream.truncate(validate.MAX_FILE_BYTES + 1)  # sparse; no 2-GiB allocation
            with self.assertRaises(validate.AMVError):
                validate.validate_stream(stream)

    def test_jpeg_is_not_jpeg(self):
        self.check_invalid(container_bytes(jpeg=b"not an image"))

    def test_jpeg_header_dimensions_differ(self):
        self.check_invalid(container_bytes(jpeg=jpeg_bytes(9, 8)))

    def test_jpeg_progressive_rejected(self):
        self.check_invalid(container_bytes(jpeg=jpeg_bytes(progressive=True)))

    def test_jpeg_missing_eoi_rejected(self):
        self.check_invalid(container_bytes(jpeg=jpeg_bytes()[:-2]))

    def test_jpeg_segment_length_overflow(self):
        self.check_invalid(container_bytes(jpeg=b"\xff\xd8\xff\xe0\xff\xff\xff\xd9"))

    def test_jpeg_no_scan(self):
        self.check_invalid(container_bytes(jpeg=b"\xff\xd8\xff\xd9"))

    def test_pcm_signed_stereo_little_endian_roundtrip(self):
        samples = (-32768, 32767, -1234, 1234) * 32
        pcm = struct.pack("<128h", *samples)
        data = container_bytes(pcm=pcm)
        info = validate.validate_stream(io.BytesIO(data))
        start = 32 + 8 + info.frames[0].jpeg_size
        self.assertEqual(struct.unpack("<128h", data[start:]), samples)

    def test_structure_only_still_checks_bounds(self):
        data = container_bytes()
        self.assertEqual(validate.validate_stream(io.BytesIO(data), False).header.width, 8)
        with self.assertRaises(validate.AMVError):
            validate.validate_stream(io.BytesIO(data[:-1]), False)

    def test_validator_cli_json(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "valid.amv"
            path.write_bytes(container_bytes())
            result = subprocess.run([sys.executable, str(ROOT / "tools" / "amv_validate.py"),
                                     str(path), "--json"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)["frame_count"], 1)

    def test_validator_cli_rejects_invalid(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad.amv"
            path.write_bytes(b"AMV1")
            result = subprocess.run([sys.executable, str(ROOT / "tools" / "amv_validate.py"),
                                     str(path)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("Invalid AMV1", result.stderr)


@unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg/ffprobe required")
class ConversionTests(unittest.TestCase):
    def test_real_eight_second_generation_and_backend_copy(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "assets" / "test.amv"
            backend = Path(directory) / "backend" / "media" / "test.amv"
            generated = convert.generate_test(output, backend)
            info = validate.validate_amv(output)
            self.assertEqual(generated, info)
            self.assertEqual(output.read_bytes(), backend.read_bytes())
            h = info.header
            self.assertEqual((h.width, h.height, h.fps, h.frame_count), (480, 272, 15, 120))
            self.assertEqual((h.sample_rate, h.channels, h.samples_per_frame), (44100, 2, 2944))
            self.assertAlmostEqual(h.video_seconds, 8.0)
            self.assertAlmostEqual(h.audio_seconds, 8.010884353741497)
            self.assertLessEqual(info.max_jpeg_bytes, validate.MAX_JPEG_BYTES)
            # Validate actual signed PCM and the reduced synthetic sine level.
            with output.open("rb") as stream:
                first = info.frames[0]
                stream.seek(first.offset + 8 + first.jpeg_size)
                pcm = stream.read(first.pcm_size)
            samples = struct.unpack("<" + "h" * (len(pcm) // 2), pcm)
            self.assertGreater(max(abs(sample) for sample in samples), 10)
            self.assertLess(max(abs(sample) for sample in samples), 1000)

    def make_source(self, path: Path, audio: bool):
        args = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-filter_threads", "1", "-f", "lavfi", "-i",
                "testsrc2=size=320x180:rate=15:duration=1"]
        if audio:
            args += ["-f", "lavfi", "-i", "sine=frequency=600:sample_rate=44100:duration=1"]
        args += ["-c:v", "ffv1", "-threads", "1"]
        if audio:
            args += ["-c:a", "pcm_s16le"]
        args += [str(path)]
        result = subprocess.run(args, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_actual_source_conversion_with_audio_and_safe_paths(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "owned video ; $(touch SHOULD_NOT_EXIST).mkv"
            output = Path(directory) / "output ; echo unsafe.amv"
            self.make_source(source, True)
            info = convert.convert_video(source, output)
            self.assertEqual(info.header.frame_count, 15)
            self.assertEqual(info.header.width, 480)
            self.assertFalse((Path(directory) / "SHOULD_NOT_EXIST").exists())
            self.assertEqual(validate.validate_amv(output), info)

    def test_actual_source_without_audio_gets_silence(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "silent.mkv"
            output = Path(directory) / "silent.amv"
            self.make_source(source, False)
            info = convert.convert_video(source, output)
            self.assertEqual(info.header.frame_count, 15)
            with output.open("rb") as stream:
                for frame in info.frames:
                    stream.seek(frame.offset + 8 + frame.jpeg_size)
                    self.assertEqual(stream.read(frame.pcm_size), bytes(frame.pcm_size))

    def test_missing_source_does_not_write_output(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "out.amv"
            with self.assertRaises(convert.ConversionError):
                convert.convert_video(Path(directory) / "missing.mkv", output)
            self.assertFalse(output.exists())

    def test_same_input_output_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "source.mkv"
            source.write_bytes(b"keep original")
            with self.assertRaises(convert.ConversionError):
                convert.convert_video(source, source)
            self.assertEqual(source.read_bytes(), b"keep original")

    def test_quality_outside_bounds_rejected(self):
        for quality in (0, 1, 32):
            with self.subTest(quality=quality), self.assertRaises(convert.ConversionError):
                convert.generate_test("never-created.amv", quality=quality)

    def test_failed_container_write_preserves_existing_output(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            output = directory / "existing.amv"
            output.write_bytes(b"original")
            jpeg = directory / "000001.jpg"
            jpeg.write_bytes(bytes(validate.MAX_JPEG_BYTES + 1))
            with self.assertRaises(convert.ConversionError):
                convert._write_container([jpeg], None, output)
            self.assertEqual(output.read_bytes(), b"original")
            self.assertEqual(list(directory.glob("*.tmp")), [])

    def test_converter_cli_requires_input_or_test(self):
        result = subprocess.run([sys.executable, str(ROOT / "tools" / "amv_convert.py")],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
