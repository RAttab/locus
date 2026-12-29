#!/usr/bin/env python3
"""Verify Markdown links, anchors, doc hygiene, file coverage, and prose wrapping.

Scans every tracked/unignored Markdown file in the repository, verifies all
relative links and `#anchor` fragments resolve, checks doc/ADR index coverage in
AGENTS.md, docs/copy.md, and docs/adr/index.md, checks module-doc file coverage
for `src/<mod>/**/*.{h,c}`, validates backtick repo paths, and enforces Markdown
hygiene (single H1, balanced fences, no tabs, <= 100-col prose wrapping).

Usage:
    ./scripts/check-docs.py
"""

import re
import sys
from pathlib import Path

import algos


# -----------------------------------------------------------------------------
# config & patterns
# -----------------------------------------------------------------------------

# Repository root directory.
ROOT = Path(__file__).resolve().parent.parent
# Directory names skipped when discovering Markdown files in iter_doc_files().
SKIP_DIRS = frozenset({".git", "build", "upstream"})
# Top-level Markdown entrypoints exempt from being linked in AGENTS.md.
UNINDEXED_OK = frozenset({"AGENTS.md", "README.md"})
# Maximum column width for wrappable Markdown prose lines (docs/copy.md).
MAX_PROSE_COL = 100
# Non-local URL/anchor prefixes skipped when resolving Markdown link targets.
SKIP_LINK_PREFIXES = ("http://", "https://", "mailto:", "file://")
# Historical/roadmap docs exempted from the backtick file-existence check.
BACKTICK_PATH_SKIP_PREFIXES = ("docs/adr/",)
BACKTICK_PATH_SKIP_FILES = frozenset({"docs/todo.md", "docs/ideas.md"})

# Matches inline code spans (`...`).
INLINE_CODE_RE = re.compile(r"`([^`]*)`")
# Matches Markdown links and images: [text](target) or ![alt](target).
LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
# Matches Markdown ATX headings (#..######).
HEADING_RE = re.compile(r"^(#{1,6})\s+(.+?)(?:\s+#+)?\s*$")
# Matches opening fenced code block markers (3+ backticks or tildes).
FENCE_OPEN_RE = re.compile(r"^([`~]{3,})")
# Matches leading blockquote / list-item prefixes stripped when checking prose atoms.
PROSE_PREFIX_RE = re.compile(r"^(?:[ \t]*>[ \t]?)*[ \t]*(?:(?:[-*+]|\d+\.)[ \t]+)?")
# Matches Markdown link reference definitions: `[label]: target`.
LINK_DEF_RE = re.compile(r"^[ \t]*\[[^\]]+\]:[ \t]")
# Matches unbreakable prose atoms (links, inline code with attached punctuation, or words).
PROSE_ATOM_RE = re.compile(
    r"(?:[^\s`\[]*(?:!?\[[^\]]*\]\([^)]+\)|`[^`]+`)[^\s`\[]*)+|\S+"
)
# Matches concrete single-file repo paths inside inline code spans.
REPO_PATH_RE = re.compile(
    r"^(?:src|test|res|docs|scripts|algos)/[A-Za-z0-9_./-]+\."
    r"(?:h|c|md|html|css|js|py|sh|toml|cfg|vert|frag|comp|webp|png|ttf|otf)$"
)
# Matches brace-shorthand file references such as `bvh.{h,c}` or `path_{prep,plan}.c`.
BRACE_PATH_RE = re.compile(r"([A-Za-z0-9_./-]*)\{([^{}]+)\}([A-Za-z0-9_./-]*)")
# Matches C header/source filenames (optionally with relative directory prefixes) in module docs.
C_FILENAME_RE = re.compile(
    r"(?<![A-Za-z0-9_.-])(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.[hc](?![A-Za-z0-9_.-])"
)
# Matches HTML element id="..." attributes for Markdown -> algos/*.html#id validation.
HTML_ID_RE = re.compile(r'\bid="([^"]+)"')


