#!/usr/bin/env python3
"""Verify relative Markdown links and doc/skill index coverage across Locus.

Scans every tracked/unignored Markdown file in the repository, verifies all
relative links resolve on disk, and checks that docs are indexed in AGENTS.md,
docs/copy.md, and docs/adr/index.md.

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
# Non-local URL/anchor prefixes skipped when resolving Markdown link targets.
SKIP_PREFIXES = ("http://", "https://", "mailto:", "file://", "#")

# Matches inline code spans stripped before link extraction so examples don't false-positive.
INLINE_CODE_RE = re.compile(r"`[^`]*`")
# Matches Markdown links and images: [text](target) or ![alt](target).
LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")


# -----------------------------------------------------------------------------
# link discovery & validation
# -----------------------------------------------------------------------------


def iter_doc_files() -> list[Path]:
    """Return sorted Markdown files under ROOT, excluding build/git/upstream dirs."""
    files: list[Path] = []
    for path in sorted(ROOT.rglob("*.md")):
        if any(part in SKIP_DIRS for part in path.relative_to(ROOT).parts):
            continue
        files.append(path)
    return files


def extract_links(path: Path) -> list[tuple[int, str, Path]]:
    """Extract (lineno, raw_target, resolved_path) for local links outside fenced code blocks."""
    links: list[tuple[int, str, Path]] = []
    in_fence = False
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if line.lstrip().startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue

        cleaned = INLINE_CODE_RE.sub("", line)
        for match in LINK_RE.finditer(cleaned):
            raw_target = match.group(1).strip().split()[0]
            if not raw_target or raw_target.startswith(SKIP_PREFIXES):
                continue
            target_path = raw_target.split("#", 1)[0]
            if not target_path or any(ch in target_path for ch in "<>*"):
                continue
            links.append((lineno, raw_target, (path.parent / target_path).resolve()))
    return links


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
    """Validate all local Markdown links and documentation index coverage."""
    files = iter_doc_files()
    errors: list[str] = []
    links_by_file: dict[Path, set[Path]] = {}

    for path in files:
        resolved_targets: set[Path] = set()
        for lineno, raw_target, resolved in extract_links(path):
            resolved_targets.add(resolved)
            if not resolved.exists():
                rel = path.relative_to(ROOT)
                errors.append(f"{rel}:{lineno}: broken link -> {raw_target}")
        links_by_file[path.resolve()] = resolved_targets

    _check_index_coverage(files, links_by_file, errors)
    errors.extend(algos.check_algos())

    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        print(f"check-docs: {len(errors)} error(s) across {len(files)} files", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
