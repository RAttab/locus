#!/usr/bin/env python3
"""Fetch upstream icon packs and bake Locus's embedded UI icon atlas.

Usage:
    python3 scripts/update-icons.py fetch   # Ensure pinned upstream packs are cached locally
    python3 scripts/update-icons.py build   # Fetch (if needed), rasterize, pack atlas, emit C DB
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import math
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

ROOT = Path(__file__).resolve().parent.parent
MANIFEST_PATH = ROOT / "res/icons/manifest.toml"
UPSTREAM_DIR = ROOT / "res/icons/upstream"
CUSTOM_DIR = ROOT / "res/icons/custom"

SVG_NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG_NS)

STYLE_OUTLINE = 0
STYLE_FILLED = 1


@dataclass(frozen=True)
class SourceSpec:
    name: str
    version: str
    license: str
    url: str
    sha256: str
    strip: int
    root: str


@dataclass(frozen=True)
class IconSpec:
    name: str
    src: str
    filled: str | bool | None  # None -> auto-pair; False -> disable; str -> explicit path
    color: bool
    stroke_width: float | None


@dataclass(frozen=True)
class AtlasSpec:
    buckets: tuple[int, ...]
    padding: int
    stroke_width: float
    output: Path
    header: Path
    source: Path
    preview: Path


def die(msg: str) -> None:
    print(f"error: {msg}", file=sys.stderr)
    sys.exit(1)


def require_tool(name: str) -> str:
    path = shutil.which(name)
    if not path:
        die(f"required tool '{name}' not found in PATH")
    return path


def load_manifest(path: Path) -> tuple[AtlasSpec, dict[str, SourceSpec], list[IconSpec]]:
    if not path.is_file():
        die(f"manifest not found: {path}")

    with path.open("rb") as f:
        data = tomllib.load(f)

    atlas_raw = data.get("atlas", {})
    buckets = tuple(int(b) for b in atlas_raw.get("buckets", [16, 24, 32, 48, 64]))
    if not buckets or list(buckets) != sorted(set(buckets)) or buckets[0] <= 0:
        die("atlas.buckets must be strictly ascending positive integers")

    atlas = AtlasSpec(
        buckets=buckets,
        padding=int(atlas_raw.get("padding", 2)),
        stroke_width=float(atlas_raw.get("stroke_width", 1.5)),
        output=ROOT / atlas_raw.get("output", "res/icons/atlas.webp"),
        header=ROOT / atlas_raw.get("header", "src/engine/icons_db.h"),
        source=ROOT / atlas_raw.get("source", "src/engine/icons_db.c"),
        preview=ROOT / atlas_raw.get("preview", "build/icons/preview.png"),
    )

    sources: dict[str, SourceSpec] = {}
    for name, raw in data.get("sources", {}).items():
        sources[name] = SourceSpec(
            name=name,
            version=str(raw["version"]),
            license=str(raw.get("license", "")),
            url=str(raw["url"]),
            sha256=str(raw["sha256"]).lower(),
            strip=int(raw.get("strip", 0)),
            root=str(raw.get("root", "")),
        )

    icons: list[IconSpec] = []
    ident_re = re.compile(r"^[a-z][a-z0-9_]*$")
    for name, raw in data.get("icons", {}).items():
        if not ident_re.match(name):
            die(f"invalid icon name '{name}': must match snake_case [a-z][a-z0-9_]*")
        if isinstance(raw, str):
            icons.append(
                IconSpec(name=name, src=raw, filled=None, color=False, stroke_width=None)
            )
        elif isinstance(raw, dict):
            sw = raw.get("stroke_width")
            filled = raw.get("filled")
            if filled is not None and not isinstance(filled, (str, bool)):
                die(f"invalid 'filled' value for '{name}'")
            icons.append(
                IconSpec(
                    name=name,
                    src=str(raw["src"]),
                    filled=filled,
                    color=bool(raw.get("color", False)),
                    stroke_width=float(sw) if sw is not None else None,
                )
            )
        else:
            die(f"invalid icon entry for '{name}'")

    if not icons:
        die("manifest defines no icons")

    return atlas, sources, icons


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def safe_extract_tar(tar_path: Path, dst_dir: Path, strip: int) -> None:
    dst_resolved = dst_dir.resolve()
    with tarfile.open(tar_path, "r:*") as tf:
        for member in tf.getmembers():
            if not member.isfile():
                continue
            parts = Path(member.name).parts
            if len(parts) <= strip:
                continue
            rel = Path(*parts[strip:])
            if rel.is_absolute() or ".." in rel.parts:
                die(f"unsafe path in tarball: {member.name}")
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
    dst_dir = UPSTREAM_DIR / spec.name
    marker = dst_dir / ".locus-version"
    expected_marker = f"{spec.version}\n{spec.sha256}\n"

    if not force and marker.is_file() and marker.read_text(encoding="utf-8") == expected_marker:
        return

    UPSTREAM_DIR.mkdir(parents=True, exist_ok=True)
    print(f"[icons] fetching {spec.name} {spec.version} from {spec.url}")

    with tempfile.TemporaryDirectory(prefix=f"locus-{spec.name}-") as tmp:
        tmp_path = Path(tmp)
        archive = tmp_path / "archive.tgz"
        req = urllib.request.Request(spec.url, headers={"User-Agent": "locus-icons/1.0"})
        with urllib.request.urlopen(req, timeout=60) as resp, archive.open("wb") as out:
            shutil.copyfileobj(resp, out)

        digest = sha256_file(archive)
        if not spec.sha256:
            die(f"missing sha256 in manifest for {spec.name} {spec.version} (got {digest})")
        if digest != spec.sha256:
            die(
                f"sha256 mismatch for {spec.name} {spec.version}: "
                f"expected {spec.sha256}, got {digest}"
            )

        stage_dir = tmp_path / "stage"
        stage_dir.mkdir()
        safe_extract_tar(archive, stage_dir, spec.strip)
        (stage_dir / ".locus-version").write_text(f"{spec.version}\n{digest}\n", encoding="utf-8")

        if dst_dir.exists():
            shutil.rmtree(dst_dir)
        shutil.move(str(stage_dir), str(dst_dir))


def resolve_ref(ref: str, icon_name: str, sources: dict[str, SourceSpec], required: bool = True) -> Path | None:
    if ":" not in ref:
        die(f"icon '{icon_name}' ref '{ref}' must be '<source>:<path>' or 'custom:<path>'")
    source_name, rel = ref.split(":", 1)

    if source_name == "custom":
        p = CUSTOM_DIR / rel
        if not p.is_file():
            if required:
                die(f"custom icon '{icon_name}' not found: {p}")
            return None
        return p

    if source_name not in sources:
        die(f"icon '{icon_name}' references unknown source '{source_name}'")

    spec = sources[source_name]
    base = UPSTREAM_DIR / source_name
    if spec.root:
        base = base / spec.root
    p = base / rel
    if p.suffix == "":
        p = p.with_suffix(".svg")
    if not p.is_file():
        if required:
            die(f"upstream icon '{icon_name}' not found: {p}")
        return None
    return p


def resolve_icon_paths(icon: IconSpec, sources: dict[str, SourceSpec]) -> tuple[Path, Path | None]:
    outline_path = resolve_ref(icon.src, icon.name, sources, required=True)
    assert outline_path is not None

    filled_path: Path | None = None
    if isinstance(icon.filled, str):
        filled_path = resolve_ref(icon.filled, icon.name, sources, required=True)
    elif icon.filled is None:
        # Auto-pair `<source>:outline/<name>` with `<source>:filled/<name>` if present.
        source_name, rel = icon.src.split(":", 1)
        if source_name != "custom" and rel.startswith("outline/"):
            candidate = f"{source_name}:filled/{rel[len('outline/'):]}"
            filled_path = resolve_ref(candidate, icon.name, sources, required=False)

    return outline_path, filled_path


def normalize_svg(svg_bytes: bytes, color: bool, stroke_width: float) -> bytes:
    if color:
        return svg_bytes

    root = ET.fromstring(svg_bytes)
    sw_str = f"{stroke_width:g}"

    def is_paint(val: str | None) -> bool:
        return val is not None and val.strip().lower() not in ("", "none", "transparent")

    has_root_stroke = is_paint(root.attrib.get("stroke")) or "stroke-width" in root.attrib

    for elem in root.iter():
        for attr in ("stroke", "fill"):
            val = elem.attrib.get(attr)
            if val is None:
                continue
            low = val.strip().lower()
            if low == "currentcolor" or (
                low not in ("", "none", "transparent") and not low.startswith("url(")
            ):
                elem.attrib[attr] = "#ffffff"

        if "stroke-width" in elem.attrib:
            elem.attrib["stroke-width"] = sw_str

        style = elem.attrib.get("style")
        if style:
            parts = []
            for item in style.split(";"):
                if ":" not in item:
                    continue
                k, v = item.split(":", 1)
                kl = k.strip().lower()
                vl = v.strip().lower()
                if kl in ("stroke", "fill") and vl not in ("none", "transparent") and not vl.startswith("url("):
                    parts.append(f"{k.strip()}:#ffffff")
                elif kl == "stroke-width":
                    parts.append(f"{k.strip()}:{sw_str}")
                else:
                    parts.append(item)
            elem.attrib["style"] = ";".join(parts)

    if has_root_stroke:
        root.attrib["stroke-width"] = sw_str

    return ET.tostring(root, encoding="utf-8", xml_declaration=True)


def rasterize_one(
    icon: IconSpec,
    src_path: Path,
    px: int,
    default_stroke: float,
    rsvg_bin: str,
    magick_bin: str,
) -> bytes:
    expected_len = px * px * 4
    if src_path.suffix.lower() == ".svg":
        sw = icon.stroke_width if icon.stroke_width is not None else default_stroke
        norm = normalize_svg(src_path.read_bytes(), icon.color, sw)
        rsvg = subprocess.run(
            [rsvg_bin, "-w", str(px), "-h", str(px), "--keep-aspect-ratio", "-f", "png"],
            input=norm,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        magick = subprocess.run(
            [
                magick_bin,
                "png:-",
                "-background",
                "none",
                "-gravity",
                "center",
                "-extent",
                f"{px}x{px}",
                "-alpha",
                "on",
                "-depth",
                "8",
                "rgba:-",
            ],
            input=rsvg.stdout,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        raw = magick.stdout
    else:
        magick = subprocess.run(
            [
                magick_bin,
                str(src_path),
                "-filter",
                "Lanczos",
                "-resize",
                f"{px}x{px}",
                "-background",
                "none",
                "-gravity",
                "center",
                "-extent",
                f"{px}x{px}",
                "-alpha",
                "on",
                "-depth",
                "8",
                "rgba:-",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        raw = magick.stdout

    if len(raw) != expected_len:
        die(f"rasterized '{icon.name}' @ {px}px produced {len(raw)} bytes (expected {expected_len})")
    return raw


def pack_atlas(
    tiles: list[tuple[int, int, int, int]],
    pad: int,
) -> tuple[int, int, dict[tuple[int, int, int], tuple[int, int]]]:
    # tiles: list of (icon_idx, style_idx, b_idx, px)
    ordered = sorted(tiles, key=lambda t: (-t[3], t[0], t[1]))
    total_area = sum((px + pad) * (px + pad) for _, _, _, px in ordered)
    target_w = 256
    while target_w * target_w < total_area * 1.15 and target_w < 2048:
        target_w *= 2

    coords: dict[tuple[int, int, int], tuple[int, int]] = {}
    x = pad
    y = pad
    shelf_h = 0
    for icon_idx, style_idx, b_idx, px in ordered:
        if x + px + pad > target_w:
            x = pad
            y += shelf_h + pad
            shelf_h = 0
        coords[(icon_idx, style_idx, b_idx)] = (x, y)
        x += px + pad
        shelf_h = max(shelf_h, px)

    atlas_h = ((y + shelf_h + pad + 15) // 16) * 16
    return target_w, atlas_h, coords


def blit_rgba(dst: bytearray, dst_w: int, src: bytes, x: int, y: int, px: int) -> None:
    row_bytes = px * 4
    for row in range(px):
        src_off = row * row_bytes
        dst_off = ((y + row) * dst_w + x) * 4
        dst[dst_off : dst_off + row_bytes] = src[src_off : src_off + row_bytes]


def alpha_over_rgba(dst: bytearray, dst_w: int, src: bytes, ox: int, oy: int, px: int) -> None:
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
    rasters: dict[tuple[int, int, int], bytes],
    magick_bin: str,
) -> None:
    # Render a dark-grid contact sheet at 32px showing outline & filled side-by-side.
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
            bg = (0x24, 0x24, 0x2C, 0xFF) if (cx + cy) % 2 == 0 else (0x1C, 0x1C, 0x22, 0xFF)
            off = (ry * w + rx) * 4
            buf[off : off + 4] = bytes(bg)

    for idx in range(len(icons)):
        cx = idx % cols
        cy = idx // cols
        oy = cy * cell_h + (cell_h - px) // 2
        ox_out = cx * cell_w + 6
        ox_fill = ox_out + px + 8
        alpha_over_rgba(buf, w, rasters[(idx, STYLE_OUTLINE, b_idx)], ox_out, oy, px)
        if has_filled[idx]:
            alpha_over_rgba(buf, w, rasters[(idx, STYLE_FILLED, b_idx)], ox_fill, oy, px)

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [magick_bin, "-size", f"{w}x{h}", "-depth", "8", "rgba:-", f"PNG32:{preview_path}"],
        input=bytes(buf),
        check=True,
    )


def emit_c_files(
    atlas: AtlasSpec,
    icons: list[IconSpec],
    has_filled: list[bool],
    atlas_w: int,
    atlas_h: int,
    coords: dict[tuple[int, int, int], tuple[int, int]],
) -> None:
    rel_atlas = atlas.output.relative_to(ROOT).as_posix()

    h_lines = [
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
    ]
    for icon in icons:
        h_lines.append(f"    icon_{icon.name},")
    h_lines += [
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

    c_lines = [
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
        "    const char *name;",
        "    uint16_t name_len;",
        "    bool color;",
        "    bool has_filled;",
        "    struct icon_db_pos pos[icon_style_len][icon_bucket_len];",
        "};",
        "",
        "static const struct icon_db_entry db_icons[icon_len] = {",
    ]
    for idx, icon in enumerate(icons):
        out_pos = ", ".join(
            f"{{ {coords[(idx, STYLE_OUTLINE, b_idx)][0]}, {coords[(idx, STYLE_OUTLINE, b_idx)][1]} }}"
            for b_idx in range(len(atlas.buckets))
        )
        fill_style = STYLE_FILLED if has_filled[idx] else STYLE_OUTLINE
        fill_pos = ", ".join(
            f"{{ {coords[(idx, fill_style, b_idx)][0]}, {coords[(idx, fill_style, b_idx)][1]} }}"
            for b_idx in range(len(atlas.buckets))
        )
        color_lit = "true" if icon.color else "false"
        filled_lit = "true" if has_filled[idx] else "false"
        c_lines.append(
            f'    [icon_{icon.name}] = {{ "{icon.name}", {len(icon.name)}, {color_lit}, {filled_lit}, {{'
        )
        c_lines.append(f"        [icon_style_outline] = {{ {out_pos} }},")
        c_lines.append(f"        [icon_style_filled]  = {{ {fill_pos} }},")
        c_lines.append("    } },")
    c_lines += ["};", ""]

    atlas.header.write_text("\n".join(h_lines), encoding="utf-8")
    atlas.source.write_text("\n".join(c_lines), encoding="utf-8")


def cmd_fetch(sources: dict[str, SourceSpec], force: bool) -> None:
    for spec in sources.values():
        fetch_source(spec, force=force)


def cmd_build(atlas: AtlasSpec, sources: dict[str, SourceSpec], icons: list[IconSpec]) -> None:
    rsvg_bin = require_tool("rsvg-convert")
    magick_bin = require_tool("magick")

    needed_sources: set[str] = set()
    for icon in icons:
        for ref in (icon.src, icon.filled if isinstance(icon.filled, str) else None):
            if ref and ":" in ref:
                sname = ref.split(":", 1)[0]
                if sname != "custom":
                    needed_sources.add(sname)

    for sname in sorted(needed_sources):
        if sname not in sources:
            die(f"manifest references unknown source '{sname}'")
        fetch_source(sources[sname], force=False)

    resolved = [resolve_icon_paths(icon, sources) for icon in icons]
    has_filled = [pair[1] is not None for pair in resolved]

    tasks: list[tuple[int, int, int, IconSpec, Path, int]] = []
    tiles: list[tuple[int, int, int, int]] = []
    for idx, (outline_path, filled_path) in enumerate(resolved):
        for b_idx, px in enumerate(atlas.buckets):
            tasks.append((idx, STYLE_OUTLINE, b_idx, icons[idx], outline_path, px))
            tiles.append((idx, STYLE_OUTLINE, b_idx, px))
            if filled_path is not None:
                tasks.append((idx, STYLE_FILLED, b_idx, icons[idx], filled_path, px))
                tiles.append((idx, STYLE_FILLED, b_idx, px))

    rasters: dict[tuple[int, int, int], bytes] = {}
    with concurrent.futures.ThreadPoolExecutor() as pool:
        futs = {
            pool.submit(
                rasterize_one, icon, src_path, px, atlas.stroke_width, rsvg_bin, magick_bin
            ): (idx, style_idx, b_idx)
            for idx, style_idx, b_idx, icon, src_path, px in tasks
        }
        for fut in concurrent.futures.as_completed(futs):
            rasters[futs[fut]] = fut.result()

    atlas_w, atlas_h, coords = pack_atlas(tiles, atlas.padding)
    canvas = bytearray(atlas_w * atlas_h * 4)
    for (idx, style_idx, b_idx), (x, y) in coords.items():
        blit_rgba(canvas, atlas_w, rasters[(idx, style_idx, b_idx)], x, y, atlas.buckets[b_idx])

    atlas.output.parent.mkdir(parents=True, exist_ok=True)
    out_fmt = (
        ["-define", "webp:lossless=true", "-define", "webp:method=6", f"WEBP:{atlas.output}"]
        if atlas.output.suffix.lower() == ".webp"
        else [f"PNG32:{atlas.output}"]
    )
    subprocess.run(
        [magick_bin, "-size", f"{atlas_w}x{atlas_h}", "-depth", "8", "rgba:-", *out_fmt],
        input=bytes(canvas),
        check=True,
    )

    write_preview(atlas.preview, icons, has_filled, atlas.buckets, rasters, magick_bin)
    emit_c_files(atlas, icons, has_filled, atlas_w, atlas_h, coords)

    filled_count = sum(1 for f in has_filled if f)
    size_kb = atlas.output.stat().st_size / 1024.0
    print(
        f"[icons] baked {len(icons)} icons ({filled_count} with filled) x "
        f"{len(atlas.buckets)} buckets -> {atlas.output.relative_to(ROOT)} "
        f"({atlas_w}x{atlas_h}, {size_kb:.1f} KiB)"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Fetch upstream icons and bake Locus icon atlas.")
    parser.add_argument("cmd", nargs="?", default="build", choices=("fetch", "build"))
    parser.add_argument("--force", action="store_true", help="Force re-fetch of upstream packs")
    args = parser.parse_args()

    atlas, sources, icons = load_manifest(MANIFEST_PATH)
    if args.cmd == "fetch":
        cmd_fetch(sources, force=args.force)
    else:
        cmd_build(atlas, sources, icons)


if __name__ == "__main__":
    main()
