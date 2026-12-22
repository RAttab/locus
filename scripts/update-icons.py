#!/usr/bin/env python3
"""Fetch upstream icon packs and bake Locus's embedded UI icon atlas.

Usage:
    python3 scripts/update-icons.py stamps                  # List <source>.<sha256> stamp stems
    python3 scripts/update-icons.py fetch [--source NAME]   # Ensure pinned upstream packs are cached
    python3 scripts/update-icons.py build                   # Fetch if needed, rasterize, pack, emit C
"""

import argparse
import concurrent.futures
import hashlib
import math
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import tomllib
import urllib.request
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path
from typing import NoReturn


# -----------------------------------------------------------------------------
# config & types
# -----------------------------------------------------------------------------

# Repository root and default icon manifest/source directories.
ROOT = Path(__file__).resolve().parent.parent
MANIFEST_PATH = ROOT / "res/icons/manifest.toml"
UPSTREAM_DIR = ROOT / "res/icons/upstream"
CUSTOM_DIR = ROOT / "res/icons/custom"

# Default SVG XML namespace registered so ElementTree preserves unprefixed tags.
SVG_NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG_NS)

# Variant indices mirroring enum icon_style in src/engine/icons_db.h.
STYLE_OUTLINE = 0
STYLE_FILLED = 1
# Maximum atlas width/height in pixels (matches image_dim_max in src/utils/image.h).
ATLAS_DIM_MAX = 32768
# Enum suffixes reserved by icon_nil / icon_len in generated icons_db.h.
RESERVED_ICON_NAMES = frozenset({"nil", "len"})
# SVG stroke/fill attribute values left untouched by normalize_svg() recoloring.
NON_PAINT_VALUES = frozenset({"", "none", "transparent"})

# Manifest validation patterns used by _parse_sources() and _parse_icon().
SOURCE_NAME_RE = re.compile(r"^[a-z][a-z0-9_-]*$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
ICON_NAME_RE = re.compile(r"^[a-z][a-z0-9_]*$")


@dataclass(frozen=True, slots=True)
class SourceSpec:
    name: str
    version: str
    url: str
    sha256: str
    strip: int
    root: str


@dataclass(frozen=True, slots=True)
class IconSpec:
    name: str
    src: str
    filled: str | bool | None  # None -> auto-pair; False -> disable; str -> explicit path
    color: bool
    stroke_width: float | None


@dataclass(frozen=True, slots=True)
class AtlasSpec:
    buckets: tuple[int, ...]
    padding: int
    stroke_width: float
    filled_stroke_width: float
    output: Path
    header: Path
    source: Path
    preview: Path


@dataclass(frozen=True, slots=True)
class TileKey:
    icon_idx: int
    style: int
    bucket_idx: int


@dataclass(frozen=True, slots=True)
class RasterTask:
    key: TileKey
    icon: IconSpec
    src_path: Path
    px: int
    stroke_width: float


# -----------------------------------------------------------------------------
# helpers & manifest loading
# -----------------------------------------------------------------------------


def die(msg: str, code: int = 1) -> NoReturn:
    """Print `msg` to stderr and exit immediately with `code`."""
    print(f"error: {msg}", file=sys.stderr)
    raise SystemExit(code)


def _atomic_write_text(dst: Path, text: str) -> None:
    """Write UTF-8 `text` to `dst` atomically via a sibling temp file and os.replace()."""
    tmp = dst.with_name(f".{dst.name}.tmp")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, dst)


def require_tool(name: str) -> str:
    """Locate required external executable `name` on PATH or abort via die()."""
    path = shutil.which(name)
    if not path:
        die(f"required tool '{name}' not found in PATH")
    return path


def _validate_stroke_width(val: float, label: str) -> float:
    """Ensure a manifest SVG stroke_width value is positive and finite."""
    if not math.isfinite(val) or val <= 0.0:
        die(f"{label} must be a positive finite number (got {val})")
    return val


