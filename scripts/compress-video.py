#!/usr/bin/env python3
"""Re-encode a video to MP4 (H.264 High, yuv420p, faststart) under a size budget.

Uses single-pass CRF when the source is already under `--max-mb` (automatically
falling back to 2-pass VBR if CRF overshoots the budget), or 2-pass `libx264`
directly to maximize quality within the decimal-MB target.

Usage:
    ./scripts/compress-video.py [options] <input> [output]
    ./scripts/compress-video.py -s 10 -p slow demo.mkv
"""

import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path


# -----------------------------------------------------------------------------
# config & constants
# -----------------------------------------------------------------------------

# Decimal megabyte (1,000,000 bytes) matching Discord/GitHub upload limits.
BYTES_PER_MB = 1_000_000

# Reserve 6% for MP4 muxing overhead and 2-pass VBR variance.
BITRATE_HEADROOM = 0.94

# Floor below which H.264 video becomes unwatchable.
MIN_VIDEO_KBPS = 50

# Default CLI targets.
DEFAULT_MAX_MB = 20.0
DEFAULT_PRESET = "slower"
DEFAULT_AUDIO_KBPS = 96
DEFAULT_CRF = 23

# Valid `libx264` speed/compression presets accepted by `--preset`.
X264_PRESETS: tuple[str, ...] = (
    "ultrafast",
    "superfast",
    "veryfast",
    "faster",
    "fast",
    "medium",
    "slow",
    "slower",
    "veryslow",
    "placebo",
)

# Parses Matroska/WebM `HH:MM:SS.ffffff` tag durations when container duration is N/A.
TAG_DURATION_RE = re.compile(r"^(\d+):(\d{2}):(\d{2}(?:\.\d+)?)$")


class ScriptError(Exception):
    """Expected CLI, probe, or encoding error mapped to a clean exit code."""

    def __init__(self, msg: str, code: int = 1) -> None:
        super().__init__(msg)
        self.code = code


@dataclass(frozen=True, slots=True)
class EncodeConfig:
    """Validated CLI options and resolved input/output paths."""

    input_path: Path
    output_path: Path
    max_mb: float
    max_bytes: int
    preset: str
    audio_kbps: int
    crf: int


@dataclass(frozen=True, slots=True)
class MediaInfo:
    """Video/audio metadata extracted from a single `ffprobe` JSON pass."""

    duration_s: float
    width: int
    height: int
    has_audio: bool
    size_bytes: int


# -----------------------------------------------------------------------------
# media probing
# -----------------------------------------------------------------------------


def _parse_positive_float(raw: object) -> float | None:
    """Parse a positive finite float from an `ffprobe` scalar or return None."""
    if not isinstance(raw, (int, float, str)):
        return None
    try:
        val = float(raw)
    except ValueError:
        return None
    return val if math.isfinite(val) and val > 0.0 else None


def _parse_tag_duration(tags: object) -> float | None:
    """Parse Matroska/WebM `DURATION` tags (`HH:MM:SS.nnn`) into seconds."""
    if not isinstance(tags, dict):
        return None
    for key, val in tags.items():
        if str(key).upper() != "DURATION" or not isinstance(val, str):
            continue
        match = TAG_DURATION_RE.match(val.strip())
        if not match:
            continue
        hours, mins, secs = int(match.group(1)), int(match.group(2)), float(match.group(3))
        total = hours * 3600.0 + mins * 60.0 + secs
        if math.isfinite(total) and total > 0.0:
            return total
    return None


def _extract_duration(fmt: dict[str, object], vstream: dict[str, object]) -> float:
    """Resolve media duration from format metadata, stream metadata, or stream tags."""
    candidates = (
        _parse_positive_float(fmt.get("duration")),
        _parse_positive_float(vstream.get("duration")),
        _parse_tag_duration(vstream.get("tags")),
        _parse_tag_duration(fmt.get("tags")),
    )
    for val in candidates:
        if val is not None:
            return val
    raise ScriptError("could not determine positive duration from ffprobe metadata")