# -----------------------------------------------------------------------------
# markdown scanning helpers
# -----------------------------------------------------------------------------


def iter_doc_files() -> list[Path]:
    """Return sorted Markdown files under ROOT, excluding build/git/upstream dirs."""
    files: list[Path] = []
    for path in sorted(ROOT.rglob("*.md")):
        if any(part in SKIP_DIRS for part in path.relative_to(ROOT).parts):
            continue
        files.append(path)
    return files


def gfm_slug(heading: str) -> str:
    """Convert a Markdown heading string into its GitHub-Flavored anchor slug."""
    text = re.sub(r"!?\[([^\]]*)\]\([^)]+\)", r"\1", heading)
    text = text.replace("`", "").lower()
    text = re.sub(r"[^\w\s-]", "", text)
    return re.sub(r" ", "-", text.strip())


def iter_prose_lines(lines: list[str]) -> tuple[list[tuple[int, str]], bool]:
    """Return (non-frontmatter non-fence (lineno, line) pairs, unclosed_fence)."""
    out: list[tuple[int, str]] = []
    in_frontmatter = bool(lines) and lines[0].strip() == "---"
    in_fence = False
    fence_char = ""
    fence_len = 0

    for lineno, line in enumerate(lines, 1):
        stripped = line.lstrip()
        if in_frontmatter:
            if lineno > 1 and stripped == "---":
                in_frontmatter = False
            continue
        if not in_fence:
            fm = FENCE_OPEN_RE.match(stripped)
            if fm:
                in_fence = True
                fence_char = fm.group(1)[0]
                fence_len = len(fm.group(1))
                continue
        else:
            run = len(stripped) - len(stripped.lstrip(fence_char))
            if run >= fence_len and not stripped[run:].strip():
                in_fence = False
            continue
        out.append((lineno, line))

    return out, in_fence


def collect_headings_and_hygiene(
    path: Path, prose_lines: list[tuple[int, str]], unclosed_fence: bool,
) -> tuple[set[str], list[str]]:
    """Extract GFM heading slugs and check H1 count, balanced fences, and tabs."""
    rel = path.relative_to(ROOT).as_posix()
    errors: list[str] = []
    slugs: set[str] = set()
    seen: dict[str, int] = {}
    h1_count = 0
    reported_tab = False

    if unclosed_fence:
        errors.append(f"{rel}: unclosed fenced code block")

    for lineno, line in prose_lines:
        if "\t" in line and not reported_tab:
            errors.append(f"{rel}:{lineno}: tab character in Markdown prose (use spaces)")
            reported_tab = True

        m = HEADING_RE.match(line)
        if not m:
            continue
        if len(m.group(1)) == 1:
            h1_count += 1
        base = gfm_slug(m.group(2))
        if base in seen:
            seen[base] += 1
            slugs.add(f"{base}-{seen[base]}")
        else:
            seen[base] = 0
            slugs.add(base)

    if h1_count != 1:
        errors.append(f"{rel}: expected 1 '# ' H1 title, found {h1_count}")
    return slugs, errors


def extract_links(
    path: Path, prose_lines: list[tuple[int, str]],
) -> list[tuple[int, str, Path, str]]:
    """Extract (lineno, raw_target, resolved_path, fragment) for local links."""
    links: list[tuple[int, str, Path, str]] = []
    for lineno, line in prose_lines:
        cleaned = INLINE_CODE_RE.sub("", line)
        for match in LINK_RE.finditer(cleaned):
            parts = match.group(1).strip().split()
            if not parts:
                continue
            raw_target = parts[0]
            if raw_target.startswith(SKIP_LINK_PREFIXES):
                continue
            target_path, _, fragment = raw_target.partition("#")
            if target_path and any(ch in target_path for ch in "<>*"):
                continue
            resolved = path.resolve() if not target_path else (path.parent / target_path).resolve()
            links.append((lineno, raw_target, resolved, fragment))
    return links