def _parse_atlas(raw: dict[str, object]) -> AtlasSpec:
    """Validate and parse the [atlas] manifest table into an immutable AtlasSpec."""
    raw_buckets = raw.get("buckets", [16, 24, 32, 48, 64])
    if not isinstance(raw_buckets, list):
        die("atlas.buckets must be a list of integers")
    buckets = tuple(int(b) for b in raw_buckets)
    if not buckets or list(buckets) != sorted(set(buckets)) or buckets[0] <= 0 or buckets[-1] > 65535:
        die("atlas.buckets must be strictly ascending integers in 1..65535")

    padding = int(raw.get("padding", 2))
    if padding < 1:
        die(f"atlas.padding must be >= 1 to preserve transparent gutters (got {padding})")

    stroke_width = _validate_stroke_width(float(raw.get("stroke_width", 1.5)), "atlas.stroke_width")
    filled_stroke_width = _validate_stroke_width(
        float(raw.get("filled_stroke_width", 2.0)), "atlas.filled_stroke_width"
    )
    return AtlasSpec(
        buckets=buckets,
        padding=padding,
        stroke_width=stroke_width,
        filled_stroke_width=filled_stroke_width,
        output=ROOT / str(raw.get("output", "res/icons/atlas.webp")),
        header=ROOT / str(raw.get("header", "src/engine/icons_db.h")),
        source=ROOT / str(raw.get("source", "src/engine/icons_db.c")),
        preview=ROOT / str(raw.get("preview", "build/icons/preview.png")),
    )


def _parse_sources(raw_sources: dict[str, object]) -> dict[str, SourceSpec]:
    """Validate and parse pinned upstream [sources.*] archive definitions."""
    sources: dict[str, SourceSpec] = {}
    for name, raw in raw_sources.items():
        if not SOURCE_NAME_RE.match(name):
            die(f"invalid source name '{name}': must match [a-z][a-z0-9_-]*")
        if not isinstance(raw, dict):
            die(f"sources.{name} must be a table")
        sha256 = str(raw.get("sha256", "")).lower()
        if not SHA256_RE.match(sha256):
            die(f"source '{name}' sha256 must be a 64-char hex digest")
        strip = int(raw.get("strip", 0))
        if strip < 0:
            die(f"source '{name}' strip must be >= 0 (got {strip})")
        sources[name] = SourceSpec(
            name=name,
            version=str(raw["version"]),
            url=str(raw["url"]),
            sha256=sha256,
            strip=strip,
            root=str(raw.get("root", "")),
        )
    return sources


def _parse_icon(name: str, raw: object) -> IconSpec:
    """Validate and parse a single [icons] entry (string shorthand or table)."""
    if not ICON_NAME_RE.match(name) or name in RESERVED_ICON_NAMES:
        die(f"invalid icon name '{name}': must match snake_case and not be reserved (nil/len)")
    if isinstance(raw, str):
        return IconSpec(name=name, src=raw, filled=None, color=False, stroke_width=None)
    if not isinstance(raw, dict):
        die(f"invalid icon entry for '{name}'")

    sw_raw = raw.get("stroke_width")
    sw = _validate_stroke_width(float(sw_raw), f"icons.{name}.stroke_width") if sw_raw is not None else None
    filled = raw.get("filled")
    if filled is not None and not isinstance(filled, (str, bool)):
        die(f"invalid 'filled' value for '{name}'")
    return IconSpec(
        name=name,
        src=str(raw["src"]),
        filled=filled,
        color=bool(raw.get("color", False)),
        stroke_width=sw,
    )


def load_manifest(path: Path) -> tuple[AtlasSpec, dict[str, SourceSpec], list[IconSpec]]:
    """Load and validate res/icons/manifest.toml into (atlas, sources, icons)."""
    if not path.is_file():
        die(f"manifest not found: {path}")

    with path.open("rb") as f:
        data = tomllib.load(f)

    atlas = _parse_atlas(data.get("atlas", {}))
    sources = _parse_sources(data.get("sources", {}))
    icons = [_parse_icon(name, raw) for name, raw in data.get("icons", {}).items()]
    if not icons:
        die("manifest defines no icons")
    return atlas, sources, icons


# -----------------------------------------------------------------------------
# upstream fetch & path resolution
# -----------------------------------------------------------------------------


