"""Stage release assets from one successful main push, without building or publishing."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import zipfile


PLATFORMS = {
    "windows-x64": "Windows x64 · MSVC",
    "linux-x64": "Linux x64 · GCC",
    "macos-arm64": "macOS arm64 · Apple Clang",
}


def api(repo, path, *, binary=False):
    data = subprocess.check_output(["gh", "api", f"repos/{repo}/{path}"])
    return data if binary else json.loads(data)


def select_build(repo, commit):
    query = f"branch=main&event=push&head_sha={commit}&per_page=1"
    runs = api(repo, f"actions/workflows/build.yml/runs?{query}")["workflow_runs"]
    if not runs:
        raise ValueError(f"No main push build for {commit}. Push this commit to main first.")
    run = runs[0]
    if (run["head_sha"] != commit or run["head_branch"] != "main" or run["event"] != "push"
            or run["head_repository"]["full_name"] != repo or run["path"] != ".github/workflows/build.yml"):
        raise ValueError("Build source does not match this repository's main push")
    url = run["html_url"]
    print(f"Source build: {url} ({commit})", flush=True)
    if run["status"] != "completed" or run["conclusion"] != "success":
        raise ValueError(f"Build is {run['conclusion'] or run['status']}. Re-run Release after {url} succeeds.")

    # A single failed job may have been re-run. Use each job's latest result in this run.
    path = f"actions/runs/{run['id']}"
    jobs = api(repo, f"{path}/jobs?filter=latest&per_page=100")["jobs"]
    passed = {job["name"] for job in jobs if job["head_sha"] == commit and job["conclusion"] == "success"}
    missing = set(PLATFORMS.values()) - passed
    if missing:
        raise ValueError(f"Missing successful jobs: {sorted(missing)}")

    artifacts = api(repo, f"{path}/artifacts?per_page=100")["artifacts"]
    selected = {}
    for item in artifacts:
        name = item["name"]
        if name not in PLATFORMS:
            continue
        source = item["workflow_run"]
        if source["id"] != run["id"] or source["head_sha"] != commit or source["head_branch"] != "main":
            raise ValueError(f"Wrong artifact source: {name}")
        if item["expired"] or name in selected:
            raise ValueError(f"Expired or duplicate artifact: {name}. Re-run the main build: {url}")
        selected[name] = item
    missing = PLATFORMS.keys() - selected.keys()
    if missing:
        raise ValueError(f"Missing artifacts: {sorted(missing)}. Re-run the main build: {url}")
    return url, selected


def stage(repo, artifacts, tag, output):
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        raise ValueError(f"Invalid version tag: {tag}")
    base = f"MapPreviewer-{tag[1:]}"
    windows = f"{base}-windows-x64"
    checksums = f"{windows}-SHA256SUMS.txt"
    packages = {}
    for platform, item in artifacts.items():
        data = api(repo, f"actions/artifacts/{item['id']}/zip", binary=True)
        if item["digest"] != "sha256:" + hashlib.sha256(data).hexdigest():
            raise ValueError(f"Artifact digest mismatch: {platform}")
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            if platform == "windows-x64":
                names = [f"{windows}-setup.exe", f"{windows}-portable.zip"]
                if sorted(archive.namelist()) != sorted(names + [checksums]):
                    raise ValueError(f"Windows packages do not match {tag}: {archive.namelist()}")
                sums = archive.read(checksums).decode("ascii").splitlines()
                for name in names:
                    packages[name] = archive.read(name)
                expected = [f"{hashlib.sha256(packages[n]).hexdigest()}  {n}" for n in names]
                if sorted(sums) != sorted(expected):
                    raise ValueError("Windows package checksums do not match")
            else:
                name = f"MapPreviewer-{platform}.tar.gz"
                if archive.namelist() != [name]:
                    raise ValueError(f"Unexpected contents for {platform}: {archive.namelist()}")
                packages[f"{base}-{platform}.tar.gz"] = archive.read(name)

    # Publish only the original bytes from verified archives, never an extracted path.
    output.mkdir()
    hashes = []
    for name, data in sorted(packages.items()):
        (output / name).write_bytes(data)
        hashes.append(f"{hashlib.sha256(data).hexdigest()}  {name}\n")
    (output / "SHA256SUMS.txt").write_bytes("".join(hashes).encode("ascii"))
    print("".join(hashes), end="")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo")
    parser.add_argument("tag")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    url, artifacts = select_build(args.repo, commit)
    stage(args.repo, artifacts, args.tag, args.output)
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8") as log:
            log.write(f"Reused [main build]({url}) for `{commit}`.\n")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from error