def check_line_wrap(path: Path, prose_lines: list[tuple[int, str]]) -> list[str]:
    """Flag wrappable Markdown prose lines exceeding MAX_PROSE_COL."""
    errors: list[str] = []
    rel = path.relative_to(ROOT).as_posix()

    for lineno, line in prose_lines:
        stripped = line.lstrip()
        if (
            not stripped
            or stripped.startswith(("|", "#", "<!--", "<"))
            or LINK_DEF_RE.match(line)
            or len(line) <= MAX_PROSE_COL
        ):
            continue

        body = PROSE_PREFIX_RE.sub("", line)
        if len(PROSE_ATOM_RE.findall(body)) <= 1:
            continue

        errors.append(
            f"{rel}:{lineno}: line length {len(line)} > {MAX_PROSE_COL} (wrap prose)"
        )
    return errors


def check_backtick_paths(path: Path, prose_lines: list[tuple[int, str]]) -> list[str]:
    """Verify concrete repo file paths inside inline code spans exist on disk."""
    rel = path.relative_to(ROOT).as_posix()
    if rel in BACKTICK_PATH_SKIP_FILES or rel.startswith(BACKTICK_PATH_SKIP_PREFIXES):
        return []

    errors: list[str] = []
    for lineno, line in prose_lines:
        for m in INLINE_CODE_RE.finditer(line):
            tok = m.group(1).strip()
            if REPO_PATH_RE.match(tok) and not (ROOT / tok).exists():
                errors.append(f"{rel}:{lineno}: stale file path -> `{tok}`")
    return errors


def _expand_doc_paths(text: str, mod: str) -> tuple[set[str], set[str]]:
    """Return (mod-relative paths, bare basenames) of C files mentioned in a module doc."""
    rels: set[str] = set()
    names: set[str] = set()
    src_prefix = f"src/{mod}/"
    mod_prefix = f"{mod}/"

    def _record(raw: str) -> None:
        p = raw.lstrip("./")
        if p.startswith(src_prefix):
            p = p[len(src_prefix):]
        elif p.startswith(mod_prefix):
            p = p[len(mod_prefix):]
        if "/" in p:
            rels.add(p)
        names.add(Path(p).name)

    for hit in C_FILENAME_RE.findall(text):
        _record(hit)
    for m in BRACE_PATH_RE.finditer(text):
        pre, mid, suf = m.group(1), m.group(2), m.group(3)
        for part in mid.split(","):
            expanded = pre + part.strip() + suf
            if expanded.endswith((".h", ".c")):
                _record(expanded)
    return rels, names


def _check_module_file_coverage(errors: list[str]) -> None:
    """Verify every non-vendor `src/<mod>/**/*.{h,c}` is documented in `src/<mod>.md`."""
    for md in sorted((ROOT / "src").glob("*.md")):
        mod_dir = ROOT / "src" / md.stem
        if not mod_dir.is_dir():
            continue
        doc_texts = md.read_text(encoding="utf-8")
        for sub_md in sorted(mod_dir.rglob("*.md")):
            doc_texts += "\n" + sub_md.read_text(encoding="utf-8")
        rels, names = _expand_doc_paths(doc_texts, md.stem)

        src_files = [
            f for f in sorted(mod_dir.rglob("*"))
            if f.suffix in (".h", ".c") and "glad" not in f.parts
        ]
        name_counts: dict[str, int] = {}
        for src_f in src_files:
            name_counts[src_f.name] = name_counts.get(src_f.name, 0) + 1

        for src_f in src_files:
            rel_from_mod = src_f.relative_to(mod_dir).as_posix()
            covered = (
                rel_from_mod in rels
                if name_counts[src_f.name] > 1
                else (rel_from_mod in rels or src_f.name in names)
            )
            if not covered:
                rel_md = md.relative_to(ROOT).as_posix()
                rel_src = src_f.relative_to(ROOT).as_posix()
                errors.append(
                    f"{rel_md}: undocumented source file -> {rel_src} "
                    "(add to module file table)"
                )