def stamp_path(spec: SourceSpec) -> Path:
    """Return the upstream fetch stamp path '<source>.<sha256>.stamp' for Make deps."""
    return UPSTREAM_DIR / f"{spec.name}.{spec.sha256}.stamp"


def sha256_file(path: Path) -> str:
    """Stream `path` in 1 MiB chunks and return its hex SHA-256 digest."""
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def safe_extract_tar(tar_path: Path, dst_dir: Path, strip: int) -> None:
    """Extract regular files from `tar_path` with `strip` leading components, rejecting path traversal."""
    dst_resolved = dst_dir.resolve()
    with tarfile.open(tar_path, "r:*") as tf:
        for member in tf.getmembers():
            if not member.isfile():
                continue
            raw_path = Path(member.name)
            if raw_path.is_absolute() or ".." in raw_path.parts:
                die(f"unsafe path in tarball: {member.name}")
            if len(raw_path.parts) <= strip:
                continue
            rel = Path(*raw_path.parts[strip:])
            out_path = (dst_resolved / rel).resolve()
            if not out_path.is_relative_to(dst_resolved):
                die(f"path escapes destination: {member.name}")
            out_path.parent.mkdir(parents=True, exist_ok=True)
            src_f = tf.extractfile(member)
            if src_f is None:
                continue
            with src_f, out_path.open("wb") as out_f:
                shutil.copyfileobj(src_f, out_f)


def fetch_source(spec: SourceSpec, force: bool = False) -> None:
    """Download, SHA-256 verify, and atomically extract a pinned upstream icon pack."""
    dst_dir = UPSTREAM_DIR / spec.name
    stamp = stamp_path(spec)
    if not force and stamp.is_file() and dst_dir.is_dir():
        return

    UPSTREAM_DIR.mkdir(parents=True, exist_ok=True)
    print(f"[icons] fetching {spec.name} {spec.version} from {spec.url}")

    # Stage inside UPSTREAM_DIR so final os.replace() stays atomic on one filesystem.
    with tempfile.TemporaryDirectory(prefix=f".tmp-{spec.name}-", dir=UPSTREAM_DIR) as tmp:
        tmp_path = Path(tmp)
        archive = tmp_path / "archive.tgz"
        req = urllib.request.Request(spec.url, headers={"User-Agent": "locus-icons/1.0"})
        with urllib.request.urlopen(req, timeout=60) as resp, archive.open("wb") as out:
            shutil.copyfileobj(resp, out)

        digest = sha256_file(archive)
        if digest != spec.sha256:
            die(
                f"sha256 mismatch for {spec.name} {spec.version}: "
                f"expected {spec.sha256}, got {digest}"
            )

        stage_dir = tmp_path / "stage"
        stage_dir.mkdir()
        safe_extract_tar(archive, stage_dir, spec.strip)

        for old_stamp in UPSTREAM_DIR.glob(f"{spec.name}.*.stamp"):
            old_stamp.unlink()

        backup_dir = tmp_path / "old"
        if dst_dir.exists():
            os.replace(dst_dir, backup_dir)
        os.replace(stage_dir, dst_dir)
        _atomic_write_text(stamp, f"{spec.version} strip={spec.strip}\n")


def resolve_ref(
    ref: str, icon_name: str, sources: dict[str, SourceSpec], required: bool = True
) -> Path | None:
    """Resolve '<source>:<path>' or 'custom:<path>' to a confined file path under its root."""
    if ":" not in ref:
        die(f"icon '{icon_name}' ref '{ref}' must be '<source>:<path>' or 'custom:<path>'")
    source_name, rel = ref.split(":", 1)

    if source_name == "custom":
        base = CUSTOM_DIR.resolve()
        p = (base / rel).resolve()
    else:
        if source_name not in sources:
            die(f"icon '{icon_name}' references unknown source '{source_name}'")
        spec = sources[source_name]
        base = UPSTREAM_DIR / source_name
        if spec.root:
            base = base / spec.root
        base = base.resolve()
        cand = base / rel
        if cand.suffix == "":
            cand = cand.with_suffix(".svg")
        p = cand.resolve()

    if not p.is_relative_to(base):
        die(f"icon '{icon_name}' path escapes '{source_name}' root: {ref}")
    if not p.is_file():
        if required:
            die(f"icon '{icon_name}' not found: {p}")
        return None
    return p


