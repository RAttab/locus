#!/usr/bin/env python3
"""Verify relative Markdown links and doc/skill index coverage across Locus."""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKIP_DIRS = {".git", "build", "upstream"}
UNINDEXED_OK = {"AGENTS.md", "README.md"}

LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
SKIP_PREFIXES = ("http://", "https://", "mailto:", "file://", "#")


def iter_doc_files() -> list[pathlib.Path]:
    files: list[pathlib.Path] = []
    for path in sorted(ROOT.rglob("*.md")):
        rel_parts = path.relative_to(ROOT).parts
        if any(part in SKIP_DIRS for part in rel_parts):
            continue
        files.append(path)
    return files


def extract_links(path: pathlib.Path) -> list[tuple[int, str, pathlib.Path]]:
    links: list[tuple[int, str, pathlib.Path]] = []
    in_fence = False
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if line.lstrip().startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue

        # Strip inline code spans so template examples don't false-positive.
        cleaned = re.sub(r"`[^`]*`", "", line)
        for match in LINK_RE.finditer(cleaned):
            raw_target = match.group(1).strip().split()[0]
            if not raw_target or raw_target.startswith(SKIP_PREFIXES):
                continue
            target_path = raw_target.split("#", 1)[0]
            if not target_path or any(ch in target_path for ch in "<>*"):
                continue
            resolved = (path.parent / target_path).resolve()
            links.append((lineno, raw_target, resolved))
    return links


def main() -> int:
    files = iter_doc_files()
    errors: list[str] = []
    links_by_file: dict[pathlib.Path, set[pathlib.Path]] = {}

    for path in files:
        resolved_targets: set[pathlib.Path] = set()
        for lineno, raw_target, resolved in extract_links(path):
            resolved_targets.add(resolved)
            if not resolved.exists():
                rel = path.relative_to(ROOT)
                errors.append(f"{rel}:{lineno}: broken link -> {raw_target}")
        links_by_file[path.resolve()] = resolved_targets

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

    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        print(f"check-docs: {len(errors)} error(s) across {len(files)} files", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