def _probe_media(path: Path) -> MediaInfo:
    """Inspect input streams and duration with one `ffprobe -of json` invocation."""
    cmd = [
        "ffprobe",
        "-v", "error",
        "-print_format", "json",
        "-show_format",
        "-show_streams",
        str(path),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if res.returncode != 0:
        detail = res.stderr.strip() or f"exit status {res.returncode}"
        raise ScriptError(f"ffprobe failed for {path}: {detail}")

    try:
        data = json.loads(res.stdout)
    except json.JSONDecodeError as exc:
        raise ScriptError(f"ffprobe returned invalid JSON for {path}: {exc}") from exc

    if not isinstance(data, dict):
        raise ScriptError(f"unexpected ffprobe output structure for {path}")

    streams = data.get("streams")
    fmt = data.get("format")
    if not isinstance(streams, list) or not isinstance(fmt, dict):
        raise ScriptError(f"unexpected ffprobe output structure for {path}")

    vstream: dict[str, object] | None = None
    has_audio = False
    for stream in streams:
        if not isinstance(stream, dict):
            continue
        ctype = stream.get("codec_type")
        disp = stream.get("disposition")
        is_pic = isinstance(disp, dict) and disp.get("attached_pic") == 1
        if ctype == "video" and not is_pic and vstream is None:
            vstream = stream
        elif ctype == "audio":
            has_audio = True

    if vstream is None:
        raise ScriptError(f"no video stream found in {path}")

    width = vstream.get("width")
    height = vstream.get("height")
    if not isinstance(width, int) or not isinstance(height, int) or width <= 0 or height <= 0:
        raise ScriptError(f"could not determine valid video dimensions for {path}")

    size_bytes = path.stat().st_size
    if size_bytes <= 0:
        raise ScriptError(f"input file is empty: {path}")

    return MediaInfo(
        duration_s=_extract_duration(fmt, vstream),
        width=width,
        height=height,
        has_audio=has_audio,
        size_bytes=size_bytes,
    )


# -----------------------------------------------------------------------------
# encoding
# -----------------------------------------------------------------------------


def _compute_video_kbps(cfg: EncodeConfig, media: MediaInfo) -> int:
    """Compute target video bitrate (kbps) leaving headroom for muxing and audio."""
    eff_audio_kbps = cfg.audio_kbps if media.has_audio else 0
    total_kbps = (cfg.max_mb * BYTES_PER_MB * BITRATE_HEADROOM * 8.0) / (
        media.duration_s * 1000.0
    )
    video_kbps = int(total_kbps - eff_audio_kbps)
    if video_kbps < MIN_VIDEO_KBPS:
        raise ScriptError(
            f"computed video bitrate ({video_kbps}k) is too low for "
            f"{cfg.max_mb:g} MB over {media.duration_s:.2f}s"
        )
    return video_kbps


def _common_video_args(cfg: EncodeConfig, media: MediaInfo) -> list[str]:
    """Build shared H.264 High / yuv420p flags, clamping odd dimensions to even."""
    args = [
        "-map", "0:v:0",
        "-c:v", "libx264",
        "-profile:v", "high",
        "-preset", cfg.preset,
        "-pix_fmt", "yuv420p",
    ]
    if media.width % 2 != 0 or media.height % 2 != 0:
        args.extend(["-vf", "crop=trunc(iw/2)*2:trunc(ih/2)*2:0:0"])
    return args


def _audio_args(cfg: EncodeConfig, media: MediaInfo) -> list[str]:
    """Build audio mapping and AAC flags, or strip audio when none is present."""
    if not media.has_audio:
        return ["-an"]
    return ["-map", "0:a:0", "-c:a", "aac", "-b:a", f"{cfg.audio_kbps}k"]


def _run_ffmpeg(args: list[str], step: str) -> None:
    """Run one `ffmpeg` pass streaming progress stats to the terminal."""
    cmd = ["ffmpeg", "-y", "-hide_banner", "-loglevel", "warning", "-stats", *args]
    res = subprocess.run(cmd, check=False)
    if res.returncode != 0:
        raise ScriptError(f"ffmpeg failed during {step} (exit status {res.returncode})")


def _encode_crf(cfg: EncodeConfig, media: MediaInfo, tmp_out: Path) -> None:
    """Re-encode in one CRF pass for inputs already below `--max-mb`."""
    args = [
        "-i", str(cfg.input_path),
        *_common_video_args(cfg, media),
        "-crf", str(cfg.crf),
        *_audio_args(cfg, media),
        "-movflags", "+faststart",
        str(tmp_out),
    ]
    _run_ffmpeg(args, f"CRF {cfg.crf} encode")


def _encode_two_pass(
    cfg: EncodeConfig,
    media: MediaInfo,
    video_kbps: int,
    passlog: Path,
    tmp_out: Path,
) -> None:
    """Encode with 2-pass `libx264` VBR to hit the target bitrate budget."""
    base_video = _common_video_args(cfg, media)
    bitrate_args = ["-b:v", f"{video_kbps}k"]

    pass1 = [
        "-i", str(cfg.input_path),
        *base_video,
        *bitrate_args,
        "-pass", "1",
        "-passlogfile", str(passlog),
        "-an",
        "-f", "null",
        os.devnull,
    ]
    _run_ffmpeg(pass1, "2-pass analysis (pass 1)")

    pass2 = [
        "-i", str(cfg.input_path),
        *base_video,
        *bitrate_args,
        "-pass", "2",
        "-passlogfile", str(passlog),
        *_audio_args(cfg, media),
        "-movflags", "+faststart",
        str(tmp_out),
    ]
    _run_ffmpeg(pass2, "2-pass encode (pass 2)")


def _encode(cfg: EncodeConfig, media: MediaInfo) -> int:
    """Run the encode into a sibling temp directory and atomically move into place."""
    video_kbps = _compute_video_kbps(cfg, media)
    eff_audio = cfg.audio_kbps if media.has_audio else 0

    if media.width % 2 != 0 or media.height % 2 != 0:
        even_w = (media.width // 2) * 2
        even_h = (media.height // 2) * 2
        print(
            f"Note: cropping odd dimensions {media.width}x{media.height} -> "
            f"{even_w}x{even_h} for yuv420p"
        )

    cfg.output_path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(
        prefix=".compress-video-", dir=cfg.output_path.parent
    ) as tmp_str:
        tmp_dir = Path(tmp_str)
        tmp_out = tmp_dir / "out.mp4"
        passlog = tmp_dir / "ffmpeg2pass"

        need_two_pass = media.size_bytes > cfg.max_bytes
        if not need_two_pass:
            print(
                f"Input is already under {cfg.max_mb:g} MB; "
                f"re-encoding with CRF {cfg.crf} (preset={cfg.preset})..."
            )
            _encode_crf(cfg, media, tmp_out)
            crf_bytes = tmp_out.stat().st_size
            if crf_bytes > cfg.max_bytes:
                print(
                    f"CRF {cfg.crf} output ({crf_bytes / BYTES_PER_MB:.2f} MB) exceeded "
                    f"{cfg.max_mb:g} MB; falling back to 2-pass..."
                )
                need_two_pass = True

        if need_two_pass:
            print(
                f"Encoding 2-pass H.264: target <= {cfg.max_mb:g} MB, "
                f"video={video_kbps}k, audio={eff_audio}k, preset={cfg.preset}"
            )
            _encode_two_pass(cfg, media, video_kbps, passlog, tmp_out)

        out_bytes = tmp_out.stat().st_size
        os.replace(tmp_out, cfg.output_path)
        return out_bytes


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _build_parser() -> argparse.ArgumentParser:
    """Construct the CLI argument parser."""
    parser = argparse.ArgumentParser(
        description=(
            "Re-encode a video to MP4 (H.264 High, yuv420p, faststart) under a "
            "target size in decimal MB using 2-pass libx264."
        ),
    )
    parser.add_argument(
        "-s",
        "--max-mb",
        type=float,
        default=DEFAULT_MAX_MB,
        help=f"Target max size in decimal MB (default: {DEFAULT_MAX_MB:g})",
    )
    parser.add_argument(
        "-p",
        "--preset",
        choices=X264_PRESETS,
        default=DEFAULT_PRESET,
        help=f"x264 preset (default: {DEFAULT_PRESET})",
    )
    parser.add_argument(
        "-a",
        "--audio-kbps",
        type=int,
        default=DEFAULT_AUDIO_KBPS,
        help=f"AAC audio bitrate if input has audio (default: {DEFAULT_AUDIO_KBPS})",
    )
    parser.add_argument(
        "--crf",
        type=int,
        default=DEFAULT_CRF,
        help=f"CRF for inputs already under --max-mb (default: {DEFAULT_CRF})",
    )
    parser.add_argument("input", type=Path, help="Input video file")
    parser.add_argument(
        "output",
        type=Path,
        nargs="?",
        help="Output MP4 path (default: <stem>-compressed.mp4)",
    )
    return parser


def _parse_config(argv: list[str] | None = None) -> EncodeConfig:
    """Parse and validate CLI arguments and external tool availability."""
    args = _build_parser().parse_args(argv)

    if not math.isfinite(args.max_mb) or args.max_mb <= 0.0:
        raise ScriptError("--max-mb must be a positive finite number", code=2)
    if args.audio_kbps <= 0:
        raise ScriptError("--audio-kbps must be a positive integer", code=2)
    if not 0 <= args.crf <= 51:
        raise ScriptError("--crf must be between 0 and 51", code=2)

    for tool in ("ffmpeg", "ffprobe"):
        if shutil.which(tool) is None:
            raise ScriptError(f"{tool} not found in PATH")

    input_path: Path = args.input
    if not input_path.is_file():
        raise ScriptError(f"input file not found: {input_path}")

    output_path: Path = (
        args.output
        if args.output is not None
        else input_path.with_name(f"{input_path.stem}-compressed.mp4")
    )
    if output_path.is_dir():
        raise ScriptError(f"output path is a directory: {output_path}", code=2)
    if input_path.resolve() == output_path.resolve():
        raise ScriptError("output path must differ from input path", code=2)

    return EncodeConfig(
        input_path=input_path,
        output_path=output_path,
        max_mb=args.max_mb,
        max_bytes=int(round(args.max_mb * BYTES_PER_MB)),
        preset=args.preset,
        audio_kbps=args.audio_kbps,
        crf=args.crf,
    )


def main() -> int:
    """CLI entry point returning explicit exit codes."""
    try:
        cfg = _parse_config()
        media = _probe_media(cfg.input_path)
        out_bytes = _encode(cfg, media)
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        return 130
    except ScriptError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return exc.code

    out_mb = out_bytes / BYTES_PER_MB
    out_mib = out_bytes / 1_048_576
    in_mb = media.size_bytes / BYTES_PER_MB
    pct = (out_bytes * 100.0) / media.size_bytes
    print(
        f"Wrote {cfg.output_path} "
        f"({out_mb:.2f} MB / {out_mib:.2f} MiB, {pct:.1f}% of original {in_mb:.2f} MB)"
    )
    if out_bytes > cfg.max_bytes:
        print(
            f"warning: output ({out_mb:.2f} MB) slightly exceeded target {cfg.max_mb:g} MB",
            file=sys.stderr,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