def resolve_icon_paths(icon: IconSpec, sources: dict[str, SourceSpec]) -> tuple[Path, Path | None]:
    """Resolve an icon's outline path and explicit or auto-paired filled variant path."""
    outline_path = resolve_ref(icon.src, icon.name, sources, required=True)
    assert outline_path is not None

    filled_path: Path | None = None
    if isinstance(icon.filled, str):
        filled_path = resolve_ref(icon.filled, icon.name, sources, required=True)
    elif icon.filled is None:
        source_name, rel = icon.src.split(":", 1)
        if source_name != "custom" and rel.startswith("outline/"):
            candidate = f"{source_name}:filled/{rel.removeprefix('outline/')}"
            filled_path = resolve_ref(candidate, icon.name, sources, required=False)

    return outline_path, filled_path


def _ensure_sources(icons: list[IconSpec], sources: dict[str, SourceSpec]) -> None:
    """Fetch any upstream icon packs referenced by `icons` that are not yet cached."""
    needed: set[str] = set()
    for icon in icons:
        for ref in (icon.src, icon.filled if isinstance(icon.filled, str) else None):
            if ref and ":" in ref:
                sname = ref.split(":", 1)[0]
                if sname != "custom":
                    needed.add(sname)

    for sname in sorted(needed):
        if sname not in sources:
            die(f"manifest references unknown source '{sname}'")
        fetch_source(sources[sname], force=False)


# -----------------------------------------------------------------------------
# svg normalization & rasterization
# -----------------------------------------------------------------------------


def _is_recolorable(val: str | None) -> bool:
    """Return True if an SVG stroke/fill paint value should be rewritten to pure white."""
    if val is None:
        return False
    low = val.strip().lower()
    return low not in NON_PAINT_VALUES and not low.startswith("url(")


def _parse_style(style: str) -> dict[str, str]:
    """Parse an inline SVG CSS 'style' attribute into lowercase property->value pairs."""
    props: dict[str, str] = {}
    for item in style.split(";"):
        if ":" not in item:
            continue
        k, v = item.split(":", 1)
        if key := k.strip().lower():
            props[key] = v.strip()
    return props


def _rewrite_style(style: str, sw_str: str) -> str:
    """Rewrite inline SVG CSS stroke/fill to #ffffff and stroke-width to `sw_str`."""
    parts: list[str] = []
    for item in style.split(";"):
        if ":" not in item:
            continue
        k, v = item.split(":", 1)
        kl = k.strip().lower()
        if kl in ("stroke", "fill") and _is_recolorable(v):
            parts.append(f"{k.strip()}:#ffffff")
        elif kl == "stroke-width":
            parts.append(f"{k.strip()}:{sw_str}")
        else:
            parts.append(item)
    return ";".join(parts)


def normalize_svg(svg_bytes: bytes, stroke_width: float) -> bytes:
    """Recolor a monochrome SVG to pure white (#ffffff) and normalize stroke widths for tinting."""
    root = ET.fromstring(svg_bytes)
    sw_str = f"{stroke_width:g}"

    root_style = _parse_style(root.attrib.get("style", ""))
    if "fill" not in root.attrib and "fill" not in root_style:
        # SVG defaults unspecified fill to black; force white so mono icons tint cleanly.
        root.attrib["fill"] = "#ffffff"

    has_root_stroke = _is_recolorable(root.attrib.get("stroke")) or _is_recolorable(
        root_style.get("stroke")
    )

    for elem in root.iter():
        for attr in ("stroke", "fill"):
            if _is_recolorable(elem.attrib.get(attr)):
                elem.attrib[attr] = "#ffffff"
        if "stroke-width" in elem.attrib:
            elem.attrib["stroke-width"] = sw_str
        if "style" in elem.attrib:
            elem.attrib["style"] = _rewrite_style(elem.attrib["style"], sw_str)

    if has_root_stroke:
        root.attrib["stroke-width"] = sw_str

    return ET.tostring(root, encoding="utf-8", xml_declaration=True)


