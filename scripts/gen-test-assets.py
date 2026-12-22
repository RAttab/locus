#!/usr/bin/env python3
"""Generate deterministic procedural SVG test asset packs for Locus visual review.

Rasterizes geometric SVGs via rsvg-convert and packs them into two Godot PCK v1
(.dungeondraft_pack) archives under the output directory (default:
build/visual/assets). Cached by a SHA-256 stamp of this script so repeated runs
are instantaneous.

Usage:
    python3 scripts/gen-test-assets.py [OUT_DIR] [--force]
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path


# -----------------------------------------------------------------------------
# config & types
# -----------------------------------------------------------------------------

# Godot 3 PCK v1 archive header magic ("GDPC", little-endian) used by make_pck_v1().
PCK_MAGIC = 0x43504447

# Callable returning (width_px, height_px, svg_xml) for one synthetic texture.
SvgGenerator = Callable[[], tuple[int, int, str]]


class AssetGenError(Exception):
    """Expected operational error during synthetic asset generation."""


@dataclass(frozen=True, slots=True)
class PackSpec:
    filename: str
    pack_json: dict[str, str]
    tags: dict[str, object]
    meta_files: dict[str, bytes]
    svgs: dict[str, SvgGenerator]


# -----------------------------------------------------------------------------
# pck archive & file helpers
# -----------------------------------------------------------------------------


def make_pck_v1(entries: list[tuple[str, bytes]]) -> bytes:
    """Serialize (res_rel_path, payload_bytes) entries into a Godot 3 PCK v1 archive."""
    norm = [(f"res://{p}".encode("utf-8"), data) for p, data in entries]

    # Header: magic(4) + ver(4) + godot(12) + reserved(64) + count(4) = 88 bytes
    header_size = 88
    dir_size = sum(4 + len(path) + 8 + 8 + 16 for path, _ in norm)
    data_off = header_size + dir_size

    out = bytearray()
    out += struct.pack("<IIIII", PCK_MAGIC, 1, 3, 5, 0)
    out += b"\x00" * 64
    out += struct.pack("<I", len(norm))

    off = data_off
    for path, data in norm:
        md5 = hashlib.md5(data).digest()
        out += struct.pack("<I", len(path))
        out += path
        out += struct.pack("<QQ", off, len(data))
        out += md5
        off += len(data)

    for _, data in norm:
        out += data
    return bytes(out)


def _atomic_write_bytes(dst: Path, data: bytes) -> None:
    """Write `data` to `dst` atomically via a sibling temp file and os.replace()."""
    tmp = dst.with_name(f".{dst.name}.tmp")
    tmp.write_bytes(data)
    os.replace(tmp, dst)


def _atomic_write_text(dst: Path, text: str) -> None:
    """Write UTF-8 `text` to `dst` atomically via _atomic_write_bytes()."""
    _atomic_write_bytes(dst, text.encode("utf-8"))


# -----------------------------------------------------------------------------
# svg generators
# -----------------------------------------------------------------------------


def svg_wrap(w: int, h: int, body: str) -> str:
    """Wrap SVG markup elements in a root <svg> document with `w`x`h` viewBox."""
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" '
        f'width="{w}" height="{h}" viewBox="0 0 {w} {h}">\n'
        f"{body}\n</svg>\n"
    )


def svg_stone_flagstone() -> tuple[int, int, str]:
    """Generate a 256x256 stone flagstone terrain tile."""
    rects = ['<rect width="256" height="256" fill="#3a3f47"/>']
    stones = [
        (4, 4, 120, 60, "#4e545e"), (128, 4, 124, 60, "#495059"),
        (4, 68, 76, 56, "#484e57"), (84, 68, 100, 56, "#525964"), (188, 68, 64, 56, "#4b515b"),
        (4, 128, 112, 60, "#505761"), (120, 128, 132, 60, "#484f58"),
        (4, 192, 68, 60, "#4b525c"), (76, 192, 112, 60, "#515863"), (192, 192, 60, 60, "#4a5059"),
    ]
    for x, y, w, h, c in stones:
        rects.append(
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="{c}" '
            f'stroke="#2f343c" stroke-width="2"/>'
            f'<line x1="{x + 5}" y1="{y + 4}" x2="{x + w - 5}" y2="{y + 4}" '
            f'stroke="#626a76" stroke-width="1.5" opacity="0.55"/>'
        )
    return 256, 256, svg_wrap(256, 256, "\n".join(rects))


def svg_mossy_cobble() -> tuple[int, int, str]:
    """Generate a 256x256 mossy cobblestone terrain tile."""
    parts = ['<rect width="256" height="256" fill="#2d3830"/>']
    for row in range(4):
        y = row * 64 + 4
        offset = 32 if (row % 2) else 0
        for col in range(-1, 5):
            x = col * 64 + offset + 4
            fill = "#49574b" if ((row + col) % 2 == 0) else "#414e44"
            parts.append(
                f'<rect x="{x}" y="{y}" width="56" height="56" rx="10" '
                f'fill="{fill}" stroke="#273129" stroke-width="2"/>'
            )
    parts.append('<circle cx="64" cy="64" r="10" fill="#4f7248" opacity="0.65"/>')
    parts.append('<circle cx="192" cy="192" r="12" fill="#486a43" opacity="0.6"/>')
    return 256, 256, svg_wrap(256, 256, "\n".join(parts))


def svg_mossy_cobble_tile() -> tuple[int, int, str]:
    """Generate a 256x256 directional mossy ashlar floor tile for rotation and tiling tests."""
    parts = ['<rect width="256" height="256" fill="#29352b"/>']
    for row in range(4):
        y = row * 64 + 3
        offset = 32 if (row % 2) else 0
        for col in range(-1, 5):
            x = col * 64 + offset + 3
            fill = "#4c5c4e" if ((row + col) % 2 == 0) else "#414f43"
            parts.append(
                f'<rect x="{x}" y="{y}" width="58" height="58" rx="8" '
                f'fill="{fill}" stroke="#202a22" stroke-width="2"/>'
                f'<line x1="{x + 6}" y1="{y + 6}" x2="{x + 52}" y2="{y + 6}" '
                f'stroke="#6e836f" stroke-width="2" opacity="0.6"/>'
            )
    parts.append('<circle cx="58" cy="56" r="14" fill="#57824c" opacity="0.72"/>')
    parts.append('<circle cx="186" cy="184" r="16" fill="#4c7443" opacity="0.68"/>')
    return 256, 256, svg_wrap(256, 256, "\n".join(parts))


def svg_mossy_cobble_border() -> tuple[int, int, str]:
    """Generate a 512x128 asymmetric mossy stone curb strip linked to mossy_cobble_tile."""
    parts = [
        '<rect x="0" y="16" width="512" height="72" fill="#3a4a3c" opacity="0.92"/>',
        '<rect x="0" y="10" width="512" height="14" fill="#789c5a"/>',
        '<rect x="0" y="82" width="512" height="16" fill="#222b23"/>',
    ]
    for i in range(8):
        x = i * 64
        parts.append(
            f'<rect x="{x + 3}" y="26" width="58" height="52" rx="6" fill="#5a6d5c" '
            f'stroke="#232d24" stroke-width="2"/>'
            f'<circle cx="{x + 20}" cy="24" r="7" fill="#68964e" opacity="0.85"/>'
        )
    return 512, 128, svg_wrap(512, 128, "\n".join(parts))


def svg_basalt_floor() -> tuple[int, int, str]:
    """Generate a 256x256 octagonal dark basalt dungeon floor tile."""
    parts = ['<rect width="256" height="256" fill="#21242b"/>']
    for row in range(4):
        for col in range(4):
            x = col * 64 + 3
            y = row * 64 + 3
            c = "#2c313b" if (row + col) % 2 == 0 else "#282c36"
            parts.append(
                f'<polygon points="{x+14},{y} {x+44},{y} {x+58},{y+14} {x+58},{y+44} '
                f'{x+44},{y+58} {x+14},{y+58} {x},{y+44} {x},{y+14}" '
                f'fill="{c}" stroke="#191c22" stroke-width="2"/>'
            )
    return 256, 256, svg_wrap(256, 256, "\n".join(parts))


def svg_cobble_road() -> tuple[int, int, str]:
    """Generate a 256x128 directional cobble road ribbon (asymmetric curbs for flip/taper tests)."""
    parts = [
        '<rect x="0" y="10" width="256" height="108" fill="#6b5d4d"/>',
        '<rect x="0" y="10" width="256" height="14" fill="#4a3f34"/>',
        '<rect x="0" y="104" width="256" height="14" fill="#8b7a66"/>',
    ]
    for i in range(4):
        x = i * 64
        parts.append(
            f'<rect x="{x + 4}" y="28" width="56" height="32" rx="6" fill="#877865" stroke="#4f4539" stroke-width="2"/>'
            f'<rect x="{x + 18}" y="66" width="42" height="32" rx="6" fill="#7c6e5c" stroke="#4f4539" stroke-width="2"/>'
            f'<polygon points="{x + 28},38 {x + 42},44 {x + 28},50" fill="#a2927d" opacity="0.65"/>'
        )
    return 256, 128, svg_wrap(256, 128, "\n".join(parts))


def svg_river_stream() -> tuple[int, int, str]:
    """Generate a 256x128 stylized river stream path ribbon."""
    parts = [
        '<rect x="0" y="12" width="256" height="104" fill="#2a6285" opacity="0.92"/>',
        '<rect x="0" y="12" width="256" height="12" fill="#5b7a8a" opacity="0.7"/>',
        '<rect x="0" y="104" width="256" height="12" fill="#1e4966" opacity="0.8"/>',
        '<path d="M0 44 Q32 34 64 44 T128 44 T192 44 T256 44" fill="none" stroke="#7fd0f2" stroke-width="4" opacity="0.7"/>',
        '<path d="M0 78 Q32 88 64 78 T128 78 T192 78 T256 78" fill="none" stroke="#5bb4dc" stroke-width="3.5" opacity="0.65"/>',
    ]
    return 256, 128, svg_wrap(256, 128, "\n".join(parts))


def svg_lava_crack() -> tuple[int, int, str]:
    """Generate a 256x128 glowing magma fissure path ribbon."""
    parts = [
        '<rect x="0" y="16" width="256" height="96" fill="#271d1d"/>',
        '<path d="M0 64 Q48 44 96 64 T192 64 T256 64" fill="none" stroke="#d94e1f" stroke-width="28"/>',
        '<path d="M0 64 Q48 44 96 64 T192 64 T256 64" fill="none" stroke="#f5a623" stroke-width="12"/>',
        '<path d="M0 64 Q48 44 96 64 T192 64 T256 64" fill="none" stroke="#fff0a6" stroke-width="4"/>',
    ]
    return 256, 128, svg_wrap(256, 128, "\n".join(parts))


def svg_timber_catwalk() -> tuple[int, int, str]:
    """Generate a 256x256 centered timber catwalk with transparent outer margins for join UV tests."""
    parts = [
        '<rect x="0" y="64" width="256" height="128" fill="#4f4034"/>',
        '<rect x="0" y="64" width="256" height="16" fill="#c9a14a" stroke="#36281c" stroke-width="2"/>',
        '<rect x="0" y="176" width="256" height="16" fill="#c9a14a" stroke="#36281c" stroke-width="2"/>',
    ]
    for i in range(8):
        x = i * 32
        parts.append(
            f'<rect x="{x + 3}" y="84" width="26" height="88" rx="2" fill="#705b49" '
            f'stroke="#2f241c" stroke-width="2"/>'
            f'<circle cx="{x + 16}" cy="94" r="2.5" fill="#2a2119"/>'
            f'<circle cx="{x + 16}" cy="162" r="2.5" fill="#2a2119"/>'
        )
    return 256, 256, svg_wrap(256, 256, "\n".join(parts))


def svg_wall_shadow() -> tuple[int, int, str]:
    """Generate a 256x192 one-sided gradient drop-shadow ribbon for align/flip/taper tests."""
    body = """
    <defs>
      <linearGradient id="sh" x1="0" y1="0" x2="0" y2="1">
        <stop offset="0%" stop-color="#05070a" stop-opacity="0.0"/>
        <stop offset="45%" stop-color="#05070a" stop-opacity="0.35"/>
        <stop offset="82%" stop-color="#05070a" stop-opacity="0.78"/>
        <stop offset="100%" stop-color="#05070a" stop-opacity="0.95"/>
      </linearGradient>
    </defs>
    <rect x="0" y="0" width="256" height="192" fill="url(#sh)"/>
    """
    return 256, 192, svg_wrap(256, 192, body)


def svg_stone_masonry() -> tuple[int, int, str]:
    """Generate a 256x64 stone masonry wall strip with asymmetric top bevel for cap-parity tests."""
    parts = [
        '<rect x="0" y="6" width="256" height="52" fill="#3a3e46"/>',
        '<rect x="0" y="6" width="256" height="8" fill="#c2a778"/>',
        '<rect x="0" y="52" width="256" height="6" fill="#20232a"/>',
    ]
    blocks = [
        (2, 16, 60, 16), (66, 16, 72, 16), (142, 16, 58, 16), (204, 16, 50, 16),
        (2, 34, 40, 16), (46, 34, 68, 16), (118, 34, 68, 16), (190, 34, 64, 16),
    ]
    for x, y, w, h in blocks:
        parts.append(
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="2" fill="#7d8491" '
            f'stroke="#464b54" stroke-width="1.5"/>'
            f'<line x1="{x + 3}" y1="{y + 2.5}" x2="{x + w - 3}" y2="{y + 2.5}" '
            f'stroke="#a8b0bd" stroke-width="1.5" opacity="0.7"/>'
        )
    return 256, 64, svg_wrap(256, 64, "\n".join(parts))


def svg_stone_masonry_end() -> tuple[int, int, str]:
    """Generate a 64x64 matching end-cap texture for stone_masonry."""
    body = """
    <rect x="6" y="6" width="52" height="52" rx="6" fill="#6f7682" stroke="#2c3038" stroke-width="4"/>
    <rect x="8" y="6" width="48" height="9" rx="3" fill="#c2a778"/>
    <rect x="14" y="18" width="36" height="30" rx="4" fill="#929aa8" stroke="#4f5662" stroke-width="2"/>
    <circle cx="32" cy="33" r="6" fill="#c0c7d4"/>
    """
    return 64, 64, svg_wrap(64, 64, body)


def svg_timber_wall() -> tuple[int, int, str]:
    """Generate a 256x64 red-dominant tintable timber wall ('type': 'custom_color')."""
    parts = [
        '<rect x="0" y="8" width="256" height="48" fill="#8a2a24"/>',
        '<rect x="0" y="8" width="256" height="6" fill="#5e1b17"/>',
        '<rect x="0" y="50" width="256" height="6" fill="#5e1b17"/>',
    ]
    for i in range(4):
        x = i * 64
        parts.append(
            f'<rect x="{x + 2}" y="16" width="60" height="32" rx="2" fill="#c8443a" stroke="#6d201a" stroke-width="2"/>'
            f'<line x1="{x + 8}" y1="24" x2="{x + 56}" y2="24" stroke="#e4665c" stroke-width="2" opacity="0.7"/>'
            f'<line x1="{x + 8}" y1="36" x2="{x + 56}" y2="36" stroke="#a63229" stroke-width="2" opacity="0.8"/>'
        )
    return 256, 64, svg_wrap(256, 64, "\n".join(parts))


def svg_obsidian_wall() -> tuple[int, int, str]:
    """Generate a 256x64 dark faceted obsidian dungeon wall strip."""
    parts = [
        '<rect x="0" y="6" width="256" height="52" fill="#1b1826"/>',
        '<rect x="0" y="6" width="256" height="6" fill="#0f0d16"/>',
        '<rect x="0" y="52" width="256" height="6" fill="#0f0d16"/>',
    ]
    for i in range(4):
        x = i * 64
        parts.append(
            f'<rect x="{x + 3}" y="14" width="58" height="36" rx="2" fill="#322d47" stroke="#534a74" stroke-width="2"/>'
            f'<polygon points="{x + 32},18 {x + 48},32 {x + 32},46 {x + 16},32" fill="#463e63" stroke="#6f6599" stroke-width="1.5"/>'
        )
    return 256, 64, svg_wrap(256, 64, "\n".join(parts))


def svg_vault_wall() -> tuple[int, int, str]:
    """Generate a 256x384 half-transparent tall perspective wall for miter/flip/portal tests."""
    parts = [
        '<rect x="0" y="6" width="256" height="186" fill="#4c4752"/>',
        '<rect x="0" y="6" width="256" height="20" fill="#a85560" stroke="#2c1d24" stroke-width="3"/>',
        '<rect x="0" y="172" width="256" height="20" fill="#8f4550" stroke="#2c1d24" stroke-width="3"/>',
    ]
    for i in range(4):
        x = i * 64
        parts.append(
            f'<rect x="{x + 4}" y="32" width="56" height="64" rx="4" fill="#6f737d" stroke="#2d2f36" stroke-width="3"/>'
            f'<rect x="{x + 18}" y="102" width="44" height="64" rx="4" fill="#646872" stroke="#2d2f36" stroke-width="3"/>'
        )
    return 256, 384, svg_wrap(256, 384, "\n".join(parts))


def svg_obsidian_wall_end() -> tuple[int, int, str]:
    """Generate a 64x64 hexagonal end-cap texture for obsidian_wall."""
    body = """
    <polygon points="32,4 60,20 60,44 32,60 4,44 4,20" fill="#322d47" stroke="#13101d" stroke-width="4"/>
    <polygon points="32,14 48,24 48,40 32,50 16,40 16,24" fill="#59507d"/>
    <circle cx="32" cy="32" r="5" fill="#9a8fd1"/>
    """
    return 64, 64, svg_wrap(64, 64, body)


def svg_oak_door() -> tuple[int, int, str]:
    """Generate a 256x96 wooden oak door portal sprite."""
    body = """
    <rect x="8" y="16" width="240" height="64" rx="6" fill="#7c4f2b" stroke="#3c2412" stroke-width="6"/>
    <line x1="32" y1="32" x2="224" y2="32" stroke="#996439" stroke-width="4"/>
    <line x1="32" y1="64" x2="224" y2="64" stroke="#5d391d" stroke-width="4"/>
    <rect x="36" y="16" width="24" height="64" fill="#3a3f47"/>
    <rect x="196" y="16" width="24" height="64" fill="#3a3f47"/>
    <circle cx="128" cy="48" r="12" fill="#e5a028" stroke="#593a0c" stroke-width="4"/>
    """
    return 256, 96, svg_wrap(256, 96, body)


def svg_iron_gate() -> tuple[int, int, str]:
    """Generate a 256x96 barred iron gate portal sprite."""
    bars = [
        '<rect x="8" y="32" width="240" height="32" rx="4" fill="#343b45" stroke="#181c22" stroke-width="5"/>'
    ]
    for x in range(32, 240, 32):
        bars.append(f'<circle cx="{x}" cy="48" r="10" fill="#586373" stroke="#181c22" stroke-width="4"/>')
    return 256, 96, svg_wrap(256, 96, "\n".join(bars))


def svg_arched_window() -> tuple[int, int, str]:
    """Generate a 256x96 glazed arched window portal sprite."""
    body = """
    <rect x="8" y="20" width="240" height="56" rx="6" fill="#525a66" stroke="#252930" stroke-width="6"/>
    <rect x="28" y="32" width="200" height="32" rx="4" fill="#6cc8f5" stroke="#2d5f78" stroke-width="4"/>
    <line x1="94" y1="32" x2="94" y2="64" stroke="#2d5f78" stroke-width="4"/>
    <line x1="162" y1="32" x2="162" y2="64" stroke="#2d5f78" stroke-width="4"/>
    <line x1="28" y1="48" x2="228" y2="48" stroke="#b9e9ff" stroke-width="3" opacity="0.75"/>
    """
    return 256, 96, svg_wrap(256, 96, body)


def svg_rune_door() -> tuple[int, int, str]:
    """Generate a 256x96 cyan-inscribed rune door portal sprite."""
    body = """
    <rect x="8" y="16" width="240" height="64" rx="6" fill="#313344" stroke="#151620" stroke-width="6"/>
    <rect x="32" y="28" width="192" height="40" rx="4" fill="#232534" stroke="#4e5270" stroke-width="3"/>
    <path d="M72 48 L104 36 L128 48 L152 36 L184 48 L152 60 L128 48 L104 60 Z"
          fill="none" stroke="#38bdf8" stroke-width="5"/>
    """
    return 256, 96, svg_wrap(256, 96, body)


def svg_wooden_table() -> tuple[int, int, str]:
    """Generate a 192x128 top-down wooden table object sprite."""
    body = """
    <rect x="14" y="18" width="164" height="92" rx="6" fill="#000000" opacity="0.28"/>
    <rect x="10" y="14" width="164" height="92" rx="6" fill="#8b5a34" stroke="#3e2412" stroke-width="4"/>
    <line x1="14" y1="44" x2="170" y2="44" stroke="#623c1f" stroke-width="2.5"/>
    <line x1="14" y1="76" x2="170" y2="76" stroke="#623c1f" stroke-width="2.5"/>
    <circle cx="24" cy="28" r="3" fill="#3b4048"/>
    <circle cx="160" cy="28" r="3" fill="#3b4048"/>
    <circle cx="24" cy="92" r="3" fill="#3b4048"/>
    <circle cx="160" cy="92" r="3" fill="#3b4048"/>
    """
    return 192, 128, svg_wrap(192, 128, body)


def svg_iron_brazier() -> tuple[int, int, str]:
    """Generate a 128x128 lit iron brazier object sprite."""
    body = """
    <circle cx="64" cy="64" r="46" fill="#2f343d" stroke="#15181d" stroke-width="5"/>
    <circle cx="64" cy="64" r="34" fill="#4f2216"/>
    <circle cx="64" cy="64" r="24" fill="#d95b1e"/>
    <circle cx="60" cy="60" r="13" fill="#f5b938"/>
    <circle cx="72" cy="68" r="8" fill="#ffe98a"/>
    """
    return 128, 128, svg_wrap(128, 128, body)


def svg_stone_pillar() -> tuple[int, int, str]:
    """Generate a 128x128 round stone pillar object sprite."""
    body = """
    <circle cx="66" cy="68" r="46" fill="#000000" opacity="0.28"/>
    <circle cx="64" cy="64" r="44" fill="#7c8492" stroke="#323740" stroke-width="4"/>
    <circle cx="64" cy="64" r="32" fill="#9ba3b2" stroke="#5a616d" stroke-width="2"/>
    <circle cx="64" cy="64" r="14" fill="#b7bfce"/>
    """
    return 128, 128, svg_wrap(128, 128, body)


def svg_velvet_chair() -> tuple[int, int, str]:
    """Generate a 128x128 wooden armchair with pure red-channel colorable cushion."""
    body = """
    <rect x="24" y="24" width="84" height="86" rx="10" fill="#000000" opacity="0.26"/>
    <rect x="20" y="18" width="88" height="90" rx="10" fill="#6b4426" stroke="#331e0e" stroke-width="4"/>
    <rect x="32" y="34" width="64" height="58" rx="6" fill="#d80000" stroke="#7a0000" stroke-width="3"/>
    <rect x="38" y="40" width="52" height="44" rx="4" fill="#ff0000"/>
    <path d="M40 44 L88 44" stroke="#ff5555" stroke-width="4" stroke-linecap="round"/>
    <rect x="18" y="16" width="92" height="20" rx="6" fill="#7c502d" stroke="#331e0e" stroke-width="4"/>
    <rect x="24" y="20" width="80" height="10" rx="3" fill="#b80000"/>
    <rect x="14" y="36" width="16" height="56" rx="5" fill="#7c502d" stroke="#331e0e" stroke-width="3.5"/>
    <rect x="98" y="36" width="16" height="56" rx="5" fill="#7c502d" stroke="#331e0e" stroke-width="3.5"/>
    """
    return 128, 128, svg_wrap(128, 128, body)


def svg_heraldic_banner() -> tuple[int, int, str]:
    """Generate a 128x192 hanging banner with pure red-channel colorable cloth."""
    body = """
    <polygon points="28,34 108,34 108,152 68,182 28,152" fill="#000000" opacity="0.26"/>
    <rect x="12" y="16" width="104" height="12" rx="5" fill="#8b6628" stroke="#3d2b0d" stroke-width="3"/>
    <circle cx="12" cy="22" r="7" fill="#d4a843" stroke="#3d2b0d" stroke-width="2.5"/>
    <circle cx="116" cy="22" r="7" fill="#d4a843" stroke="#3d2b0d" stroke-width="2.5"/>
    <polygon points="24,28 104,28 104,148 64,178 24,148" fill="#cc0000" stroke="#2c241b" stroke-width="4"/>
    <polygon points="34,36 94,36 94,142 64,168 34,142" fill="#ff0000"/>
    <polygon points="54,36 74,36 74,158 64,166 54,158" fill="#ff4848"/>
    <polygon points="64,58 78,86 64,114 50,86" fill="#d4a843" stroke="#5a4010" stroke-width="2.5"/>
    """
    return 128, 192, svg_wrap(128, 192, body)


def svg_warm_torch() -> tuple[int, int, str]:
    """Generate a 128x128 radial warm torch light-cookie sprite."""
    body = """
    <defs>
      <radialGradient id="g" cx="50%" cy="50%" r="50%">
        <stop offset="0%" stop-color="#fff4c2" stop-opacity="1"/>
        <stop offset="35%" stop-color="#f5a623" stop-opacity="0.7"/>
        <stop offset="75%" stop-color="#d94e1f" stop-opacity="0.22"/>
        <stop offset="100%" stop-color="#d94e1f" stop-opacity="0"/>
      </radialGradient>
    </defs>
    <circle cx="64" cy="64" r="60" fill="url(#g)"/>
    """
    return 128, 128, svg_wrap(128, 128, body)


# -----------------------------------------------------------------------------
# pack definitions
# -----------------------------------------------------------------------------

# Synthetic .dungeondraft_pack archives built by build_assets() for visual captures.
PACKS: tuple[PackSpec, ...] = (
    PackSpec(
        filename="locus_studio.dungeondraft_pack",
        pack_json={
            "id": "locus.studio",
            "name": "Locus Studio",
            "author": "Locus Visual Suite",
            "version": "1.0",
        },
        tags={
            "tags": {
                "stone": [
                    "textures/terrain/stone_flagstone.png",
                    "textures/materials/mossy_cobble_tile.png",
                    "textures/paths/cobble_road.png",
                    "textures/walls/stone_masonry.png",
                ],
                "wood": [
                    "textures/walls/timber_wall.png",
                    "textures/portals/oak_door.png",
                    "textures/objects/wooden_table.png",
                    "textures/objects/colorable/velvet_chair.png",
                ],
                "water": ["textures/paths/river_stream.png"],
                "interior": [
                    "textures/portals/oak_door.png",
                    "textures/portals/arched_window.png",
                    "textures/objects/wooden_table.png",
                    "textures/objects/iron_brazier.png",
                    "textures/objects/colorable/velvet_chair.png",
                    "textures/objects/colorable/heraldic_banner.png",
                ],
                "outdoor": [
                    "textures/terrain/mossy_cobble.png",
                    "textures/materials/mossy_cobble_tile.png",
                    "textures/paths/cobble_road.png",
                    "textures/paths/river_stream.png",
                    "textures/portals/iron_gate.png",
                ],
            },
            "sets": {},
        },
        meta_files={
            "data/walls/timber_wall.dungeondraft_wall": json.dumps(
                {"path": "textures/walls/timber_wall.png", "type": "custom_color"}
            ).encode("utf-8"),
        },
        svgs={
            "textures/terrain/stone_flagstone.png": svg_stone_flagstone,
            "textures/terrain/mossy_cobble.png": svg_mossy_cobble,
            "textures/materials/mossy_cobble_tile.png": svg_mossy_cobble_tile,
            "textures/materials/mossy_cobble_border.png": svg_mossy_cobble_border,
            "textures/paths/cobble_road.png": svg_cobble_road,
            "textures/paths/river_stream.png": svg_river_stream,
            "textures/paths/timber_catwalk.png": svg_timber_catwalk,
            "textures/paths/wall_shadow.png": svg_wall_shadow,
            "textures/walls/stone_masonry.png": svg_stone_masonry,
            "textures/walls/stone_masonry_wall_end.png": svg_stone_masonry_end,
            "textures/walls/timber_wall.png": svg_timber_wall,
            "textures/walls/vault_wall.png": svg_vault_wall,
            "textures/portals/oak_door.png": svg_oak_door,
            "textures/portals/iron_gate.png": svg_iron_gate,
            "textures/portals/arched_window.png": svg_arched_window,
            "textures/objects/wooden_table.png": svg_wooden_table,
            "textures/objects/iron_brazier.png": svg_iron_brazier,
            "textures/objects/colorable/velvet_chair.png": svg_velvet_chair,
            "textures/objects/colorable/heraldic_banner.png": svg_heraldic_banner,
            "textures/lights/warm_torch.png": svg_warm_torch,
        },
    ),
    PackSpec(
        filename="dungeon_pack.dungeondraft_pack",
        pack_json={
            "id": "locus.dungeon",
            "name": "Dungeon Pack",
            "author": "Locus Visual Suite",
            "version": "1.0",
        },
        tags={
            "tags": {
                "dungeon": [
                    "textures/terrain/basalt_floor.png",
                    "textures/paths/lava_crack.png",
                    "textures/walls/obsidian_wall.png",
                    "textures/portals/rune_door.png",
                    "textures/objects/stone_pillar.png",
                ],
                "stone": [
                    "textures/terrain/basalt_floor.png",
                    "textures/objects/stone_pillar.png",
                ],
                "magic": [
                    "textures/paths/lava_crack.png",
                    "textures/portals/rune_door.png",
                ],
            },
            "sets": {},
        },
        meta_files={},
        svgs={
            "textures/terrain/basalt_floor.png": svg_basalt_floor,
            "textures/paths/lava_crack.png": svg_lava_crack,
            "textures/walls/obsidian_wall.png": svg_obsidian_wall,
            "textures/walls/obsidian_wall_wall_end.png": svg_obsidian_wall_end,
            "textures/portals/rune_door.png": svg_rune_door,
            "textures/objects/stone_pillar.png": svg_stone_pillar,
        },
    ),
)


# -----------------------------------------------------------------------------
# rasterization & build
# -----------------------------------------------------------------------------


def rasterize_svg(w: int, h: int, svg_src: str) -> bytes:
    """Rasterize `svg_src` to a `w`x`h` PNG byte buffer via rsvg-convert."""
    proc = subprocess.run(
        ["rsvg-convert", "-w", str(w), "-h", str(h), "-f", "png"],
        input=svg_src.encode("utf-8"),
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0 or not proc.stdout:
        err = proc.stderr.decode("utf-8", errors="replace").strip()
        raise AssetGenError(f"rsvg-convert failed: {err}")
    return proc.stdout


def script_digest() -> str:
    """Return the SHA-256 hex digest of this script for incremental stamp checks."""
    return hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


def _rasterize_all_svgs() -> dict[tuple[int, str], bytes]:
    """Rasterize every SVG across all PACKS in parallel and return {(pack_ix, rel_path): png}."""
    jobs: list[tuple[int, str, int, int, str]] = [
        (pack_ix, rel_path, *fn())
        for pack_ix, pack in enumerate(PACKS)
        for rel_path, fn in pack.svgs.items()
    ]
    rendered: dict[tuple[int, str], bytes] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 2)) as ex:
        fut_map = {
            ex.submit(rasterize_svg, w, h, svg): (pack_ix, rel_path)
            for pack_ix, rel_path, w, h, svg in jobs
        }
        for fut in concurrent.futures.as_completed(fut_map):
            rendered[fut_map[fut]] = fut.result()
    return rendered


def _write_pack(
    out_dir: Path,
    pack_ix: int,
    pack: PackSpec,
    rendered: dict[tuple[int, str], bytes],
) -> None:
    """Assemble metadata, tags, and rasterized PNGs into one atomic PCK v1 file."""
    entries: list[tuple[str, bytes]] = [
        ("pack.json", json.dumps(pack.pack_json, indent=2).encode("utf-8")),
        ("data/default.dungeondraft_tags", json.dumps(pack.tags, indent=2).encode("utf-8")),
        *sorted(pack.meta_files.items()),
        *((rel_path, rendered[(pack_ix, rel_path)]) for rel_path in sorted(pack.svgs)),
    ]
    _atomic_write_bytes(out_dir / pack.filename, make_pck_v1(entries))


def build_assets(out_dir: Path, force: bool = False) -> None:
    """Build all synthetic asset packs into `out_dir` unless the SHA-256 stamp is current."""
    stamp_path = out_dir / ".stamp"
    digest = script_digest()
    expected_packs = [out_dir / p.filename for p in PACKS]
    if (
        not force
        and stamp_path.is_file()
        and stamp_path.read_text(encoding="utf-8").strip() == digest
        and all(p.is_file() for p in expected_packs)
    ):
        return

    if not shutil.which("rsvg-convert"):
        raise AssetGenError("rsvg-convert is required to build test assets (install librsvg)")

    out_dir.mkdir(parents=True, exist_ok=True)
    rendered = _rasterize_all_svgs()
    for pack_ix, pack in enumerate(PACKS):
        _write_pack(out_dir, pack_ix, pack, rendered)
    _atomic_write_text(stamp_path, digest + "\n")


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def main() -> int:
    """Parse CLI arguments and generate synthetic test asset packs."""
    ap = argparse.ArgumentParser(description="Generate synthetic SVG test asset packs.")
    ap.add_argument(
        "out_dir",
        nargs="?",
        default="build/visual/assets",
        help="Destination directory for generated .dungeondraft_pack archives",
    )
    ap.add_argument("--force", action="store_true", help="Rebuild even if stamp matches")
    args = ap.parse_args()

    try:
        build_assets(Path(args.out_dir), force=args.force)
    except AssetGenError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
