#!/usr/bin/env python3
"""Audit every preparation hash without executing preparation or modifying the checkout."""
from pathlib import Path
import ast, re, subprocess
sdk = Path(__file__).resolve().parent
root = Path('mayhem')
wire = sdk.parent/'p06e4c2_f5a/trace_wire.hpp'
source = (sdk/'prepare_trace.py').read_text()
tree = ast.parse(source)
count = 0
for node in tree.body:
    if not isinstance(node, ast.Assert):
        continue
    line = ast.get_source_segment(source, node)
    if 'hash-object' not in line:
        continue
    test = node.test
    assert isinstance(test, ast.Compare) and len(test.comparators) == 1
    expected = ast.literal_eval(test.comparators[0])
    assert re.fullmatch(r'[0-9a-f]{40}', expected), (line, expected)
    if 'str(wire)' in line:
        args = ['git', 'hash-object', str(wire)]
    else:
        path = re.search(r"'hash-object','([^']+)'", line)
        assert path, line
        args = ['git', '-C', str(root), 'hash-object', path.group(1)]
    actual = subprocess.check_output(args, text=True).strip()
    assert actual == expected, (args, expected, actual)
    count += 1
    print('PIN PASS', expected, args[-1])
assert count == 8, count
print('F6-F2 PREPARATION PIN AUDIT PASS:', count)