def _run_tool(cmd: list[str], label: str, data: bytes | None = None) -> bytes:
    """Run an external CLI tool with optional stdin bytes and return stdout or die()."""
    res = subprocess.run(cmd, input=data, capture_output=True, check=False)
    if res.returncode != 0:
        err = res.stderr.decode("utf-8", errors="replace").strip()
        die(f"{label} failed ({cmd[0]} exit {res.returncode}): {err}")
    return res.stdout


def rasterize_one(task: RasterTask, rsvg_bin: str, magick_bin: str) -> bytes:
    """Rasterize one SVG or bitmap icon task into tightly packed `px`x`px` RGBA8 bytes."""
    px = task.px
    magick_tail = [
        "-background", "none",
        "-gravity", "center",
        "-extent", f"{px}x{px}",
        "-alpha", "on",
        "-depth", "8",
        "rgba:-",
    ]

    if task.src_path.suffix.lower() == ".svg":
        svg_bytes = task.src_path.read_bytes()
        if not task.icon.color:
            svg_bytes = normalize_svg(svg_bytes, task.stroke_width)
        png_bytes = _run_tool(
            [rsvg_bin, "-w", str(px), "-h", str(px), "--keep-aspect-ratio", "-f", "png"],
            f"rasterize '{task.icon.name}' @ {px}px",
            data=svg_bytes,
        )
        raw = _run_tool(
            [magick_bin, "png:-", *magick_tail],
            f"convert '{task.icon.name}' @ {px}px",
            data=png_bytes,
        )
    else:
        # Premultiply alpha via linear RGB around Lanczos resize to avoid dark fringe bleed.
        cmd = [
            magick_bin, f"{task.src_path}[0]",
            "-alpha", "on",
            "-colorspace", "RGB",
            "-filter", "Lanczos",
            "-resize", f"{px}x{px}",
            "-colorspace", "sRGB",
        ]
        if not task.icon.color:
            cmd += ["-channel", "RGB", "-evaluate", "set", "100%", "+channel"]
        raw = _run_tool(cmd + magick_tail, f"resize '{task.icon.name}' @ {px}px")

    expected_len = px * px * 4
    if len(raw) != expected_len:
        die(
            f"rasterized '{task.icon.name}' @ {px}px produced "
            f"{len(raw)} bytes (expected {expected_len})"
        )
    return raw


def _rasterize_tiles(
    atlas: AtlasSpec,
    icons: list[IconSpec],
    resolved: list[tuple[Path, Path | None]],
    rsvg_bin: str,
    magick_bin: str,
) -> tuple[list[bool], list[RasterTask], dict[TileKey, bytes]]:
    """Expand icons across styles and size buckets and rasterize all tiles in parallel."""
    tasks: list[RasterTask] = []
    has_filled: list[bool] = []

    for idx, (outline_path, filled_path) in enumerate(resolved):
        icon = icons[idx]
        synth_filled = (
            filled_path is None
            and icon.filled is not False
            and not icon.color
            and outline_path.suffix.lower() == ".svg"
        )
        has_filled.append(filled_path is not None or synth_filled)
        outline_sw = icon.stroke_width if icon.stroke_width is not None else atlas.stroke_width

        for b_idx, px in enumerate(atlas.buckets):
            tasks.append(RasterTask(TileKey(idx, STYLE_OUTLINE, b_idx), icon, outline_path, px, outline_sw))
            if filled_path is not None:
                tasks.append(RasterTask(TileKey(idx, STYLE_FILLED, b_idx), icon, filled_path, px, outline_sw))
            elif synth_filled:
                tasks.append(
                    RasterTask(TileKey(idx, STYLE_FILLED, b_idx), icon, outline_path, px, atlas.filled_stroke_width)
                )

    rasters: dict[TileKey, bytes] = {}
    with concurrent.futures.ThreadPoolExecutor() as pool:
        futs = {pool.submit(rasterize_one, t, rsvg_bin, magick_bin): t.key for t in tasks}
        for fut in concurrent.futures.as_completed(futs):
            rasters[futs[fut]] = fut.result()

    return has_filled, tasks, rasters


