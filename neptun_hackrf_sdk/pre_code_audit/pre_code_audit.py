#!/usr/bin/env python3
"""PRE-CODE AUDIT v1.0: source-level review gate, not an ELF validator."""
import argparse
import collections
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

RULES = {
    "R01_POINT_ADD": r"\b\w+\s*\+\s*(?:ui::)?Point\s*\{",
    "R02_PADDED_CHAR": r"\bchar\s+\w+\s*\[\s*\d+\s*\]\s*=\s*\"",
    "R03_SWITCH": r"\bswitch\s*\(",
    "R03_POINTER_TABLE": r"\b(?:char|void)\s*\*\s*(?:const\s+)?\w+\s*\[",
    "R04_NAV_PUSH": r"\b(?:nav\w*|navigation\w*)\s*[.>]\s*push\s*<",
    "R04_TEMPLATE_ALLOC": r"\b(?:std::)?(?:make_unique|make_shared)\s*<",
    "R05_VIRTUAL": r"\b(?:virtual|override)\b",
    "R05_HEAP": r"\b(?:chHeapAlloc|chHeapFree|malloc|calloc|realloc|free)\s*\(",
    "R05_LINKAGE": r'\bextern\s+"C"',
    "R05_CALLBACK": r"\bon_\w+\s*=\s*\[",
}
FIELDS = ("component", "sdk_toolchain", "api_evidence", "memory_lifecycle",
          "placement_review", "test_plan", "rollback")
HEX = re.compile(r"^[0-9a-f]{40}$")
ROOT = "neptun_hackrf_sdk/"

def require(ok, msg):
    if not ok:
        raise ValueError(msg)

def git(*args):
    return subprocess.check_output(["git", *args], stderr=subprocess.PIPE)

def path(value):
    require(isinstance(value, str) and value.startswith(ROOT)
            and "\\" not in value and ".." not in PurePosixPath(value).parts
            and value == str(PurePosixPath(value)), "invalid SDK-relative path")
    return value

def plan_check(p):
    require(type(p) is dict and p.get("schema") == 1, "schema 1 required")
    require(all(isinstance(p.get(k), str) and len(p[k].strip()) >= 8
                for k in FIELDS), "missing substantive plan fields")
    base = p.get("baseline")
    require(isinstance(base, str) and HEX.fullmatch(base), "exact baseline SHA required")
    require(git("rev-parse", "--verify", base+"^{commit}").decode().strip() == base,
            "baseline commit mismatch")
    require(subprocess.run(["git", "merge-base", "--is-ancestor", base, "HEAD"],
                           check=False).returncode == 0, "baseline not ancestor of HEAD")
    files = p.get("files")
    require(type(files) is list and files, "candidate file scope required")
    seen = set()
    for item in files:
        require(type(item) is dict and set(item) == {"candidate", "reference"}, "file mapping fields")
        target = path(item["candidate"])
        require(target not in seen, "duplicate candidate path")
        seen.add(target)
        if item["reference"] is not None:
            ref = path(item["reference"])
            git("cat-file", "-e", base+":"+ref)
    reviews = p.get("reviews", {})
    require(type(reviews) is dict and all(isinstance(k, str) and isinstance(v, str)
                and len(v.strip()) >= 24 for k,v in reviews.items()), "review rationale required")
    return p

def matches(source):
    found = []
    for name, pattern in RULES.items():
        for m in re.finditer(pattern, source):
            # Bind review to normalized full matching line, not just generic pattern.
            start = source.rfind("\n", 0, m.start())+1
            end = source.find("\n", m.end())
            end = len(source) if end < 0 else end
            fragment = " ".join(source[start:end].split())
            found.append((name, fragment, source.count("\n", 0, m.start())+1))
    return found

def introduced(before, after, target):
    old = collections.Counter((r,s) for r,s,_ in matches(before))
    result = []
    for rule, fragment, line in matches(after):
        key = (rule, fragment)
        if old[key]:
            old[key] -= 1
            continue
        identity = hashlib.sha256((target+"\0"+rule+"\0"+fragment).encode()).hexdigest()
        result.append({"id": identity, "rule": rule, "path": target,
                       "line": line, "fragment": fragment})
    return result

def scan(p):
    results = []
    inputs = []
    root = Path.cwd().resolve()
    for f in p["files"]:
        target = f["candidate"]
        candidate = Path(target)
        require(candidate.is_file() and candidate.resolve().is_relative_to(root)
                and not candidate.is_symlink(), "candidate file missing or unsafe: "+target)
        data = candidate.read_bytes()
        before = git("show", p["baseline"]+":"+f["reference"]) if f["reference"] else b""
        inputs.append({"path":target, "sha256":hashlib.sha256(data).hexdigest(),
                       "reference":f["reference"],
                       "reference_sha256":hashlib.sha256(before).hexdigest()})
        if candidate.suffix.lower() in (".cpp", ".hpp", ".c", ".h", ".cc", ".cxx"):
            results += introduced(before.decode("utf-8"), data.decode("utf-8"), target)
    review = p.get("reviews", {})
    for item in results:
        item["review"] = review.get(item["id"])
    unused = sorted(set(review)-{r["id"] for r in results})
    pending = sum(not r["review"] for r in results)
    return {"status":"SOURCE_REVIEW_PASS" if not pending and not unused else "REVIEW_REQUIRED",
            "baseline":p["baseline"], "component":p["component"], "inputs":inputs,
            "findings":results, "unreviewed":pending, "obsolete_reviews":unused,
            "scope":"heuristic source review only; manual pre-code review and ARM/ELF gates mandatory"}

def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("mode", choices=("plan","scan"))
    cli.add_argument("plan", type=Path)
    cli.add_argument("--report", type=Path)
    args = cli.parse_args()
    try:
        p=plan_check(json.loads(args.plan.read_text(encoding="utf-8")))
        if args.mode=="plan":
            print("PRE_CODE_PLAN_STRUCTURE_PASS: manual engineering review still required")
            return 0
        report=scan(p)
        output=json.dumps(report, ensure_ascii=False, indent=2)+"\n"
        if args.report:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            args.report.write_text(output, encoding="utf-8")
        print(output, end="")
        return int(report["status"]!="SOURCE_REVIEW_PASS")
    except (ValueError, OSError, subprocess.CalledProcessError, KeyError, TypeError) as exc:
        print("PRE_CODE_AUDIT FAIL:", exc, file=sys.stderr)
        return 1

if __name__=="__main__":
    sys.exit(main())
