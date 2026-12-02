#!/usr/bin/env python3
"""Run isolated Linux host regressions; Windows uses WSL. No Android device needed."""
import argparse
import os
import subprocess
from common import BUILD, ROOT, write_json


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=("all", "input", "lifecycle", "ui"), default="all")
    parser.add_argument("--distribution", help="optional WSL distribution, otherwise use the WSL default")
    parser.add_argument("--wsl-user", help="WSL user on Windows; use root for input/lifecycle credential fixtures")
    args = parser.parse_args()
    if args.wsl_user and os.name != "nt":
        parser.error("--wsl-user is only available on Windows")
    prefix = []
    if os.name == "nt":
        prefix = ["wsl.exe"]
        if args.distribution:
            prefix += ["--distribution", args.distribution]
        if args.wsl_user:
            prefix += ["--user", args.wsl_user]
        prefix += ["--exec"]
        base = subprocess.check_output(prefix + ["wslpath", "-a", str(ROOT)], text=True, encoding="utf-8").strip()
    else:
        base = str(ROOT)
    logs = BUILD / "tests"
    logs.mkdir(parents=True, exist_ok=True)
    suites = ("input", "lifecycle", "ui") if args.suite == "all" else (args.suite,)
    for suite in suites:
        command = prefix + ["/bin/sh", f"{base}/tests/run_{suite}.sh", base]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
        text = result.stdout.decode("utf-8", errors="replace")
        if result.returncode:
            print(text, end="", flush=True)
        else:
            for line in text.splitlines():
                if line.startswith("PASS"):
                    print(line, flush=True)
        (logs / f"{suite}.log").write_text(text, encoding="utf-8")
        write_json(logs / f"{suite}.json", {
            "suite": suite, "returncode": result.returncode,
            "passed_groups": [line for line in text.splitlines() if line.startswith("PASS")],
            "sanitizers": ["address", "undefined"], "real_android_access": False,
        })
        if result.returncode:
            return result.returncode
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error))