def _check_index_coverage(
    files: list[Path],
    links_by_file: dict[Path, set[Path]],
    errors: list[str],
) -> None:
    """Verify every doc/ADR is linked from AGENTS.md, docs/copy.md, or docs/adr/index.md."""
    agents_links = links_by_file.get((ROOT / "AGENTS.md").resolve(), set())
    copy_links = links_by_file.get((ROOT / "docs/copy.md").resolve(), set())
    adr_index = (ROOT / "docs/adr/index.md").resolve()
    adr_links = links_by_file.get(adr_index, set())

    for path in files:
        rel = path.relative_to(ROOT).as_posix()
        resolved = path.resolve()
        if rel.startswith("docs/adr/") and resolved != adr_index:
            if resolved not in adr_links:
                errors.append(
                    f"docs/adr/index.md: unindexed ADR -> {rel} "
                    "(add to docs/adr/index.md)"
                )
            continue
        if rel not in UNINDEXED_OK and resolved not in agents_links:
            errors.append(
                f"AGENTS.md: unindexed doc -> {rel} "
                "(add to AGENTS.md and update .agents/skills/sync-docs/SKILL.md)"
            )
        if rel.startswith("docs/") and resolved not in copy_links:
            errors.append(
                f"docs/copy.md: unindexed doc -> {rel} "
                "(add to docs/copy.md Document Map and .agents/skills/sync-docs/SKILL.md)"
            )


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def main() -> int:
    """Validate Markdown links, anchors, hygiene, file coverage, and algos guides."""
    files = iter_doc_files()
    errors: list[str] = []
    links_by_file: dict[Path, set[Path]] = {}
    parsed_links: list[tuple[Path, int, str, Path, str]] = []
    headings_by_file: dict[Path, set[str]] = {}
    html_ids_cache: dict[Path, set[str]] = {}

    for path in files:
        lines = path.read_text(encoding="utf-8").splitlines()
        prose_lines, unclosed_fence = iter_prose_lines(lines)

        slugs, hygiene_errs = collect_headings_and_hygiene(path, prose_lines, unclosed_fence)
        headings_by_file[path.resolve()] = slugs
        errors.extend(hygiene_errs)
        errors.extend(check_line_wrap(path, prose_lines))
        errors.extend(check_backtick_paths(path, prose_lines))

        resolved_targets: set[Path] = set()
        for lineno, raw_target, resolved, fragment in extract_links(path, prose_lines):
            resolved_targets.add(resolved)
            parsed_links.append((path, lineno, raw_target, resolved, fragment))
        links_by_file[path.resolve()] = resolved_targets

    for src_path, lineno, raw_target, resolved, fragment in parsed_links:
        rel = src_path.relative_to(ROOT).as_posix()
        if not resolved.exists():
            errors.append(f"{rel}:{lineno}: broken link -> {raw_target}")
            continue
        if not fragment:
            continue
        if resolved.suffix == ".md":
            target_slugs = headings_by_file.get(resolved, set())
            if fragment not in target_slugs:
                errors.append(f"{rel}:{lineno}: broken anchor -> {raw_target}")
        elif resolved.suffix == ".html":
            ids = html_ids_cache.get(resolved)
            if ids is None:
                ids = set(HTML_ID_RE.findall(resolved.read_text(encoding="utf-8")))
                html_ids_cache[resolved] = ids
            if fragment not in ids:
                errors.append(f"{rel}:{lineno}: broken HTML anchor -> {raw_target}")

    _check_index_coverage(files, links_by_file, errors)
    _check_module_file_coverage(errors)
    errors.extend(algos.check_algos())

    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        print(f"check-docs: {len(errors)} error(s) across {len(files)} files", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