# -----------------------------------------------------------------------------
# atlas packing & preview
# -----------------------------------------------------------------------------


def pack_atlas(
    tasks: list[RasterTask],
    pad: int,
) -> tuple[int, int, dict[TileKey, tuple[int, int]]]:
    """Shelf-pack tiles descending by size into a power-of-two width atlas with `pad` gutters."""
    ordered = sorted(tasks, key=lambda t: (-t.px, t.key.icon_idx, t.key.style))
    max_tile_w = max(t.px for t in ordered) + 2 * pad
    if max_tile_w > ATLAS_DIM_MAX:
        die(f"single icon tile width {max_tile_w} exceeds max atlas dim {ATLAS_DIM_MAX}")

    total_area = sum((t.px + pad) * (t.px + pad) for t in ordered)
    # Pick a power-of-two width leaving ~15% shelf-packing slack for roughly square proportions.
    target_w = 256
    while target_w < max_tile_w and target_w < ATLAS_DIM_MAX:
        target_w *= 2
    while target_w * target_w < total_area * 1.15 and target_w < 2048:
        target_w *= 2
    if max_tile_w > target_w:
        die(f"tile width {max_tile_w} exceeds packed atlas width {target_w}")

    coords: dict[TileKey, tuple[int, int]] = {}
    x = pad
    y = pad
    shelf_h = 0
    for t in ordered:
        if x + t.px + pad > target_w:
            x = pad
            y += shelf_h + pad
            shelf_h = 0
        coords[t.key] = (x, y)
        x += t.px + pad
        shelf_h = max(shelf_h, t.px)

    atlas_h = ((y + shelf_h + pad + 15) // 16) * 16
    if atlas_h > ATLAS_DIM_MAX:
        die(f"packed atlas height {atlas_h} exceeds max atlas dim {ATLAS_DIM_MAX}")
    return target_w, atlas_h, coords


def blit_rgba(dst: bytearray, dst_w: int, src: bytes, x: int, y: int, px: int) -> None:
    """Copy a `px`x`px` RGBA8 tile into `dst` (stride `dst_w` pixels) at (`x`, `y`)."""
    row_bytes = px * 4
    for row in range(px):
        src_off = row * row_bytes
        dst_off = ((y + row) * dst_w + x) * 4
        dst[dst_off : dst_off + row_bytes] = src[src_off : src_off + row_bytes]


def alpha_over_rgba(dst: bytearray, dst_w: int, src: bytes, ox: int, oy: int, px: int) -> None:
    """Composite a `px`x`px` straight-alpha RGBA8 tile onto opaque `dst` at (`ox`, `oy`)."""
    for row in range(px):
        for col in range(px):
            soff = (row * px + col) * 4
            sa = src[soff + 3]
            if sa == 0:
                continue
            doff = ((oy + row) * dst_w + (ox + col)) * 4
            inv = 255 - sa
            dst[doff + 0] = (src[soff + 0] * sa + dst[doff + 0] * inv + 127) // 255
            dst[doff + 1] = (src[soff + 1] * sa + dst[doff + 1] * inv + 127) // 255
            dst[doff + 2] = (src[soff + 2] * sa + dst[doff + 2] * inv + 127) // 255
            dst[doff + 3] = 255


def write_preview(
    preview_path: Path,
    icons: list[IconSpec],
    has_filled: list[bool],
    buckets: tuple[int, ...],
    rasters: dict[TileKey, bytes],
    magick_bin: str,
) -> None:
    """Render a checkerboard contact sheet (outline + filled side by side) to `preview_path`."""
    b_idx = buckets.index(32) if 32 in buckets else len(buckets) // 2
    px = buckets[b_idx]
    cell_w = px * 2 + 20
    cell_h = px + 16
    cols = min(8, max(1, len(icons)))
    rows = math.ceil(len(icons) / cols)
    w = cols * cell_w
    h = rows * cell_h

    buf = bytearray(w * h * 4)
    for ry in range(h):
        cy = ry // cell_h
        for rx in range(w):
            cx = rx // cell_w
            bg = b"\x24\x24\x2c\xff" if (cx + cy) % 2 == 0 else b"\x1c\x1c\x22\xff"
            off = (ry * w + rx) * 4
            buf[off : off + 4] = bg

    for idx in range(len(icons)):
        cx = idx % cols
        cy = idx // cols
        oy = cy * cell_h + (cell_h - px) // 2
        ox_out = cx * cell_w + 6
        alpha_over_rgba(buf, w, rasters[TileKey(idx, STYLE_OUTLINE, b_idx)], ox_out, oy, px)
        if has_filled[idx]:
            alpha_over_rgba(buf, w, rasters[TileKey(idx, STYLE_FILLED, b_idx)], ox_out + px + 8, oy, px)

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    _run_tool(
        [magick_bin, "-size", f"{w}x{h}", "-depth", "8", "rgba:-", f"PNG32:{preview_path}"],
        "write preview",
        data=bytes(buf),
    )


# -----------------------------------------------------------------------------
# c code emission
# -----------------------------------------------------------------------------


def emit_header(atlas: AtlasSpec, icons: list[IconSpec]) -> None:
    """Generate and atomically write src/engine/icons_db.h with icon enums and bucket table."""
    lines = [
        "/* icons_db.h",
        "   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-icons.py from res/icons/manifest.toml. Do not edit.",
        "",
        "#pragma once",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// icon ids, styles, & buckets",
        "// -----------------------------------------------------------------------------",
        "",
        "enum icon_id : uint16_t",
        "{",
        "    icon_nil = 0,",
        *[f"    icon_{icon.name}," for icon in icons],
        "    icon_len,",
        "};",
        "",
        "enum icon_style : uint8_t",
        "{",
        "    icon_style_outline = 0,",
        "    icon_style_filled,",
        "    icon_style_len,",
        "};",
        "",
        f"constexpr uint16_t icon_bucket_len = {len(atlas.buckets)};",
        "constexpr uint16_t icon_buckets[icon_bucket_len] = { "
        + ", ".join(str(b) for b in atlas.buckets)
        + " };",
        "",
    ]
    _atomic_write_text(atlas.header, "\n".join(lines))


def emit_source(
    atlas: AtlasSpec,
    icons: list[IconSpec],
    has_filled: list[bool],
    atlas_w: int,
    atlas_h: int,
    coords: dict[TileKey, tuple[int, int]],
) -> None:
    """Generate and atomically write src/engine/icons_db.c with #embed atlas and UV lookup table."""
    rel_atlas = atlas.output.relative_to(ROOT).as_posix()

    def fmt_pos_row(idx: int, style_idx: int) -> str:
        return ", ".join(
            f"{{ {coords[TileKey(idx, style_idx, b_idx)][0]}, {coords[TileKey(idx, style_idx, b_idx)][1]} }}"
            for b_idx in range(len(atlas.buckets))
        )

    lines = [
        "/* icons_db.c",
        "   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-icons.py from res/icons/manifest.toml. Do not edit.",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// embedded atlas",
        "// -----------------------------------------------------------------------------",
        "",
        "static constexpr uint8_t db_icons_atlas[] = {",
        f'#embed "{rel_atlas}"',
        "};",
        "",
        f"static constexpr uint32_t db_icons_atlas_w = {atlas_w};",
        f"static constexpr uint32_t db_icons_atlas_h = {atlas_h};",
        "",
        "struct icon_db_pos",
        "{",
        "    uint16_t x, y;",
        "};",
        "",
        "struct icon_db_entry",
        "{",
        "    struct str name;",
        "    bool color;",
        "    bool has_filled;",
        "    struct icon_db_pos pos[icon_style_len][icon_bucket_len];",
        "};",
        "",
        "static const struct icon_db_entry db_icons[icon_len] = {",
    ]
    for idx, icon in enumerate(icons):
        fill_style = STYLE_FILLED if has_filled[idx] else STYLE_OUTLINE
        color_lit = "true" if icon.color else "false"
        filled_lit = "true" if has_filled[idx] else "false"
        lines.append(
            f'    [icon_{icon.name}] = {{ str_lit("{icon.name}"), {color_lit}, {filled_lit}, {{'
        )
        lines.append(f"        [icon_style_outline] = {{ {fmt_pos_row(idx, STYLE_OUTLINE)} }},")
        lines.append(f"        [icon_style_filled]  = {{ {fmt_pos_row(idx, fill_style)} }},")
        lines.append("    } },")
    lines += ["};", ""]
    _atomic_write_text(atlas.source, "\n".join(lines))


# -----------------------------------------------------------------------------
# commands & cli
# -----------------------------------------------------------------------------


def cmd_stamps(sources: dict[str, SourceSpec]) -> None:
    """Print relative stamp paths for all manifest sources (consumed by Makefile `icons` deps)."""
    for spec in sources.values():
        print(stamp_path(spec).relative_to(ROOT).as_posix())


def cmd_fetch(sources: dict[str, SourceSpec], source: str | None, force: bool) -> None:
    """Fetch either one named upstream source or all sources declared in manifest.toml."""
    if source is not None:
        if source not in sources:
            die(f"unknown source '{source}'")
        fetch_source(sources[source], force=force)
        return
    for spec in sources.values():
        fetch_source(spec, force=force)


def cmd_build(atlas: AtlasSpec, sources: dict[str, SourceSpec], icons: list[IconSpec]) -> None:
    """Ensure upstream packs, rasterize/pack lossless WebP atlas, write preview, and emit C tables."""
    rsvg_bin = require_tool("rsvg-convert")
    magick_bin = require_tool("magick")

    _ensure_sources(icons, sources)
    resolved = [resolve_icon_paths(icon, sources) for icon in icons]

    has_filled, tasks, rasters = _rasterize_tiles(atlas, icons, resolved, rsvg_bin, magick_bin)
    atlas_w, atlas_h, coords = pack_atlas(tasks, atlas.padding)
    canvas = bytearray(atlas_w * atlas_h * 4)
    for key, (x, y) in coords.items():
        blit_rgba(canvas, atlas_w, rasters[key], x, y, atlas.buckets[key.bucket_idx])

    atlas.output.parent.mkdir(parents=True, exist_ok=True)
    _run_tool(
        [
            magick_bin,
            "-size", f"{atlas_w}x{atlas_h}",
            "-depth", "8",
            "rgba:-",
            "-define", "webp:lossless=true",
            "-define", "webp:method=6",
            f"WEBP:{atlas.output}",
        ],
        "encode atlas",
        data=bytes(canvas),
    )

    write_preview(atlas.preview, icons, has_filled, atlas.buckets, rasters, magick_bin)
    emit_header(atlas, icons)
    emit_source(atlas, icons, has_filled, atlas_w, atlas_h, coords)

    filled_count = sum(1 for f in has_filled if f)
    size_kb = atlas.output.stat().st_size / 1024.0
    print(
        f"[icons] baked {len(icons)} icons ({filled_count} with filled) x "
        f"{len(atlas.buckets)} buckets -> {atlas.output.relative_to(ROOT)} "
        f"({atlas_w}x{atlas_h}, {size_kb:.1f} KiB)"
    )


def main() -> int:
    """Parse CLI subcommand (`stamps`, `fetch`, `build`) and dispatch."""
    parser = argparse.ArgumentParser(description="Fetch upstream icons and bake Locus icon atlas.")
    parser.add_argument("cmd", nargs="?", default="build", choices=("stamps", "fetch", "build"))
    parser.add_argument("--source", default=None, help="Fetch only the named manifest source")
    parser.add_argument("--force", action="store_true", help="Force re-fetch of upstream packs")
    args = parser.parse_args()

    atlas, sources, icons = load_manifest(MANIFEST_PATH)
    if args.cmd == "stamps":
        cmd_stamps(sources)
    elif args.cmd == "fetch":
        cmd_fetch(sources, source=args.source, force=args.force)
    else:
        cmd_build(atlas, sources, icons)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
