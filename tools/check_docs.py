#!/usr/bin/env python3
"""Check local documentation links and the standalone AmwKit handbook inventory."""
import ast
from collections import Counter
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
GUIDE = ROOT / 'docs/app-guide'


def prose(path):
    lines = []
    fence = None
    for line in path.read_text(encoding='utf-8').splitlines():
        marker = re.match(r'^\s*(`{3,}|~{3,})', line)
        if marker:
            token = marker[1]
            if fence is None:
                fence = token
            elif token[0] == fence[0] and len(token) >= len(fence):
                fence = None
            continue
        if fence is None:
            lines.append(line)
    return '\n'.join(lines)


def anchors(body):
    found = set()
    counts = Counter()
    for line in body.splitlines():
        heading = re.match(r'^#{1,6}\s+(.+?)\s*#*$', line)
        if heading:
            label = re.sub(r'\[([^]]+)\]\([^)]+\)', r'\1', heading[1])
            slug = re.sub(r'[^\w\- ]', '', label.lower()).replace(' ', '-')
            suffix = f'-{counts[slug]}' if counts[slug] else ''
            found.add(slug + suffix)
            counts[slug] += 1
    found.update(re.findall(r'<a\s+(?:id|name)=["\']([^"\']+)', body))
    return found


def main():
    errors = []
    pages = sorted(set(ROOT.glob('*.md')) | set((ROOT / 'docs').rglob('*.md')) |
                   set((ROOT / 'tests/fixtures').glob('*.md')))
    bodies = {p.resolve(): prose(p) for p in pages}
    for page, body in bodies.items():
        for raw in re.findall(r'!?\[[^]\n]*\]\(([^)\n]+)\)', body):
            url = raw.split(' "', 1)[0].strip('<>')
            parts = urlsplit(url)
            if parts.scheme or parts.netloc:
                continue
            target = (page.parent / unquote(parts.path)).resolve() if parts.path else page
            label = f'{page.relative_to(ROOT)}: {url}'
            if not target.exists():
                errors.append(f'Missing target: {label}')
                continue
            if page.is_relative_to(GUIDE) and not target.is_relative_to(GUIDE):
                errors.append(f'Handbook link leaves delivered guide/: {label}')
            if parts.fragment and target.suffix == '.md':
                if unquote(parts.fragment) not in anchors(bodies.get(target, prose(target))):
                    errors.append(f'Missing heading: {label}')
    tree = ast.parse((ROOT / 'tools/amw_tool/generate.py').read_text())
    declared = next(ast.literal_eval(node.value) for node in tree.body
                    if isinstance(node, ast.Assign) and any(
                        isinstance(name, ast.Name) and name.id == 'GUIDE_FILES'
                        for name in node.targets))
    actual = {p.relative_to(GUIDE).as_posix() for p in GUIDE.rglob('*') if p.is_file()}
    for name in sorted(actual - set(declared)):
        errors.append(f'Handbook file omitted from GUIDE_FILES: {name}')
    for name in sorted(set(declared) - actual):
        errors.append(f'GUIDE_FILES source missing: {name}')
    if len(declared) != len(set(declared)):
        errors.append('Duplicate GUIDE_FILES entry')
    for error in errors:
        print(error)
    print(f'Checked {len(pages)} Markdown pages and {len(declared)} handbook files; '
          f'{len(errors)} error(s).')
    return bool(errors)


if __name__ == '__main__':
    raise SystemExit(main())
