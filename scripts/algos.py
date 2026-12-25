#!/usr/bin/env python3
"""Author, preview, and validate Locus offline visual algorithm guides (algos/*.html).

Provides both a CLI (`check`, `preview`, `scaffold`) and an importable Python
helper module (`PALETTE`, `svg_wrap`, `arrow_marker`, `render_page`) so new
diagrams and pages share the dark theme, strict SVG XML checks, and offline
invariants without repeating boilerplate.

Usage:
    ./scripts/algos.py check [files...]
    ./scripts/algos.py preview <html_file> [out_dir]
    ./scripts/algos.py scaffold <slug> <title> [--with-code]
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from html import escape
from pathlib import Path


# -----------------------------------------------------------------------------
# config & palette
# -----------------------------------------------------------------------------

# Repository root and algos/ directory.
ROOT = Path(__file__).resolve().parent.parent
ALGOS_DIR = ROOT / "algos"

# Shared SVG font stacks matching algos/algos.css.
FONT_SANS = "ui-sans-serif, system-ui, -apple-system, Segoe UI, Roboto, sans-serif"
FONT_MONO = "ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"

# Standard XML namespace URIs exempt from the offline external-URL check.
ALLOWED_URLS = frozenset({
    "http://www.w3.org/2000/svg",
    "http://www.w3.org/1999/xlink",
    "http://www.w3.org/1998/Math/MathML",
})

# Matches inline <svg>...</svg> blocks for XML validation and PNG preview extraction.
SVG_RE = re.compile(r"<svg\b[\s\S]*?</svg>", re.IGNORECASE)
# Matches id="..." attributes on HTML elements for anchor resolution.
ID_RE = re.compile(r'\bid="([^"]+)"')
# Matches href="..." and src="..." attributes on HTML elements for local asset/link validation.
ATTR_URL_RE = re.compile(r'\b(?:href|src)="([^"]+)"')
# Matches external resource loads (script/link/img/CSS url/@import); citation <a href> is allowed.
EXTERNAL_RES_RE = re.compile(
    r"""
    <(?:script|img|iframe|source)\b[^>]*\bsrc="(https?://[^"]+)"   # external script/media src
    | <link\b[^>]*\bhref="(https?://[^"]+)"                        # external stylesheet/link href
    | url\(\s*['"]?(https?://[^'")\s]+)['"]?\s*\)                  # external CSS url(...)
    | @import\s+(?:url\(\s*)?['"](https?://[^'"]+)['"]             # external CSS @import
    """,
    re.IGNORECASE | re.VERBOSE,
)
# Matches inline <style> blocks (pages should link algos.css instead of duplicating CSS).
INLINE_STYLE_RE = re.compile(r"<style\b[^>]*>([\s\S]*?)</style>", re.IGNORECASE)
# Matches inline <script> blocks (pages should link highlight.js instead of duplicating JS).
INLINE_SCRIPT_RE = re.compile(r"<script\b(?![^>]*\bsrc=)[^>]*>([\s\S]*?)</script>", re.IGNORECASE)
# Matches an id="..." attribute on the container immediately preceding an <svg> tag.
PREV_ID_RE = re.compile(r'id="([A-Za-z0-9_-]+)"[^>]*>\s*$')


@dataclass(frozen=True, slots=True)
class Palette:
    """Dark-theme hex palette shared across algos/algos.css and SVG diagrams."""

    bg: str = "#0f131a"
    card: str = "#161c26"
    card2: str = "#1c2432"
    panel: str = "#111622"
    border: str = "#2a3345"
    text: str = "#e2e8f0"
    muted: str = "#94a3b8"
    blue: str = "#60a5fa"
    cyan: str = "#38bdf8"
    green: str = "#34d399"
    amber: str = "#fbbf24"
    orange: str = "#fb923c"
    red: str = "#ef4444"
    purple: str = "#c084fc"


# Default palette instance imported by diagram scripts.
PALETTE = Palette()


@dataclass(frozen=True, slots=True)
class NavLink:
    """One navigation chip in the sticky header (<nav> or .pages)."""

    href: str
    label: str
    active: bool = False


@dataclass(frozen=True, slots=True)
class PageSpec:
    """Structured metadata for rendering a standardized algos/*.html page."""

    title: str
    heading: str
    nav: tuple[NavLink, ...]
    body_html: str
    pages: tuple[NavLink, ...] = (NavLink("index.html", "&#x2190; Index"),)
    with_highlight: bool = False
    extra_footer_links: tuple[NavLink, ...] = ()


# -----------------------------------------------------------------------------
# authoring helpers (importable by diagram scripts)
# -----------------------------------------------------------------------------


def arrow_marker(marker_id: str, color: str) -> str:
    """Return a reusable SVG <marker> arrowhead definition."""
    return (
        f'  <marker id="{marker_id}" viewBox="0 0 10 10" refX="8.5" refY="5" '
        f'markerWidth="7" markerHeight="7" orient="auto-start-reverse">\n'
        f'    <path d="M 1 1.5 L 9 5 L 1 8.5 z" fill="{color}"/>\n'
        f"  </marker>"
    )


def svg_wrap(width: int, height: int, body: str, defs: str = "") -> str:
    """Wrap SVG markup with explicit viewBox, dark card frame, and shared font."""
    defs_block = f"<defs>\n{defs}\n</defs>\n" if defs else ""
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" '
        f'width="{width}" height="{height}" '
        f'style="font-family:{FONT_SANS}; background:{PALETTE.bg};">\n'
        f"{defs_block}"
        f'<rect x="0.5" y="0.5" width="{width - 1}" height="{height - 1}" rx="10" '
        f'fill="{PALETTE.bg}" stroke="{PALETTE.border}"/>\n'
        f"{body}\n</svg>"
    )


def render_page(spec: PageSpec) -> str:
    """Render a complete offline algos/*.html document linked to algos.css."""
    pages_html = "\n        ".join(
        f'<a href="{escape(link.href)}"'
        f'{" class=\"active\"" if link.active else ""}>{link.label}</a>'
        for link in spec.pages
    )
    nav_html = "\n      ".join(
        f'<a href="{escape(link.href)}">{link.label}</a>' for link in spec.nav
    )
    footer_extra = "".join(
        f' &#x00B7; <a href="{escape(link.href)}">{link.label}</a>'
        for link in spec.extra_footer_links
    )
    script_tag = (
        '\n<script src="highlight.js" defer></script>' if spec.with_highlight else ""
    )
    return (
        "<!DOCTYPE html>\n"
        '<html lang="en">\n'
        "<head>\n"
        '<meta charset="utf-8">\n'
        f"<title>Locus Algorithms &#x2014; {escape(spec.title)}</title>\n"
        '<link rel="stylesheet" href="algos.css">\n'
        "</head>\n"
        "<body>\n"
        '<div class="wrap">\n'
        "  <header>\n"
        '    <div class="top-row">\n'
        f"      <h1>{escape(spec.heading)}</h1>\n"
        '      <div class="pages">\n'
        f"        {pages_html}\n"
        "      </div>\n"
        "    </div>\n"
        "    <nav>\n"
        f"      {nav_html}\n"
        "    </nav>\n"
        "  </header>\n\n"
        f"{spec.body_html.rstrip()}\n\n"
        "  <footer>\n"
        '    Locus Algorithm Visual References &#x2014; <a href="index.html">Back to Index</a>'
        f"{footer_extra}\n"
        "  </footer>\n"
        "</div>"
        f"{script_tag}\n"
        "</body>\n"
        "</html>\n"
    )


def write_atomic(path: Path, text: str) -> None:
    """Write UTF-8 text atomically via a sibling temp file + os.replace()."""
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(text)
        os.replace(tmp_path, path)
    except BaseException:
        tmp_path.unlink(missing_ok=True)
        raise


# -----------------------------------------------------------------------------
# validation (`check`)
# -----------------------------------------------------------------------------


def _iter_algo_pages(paths: list[Path]) -> list[Path]:
    """Return sorted algos/*.html files (either explicit paths or all in ALGOS_DIR)."""
    if paths:
        return [p.resolve() for p in paths]
    return sorted(p.resolve() for p in ALGOS_DIR.glob("*.html"))


def _display_path(path: Path) -> str:
    """Format a path relative to ROOT when inside the repo, else as a raw path string."""
    return path.relative_to(ROOT).as_posix() if path.is_relative_to(ROOT) else str(path)


def _check_page_content(
    path: Path,
    text: str,
    ids_by_file: dict[Path, set[str]],
    errors: list[str],
) -> None:
    """Validate offline invariants, SVG XML, shared CSS/JS usage, and local links."""
    rel = _display_path(path)

    bad_ctrl = [ord(ch) for ch in text if ord(ch) < 32 and ch not in "\n\r\t"]
    if bad_ctrl:
        errors.append(f"{rel}: unexpected ASCII control character(s): {bad_ctrl[:5]}")

    for match in EXTERNAL_RES_RE.finditer(text):
        url = next(g for g in match.groups() if g is not None)
        if url not in ALLOWED_URLS:
            errors.append(f"{rel}: non-offline external resource -> {url}")

    if INLINE_STYLE_RE.search(text):
        errors.append(f"{rel}: inline <style> found (move shared rules to algos/algos.css)")

    if INLINE_SCRIPT_RE.search(text):
        errors.append(f"{rel}: inline <script> found (use algos/highlight.js)")

    for idx, svg_match in enumerate(SVG_RE.finditer(text), 1):
        try:
            ET.fromstring(svg_match.group(0))
        except ET.ParseError as exc:
            errors.append(f"{rel}: invalid XML in inline <svg> #{idx}: {exc}")

    for raw_url in ATTR_URL_RE.findall(text):
        if raw_url.startswith(("http://", "https://", "mailto:", "file://", "data:")):
            continue
        file_part, _, frag = raw_url.partition("#")
        target = (path.parent / file_part).resolve() if file_part else path
        if not target.exists():
            errors.append(f"{rel}: broken local reference -> {raw_url}")
            continue
        if frag and target in ids_by_file and frag not in ids_by_file[target]:
            errors.append(f"{rel}: broken anchor -> {raw_url} (#{frag} not found)")


def check_algos(paths: list[Path] | None = None) -> list[str]:
    """Validate algos/*.html files and return a list of human-readable error strings."""
    pages = _iter_algo_pages(paths or [])
    if not pages:
        return ["algos/: no HTML files found"]

    all_pages = _iter_algo_pages([])
    texts: dict[Path, str] = {}
    ids_by_file: dict[Path, set[str]] = {}
    read_errors: dict[Path, str] = {}
    for page in all_pages:
        try:
            content = page.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as exc:
            read_errors[page] = f"{_display_path(page)}: unable to read file: {exc}"
            continue
        texts[page] = content
        ids_by_file[page] = set(ID_RE.findall(content))

    errors: list[str] = []
    for page in pages:
        if page in read_errors:
            errors.append(read_errors[page])
            continue
        content = texts.get(page)
        if content is None:
            if not page.is_file():
                errors.append(f"{_display_path(page)}: file not found")
                continue
            try:
                content = page.read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError) as exc:
                errors.append(f"{_display_path(page)}: unable to read file: {exc}")
                continue
            ids_by_file[page] = set(ID_RE.findall(content))
        _check_page_content(page, content, ids_by_file, errors)

    # Verify every algos/*.html page is linked from algos/index.html.
    index_path = (ALGOS_DIR / "index.html").resolve()
    if index_path in texts and not paths:
        index_hrefs = set(ATTR_URL_RE.findall(texts[index_path]))
        for page in all_pages:
            if page == index_path:
                continue
            if page.name not in index_hrefs:
                errors.append(
                    f"algos/index.html: unindexed guide -> algos/{page.name}"
                )

    return errors


# -----------------------------------------------------------------------------
# svg preview (`preview`) & page scaffolding (`scaffold`)
# -----------------------------------------------------------------------------


def _extract_named_svgs(text: str) -> list[tuple[str, str]]:
    """Extract (label, svg_xml) pairs for every inline <svg> in an HTML page."""
    results: list[tuple[str, str]] = []
    used: set[str] = set()
    for idx, match in enumerate(SVG_RE.finditer(text), 1):
        prefix = text[max(0, match.start() - 160) : match.start()]
        id_match = PREV_ID_RE.search(prefix)
        base = id_match.group(1) if id_match else f"svg_{idx:02d}"
        name = base
        suffix = 2
        while name in used:
            name = f"{base}_{suffix}"
            suffix += 1
        used.add(name)
        results.append((name, match.group(0)))
    return results


def _cmd_preview(html_file: Path, out_dir: Path | None) -> int:
    """Extract inline <svg> diagrams from html_file and rasterize PNGs via rsvg-convert."""
    if not html_file.is_file():
        print(f"algos preview: file not found: {html_file}", file=sys.stderr)
        return 2

    rsvg = shutil.which("rsvg-convert")
    if rsvg is None:
        print("algos preview: rsvg-convert not found in PATH", file=sys.stderr)
        return 1

    text = html_file.read_text(encoding="utf-8")
    svgs = _extract_named_svgs(text)
    if not svgs:
        print(f"algos preview: no inline <svg> elements in {html_file}", file=sys.stderr)
        return 1

    dest = out_dir if out_dir is not None else Path(tempfile.mkdtemp(prefix="locus-algos-"))
    dest.mkdir(parents=True, exist_ok=True)

    for name, xml_src in svgs:
        svg_path = dest / f"{name}.svg"
        png_path = dest / f"{name}.png"
        write_atomic(svg_path, xml_src + "\n")
        proc = subprocess.run(
            [rsvg, "-o", str(png_path), str(svg_path)],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            print(
                f"algos preview: rsvg-convert failed for {svg_path}: {proc.stderr.strip()}",
                file=sys.stderr,
            )
            return 1
        print(png_path)
    return 0


def _cmd_scaffold(slug: str, title: str, with_code: bool) -> int:
    """Create a starter algos/<slug>.html page using the canonical dark theme."""
    if not re.fullmatch(r"[a-z0-9_]+", slug):
        print(
            f"algos scaffold: invalid slug '{slug}' (use lowercase snake_case)",
            file=sys.stderr,
        )
        return 2

    out_path = ALGOS_DIR / f"{slug}.html"
    if out_path.exists():
        print(f"algos scaffold: target already exists: {out_path}", file=sys.stderr)
        return 1

    body = (
        '  <section id="glossary">\n'
        "    <h2>Plain-English Glossary</h2>\n"
        '    <div class="intuition">\n'
        '      <div class="intuition-title">Start Here</div>\n'
        "      <p>Explain the core problem and geometric intuition before introducing symbols.</p>\n"
        "    </div>\n"
        "  </section>\n\n"
        '  <section id="overview">\n'
        "    <h2>1. Overview</h2>\n"
        '    <div class="syms">\n'
        '      <div class="syms-title">Symbol Glossary &#x2014; Section 1</div>\n'
        "      <table>\n"
        "        <tr><td><code>x</code></td><td>Define every variable before first use.</td></tr>\n"
        "      </table>\n"
        "    </div>\n"
        "  </section>"
    )
    spec = PageSpec(
        title=title,
        heading=title,
        nav=(
            NavLink("#glossary", "Glossary"),
            NavLink("#overview", "1. Overview"),
        ),
        body_html=body,
        with_highlight=with_code,
    )
    write_atomic(out_path, render_page(spec))
    print(f"Created {out_path.relative_to(ROOT)} (remember to add a card to algos/index.html)")
    return 0


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def main(argv: list[str] | None = None) -> int:
    """Dispatch CLI subcommands (`check`, `preview`, `scaffold`)."""
    parser = argparse.ArgumentParser(
        description="Author, preview, and validate Locus algos/*.html guides."
    )
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_check = sub.add_parser("check", help="Validate SVG XML, links, anchors, and offline rules")
    p_check.add_argument("files", nargs="*", type=Path, help="Optional subset of HTML files")

    p_prev = sub.add_parser("preview", help="Extract inline SVGs and render PNGs via rsvg-convert")
    p_prev.add_argument("html_file", type=Path, help="Path to an algos/*.html file")
    p_prev.add_argument("out_dir", nargs="?", type=Path, help="Output directory for SVG/PNG files")

    p_scaf = sub.add_parser("scaffold", help="Create a starter algos/<slug>.html guide")
    p_scaf.add_argument("slug", help="Lowercase snake_case filename stem (e.g. raytracing)")
    p_scaf.add_argument("title", help="Human-readable page title")
    p_scaf.add_argument("--with-code", action="store_true", help="Include highlight.js for code blocks")

    args = parser.parse_args(argv)
    if args.cmd == "check":
        errors = check_algos(args.files)
        if errors:
            for err in errors:
                print(err, file=sys.stderr)
            print(f"algos check: {len(errors)} error(s)", file=sys.stderr)
            return 1
        return 0
    if args.cmd == "preview":
        return _cmd_preview(args.html_file, args.out_dir)
    if args.cmd == "scaffold":
        return _cmd_scaffold(args.slug, args.title, args.with_code)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
