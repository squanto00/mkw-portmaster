#!/usr/bin/env python3
"""Safe GitHub release checker and in-place updater for mkw-portmaster.

Preserves user data (baserom/, saves/, cache/, controls.cfg, launcher.cfg,
mkw.env, and logs). Verifies SHA-256 digest when provided by the GitHub API,
checks zip integrity, guards against zip-slip/symlinks, and replaces program
files atomically via temp file + os.replace().
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath

DEFAULT_REPO = "squanto00/mkw-portmaster"
USER_AGENT = "mkw-portmaster-updater/1.0"
STATUS_FILE = ".launcher_status.txt"

# User-owned files/directories under mkw/ that must never be overwritten.
PROTECTED_DIRS = {"baserom", "saves", "cache", ".update_tmp"}
PROTECTED_EXISTING_FILES = {
    "controls.cfg",
    "launcher.cfg",
    "mkw.env",
    "log.txt",
    "log.prev.txt",
    STATUS_FILE,
}

_VERSION_RE = re.compile(
    r"^v?(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta|rc)\.?(\d+))?$",
    re.IGNORECASE,
)
_STAGE_RANK = {"alpha": 0, "beta": 1, "rc": 2}


def parse_version(tag: str) -> tuple[int, int, int, int, int] | None:
    m = _VERSION_RE.match(tag.strip())
    if not m:
        return None
    major, minor, patch = int(m.group(1)), int(m.group(2)), int(m.group(3))
    stage = (m.group(4) or "").lower()
    if stage:
        return (major, minor, patch, _STAGE_RANK[stage], int(m.group(5)))
    return (major, minor, patch, 3, 0)


def is_newer_version(latest: str, current: str) -> bool:
    if not latest:
        return False
    if not current or current == "unknown":
        return True
    p_lat = parse_version(latest)
    p_cur = parse_version(current)
    if p_lat is not None and p_cur is not None:
        return p_lat > p_cur
    return latest.strip() != current.strip()


def read_local_version(gamedir: Path) -> str:
    vf = gamedir / "version.txt"
    try:
        text = vf.read_text(encoding="utf-8", errors="replace").strip()
        return text or "unknown"
    except OSError:
        return "unknown"


def write_status(gamedir: Path, msg: str) -> None:
    try:
        clean = " ".join(msg.splitlines()).strip()[:120]
        tmp = gamedir / (STATUS_FILE + ".tmp")
        tmp.write_text(clean + "\n", encoding="utf-8")
        os.replace(tmp, gamedir / STATUS_FILE)
    except OSError:
        pass


def fetch_bytes(url: str, dest: Path | None = None, timeout: int = 25) -> bytes:
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": USER_AGENT,
            "Accept": "application/vnd.github+json" if dest is None else "application/octet-stream",
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            if dest is None:
                return resp.read()
            with dest.open("wb") as out:
                shutil.copyfileobj(resp, out, length=65536)
            return b""
    except (urllib.error.URLError, OSError, TimeoutError) as py_err:
        curl = shutil.which("curl")
        if not curl:
            raise RuntimeError(str(py_err)) from py_err
        cmd = [curl, "-fsSL", "--max-time", str(timeout), "-A", USER_AGENT]
        if dest is None:
            cmd.extend(["-H", "Accept: application/vnd.github+json", url])
            proc = subprocess.run(cmd, capture_output=True, check=False)
            if proc.returncode != 0:
                err = proc.stderr.decode("utf-8", "replace").strip() or str(py_err)
                raise RuntimeError(err)
            return proc.stdout
        cmd.extend(["-o", str(dest), url])
        proc = subprocess.run(cmd, capture_output=True, check=False)
        if proc.returncode != 0:
            err = proc.stderr.decode("utf-8", "replace").strip() or str(py_err)
            raise RuntimeError(err)
        return b""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def safe_rel_path(name: str) -> PurePosixPath | None:
    if not name or "\\" in name or name.startswith("/"):
        return None
    p = PurePosixPath(name)
    if p.is_absolute() or any(part in ("", "..") for part in p.parts):
        return None
    return p


def is_symlink(zi: zipfile.ZipInfo) -> bool:
    mode = (zi.external_attr >> 16) & 0o170000
    return mode == 0o120000


def should_skip_mkw_member(rel: PurePosixPath, target: Path) -> bool:
    if not rel.parts:
        return True
    if rel.parts[0] in PROTECTED_DIRS:
        return True
    if len(rel.parts) == 1 and rel.parts[0] in PROTECTED_EXISTING_FILES and target.exists():
        return True
    return False


def install_zip(zip_path: Path, gamedir: Path, expected_sha256: str | None) -> int:
    actual_sha = sha256_file(zip_path)
    if expected_sha256:
        if actual_sha.lower() != expected_sha256.lower():
            raise RuntimeError(
                f"SHA-256 mismatch (expected {expected_sha256[:12]}..., got {actual_sha[:12]}...)"
            )
    else:
        print("updater: warning: release API response had no SHA-256 digest", file=sys.stderr)

    with zipfile.ZipFile(zip_path, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            raise RuntimeError(f"corrupt zip member: {bad}")

        names = set(zf.namelist())
        if "mkw/mkw" not in names:
            raise RuntimeError("zip missing mkw/mkw")

        installed = 0
        for zi in zf.infolist():
            if zi.is_dir():
                continue
            if is_symlink(zi):
                raise RuntimeError(f"refusing symlink entry in zip: {zi.filename}")
            rel = safe_rel_path(zi.filename)
            if rel is None:
                raise RuntimeError(f"unsafe zip path: {zi.filename}")

            is_exec = False
            if rel.as_posix() == "Mario Kart Wii.sh":
                parent = gamedir.parent
                if not parent.is_dir() or not os.access(parent, os.W_OK):
                    continue
                target = parent / "Mario Kart Wii.sh"
                is_exec = True
            elif rel.parts[0] == "mkw" and len(rel.parts) >= 2:
                sub = PurePosixPath(*rel.parts[1:])
                target = gamedir.joinpath(*sub.parts)
                if should_skip_mkw_member(sub, target):
                    continue
                zip_mode = (zi.external_attr >> 16) & 0o111
                if sub.as_posix() == "mkw" or sub.suffix in (".py", ".sh") or zip_mode:
                    is_exec = True
            else:
                continue

            target.parent.mkdir(parents=True, exist_ok=True)
            tmp_target = target.with_name(target.name + ".update_new")
            try:
                with zf.open(zi, "r") as src, tmp_target.open("wb") as dst:
                    shutil.copyfileobj(src, dst, length=65536)
                    dst.flush()
                    os.fsync(dst.fileno())
                os.chmod(tmp_target, 0o755 if is_exec else 0o644)
                os.replace(tmp_target, target)
                installed += 1
            finally:
                if tmp_target.exists():
                    try:
                        tmp_target.unlink()
                    except OSError:
                        pass
        return installed


def find_release_asset(release_json: dict) -> tuple[str, str | None]:
    for asset in release_json.get("assets") or []:
        if asset.get("name") == "mkw.zip":
            url = asset.get("browser_download_url") or ""
            digest = asset.get("digest") or ""
            sha = None
            if isinstance(digest, str) and digest.lower().startswith("sha256:"):
                cand = digest.split(":", 1)[1].strip()
                if len(cand) == 64 and all(c in "0123456789abcdefABCDEF" for c in cand):
                    sha = cand.lower()
            if url:
                return url, sha
    raise RuntimeError("latest release has no mkw.zip asset")


def run_updater(gamedir: Path, repo: str, api_url: str | None, do_update: bool,
                local_zip: Path | None = None, local_sha: str | None = None) -> int:
    current = read_local_version(gamedir)
    if local_zip is not None:
        count = install_zip(local_zip, gamedir, local_sha)
        new_ver = read_local_version(gamedir)
        msg = f"UPDATED TO {new_ver} ({count} FILES)"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 0

    url = api_url or f"https://api.github.com/repos/{repo}/releases/latest"
    print(f"updater: current={current}, checking {url}")
    try:
        raw = fetch_bytes(url, dest=None, timeout=20)
        release = json.loads(raw.decode("utf-8"))
    except Exception as exc:
        msg = "UPDATE CHECK FAILED (OFFLINE/API)"
        print(f"updater: {msg}: {exc}")
        write_status(gamedir, msg)
        return 2

    latest = str(release.get("tag_name") or "").strip()
    if not latest:
        msg = "UPDATE CHECK FAILED (NO TAG)"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 2

    if not is_newer_version(latest, current):
        msg = f"UP TO DATE ({current})"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 0

    if not do_update:
        msg = f"UPDATE AVAILABLE: {latest}"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 10

    try:
        asset_url, expected_sha = find_release_asset(release)
    except Exception as exc:
        msg = f"UPDATE FAILED: {exc}"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 2

    tmp_dir = gamedir / ".update_tmp"
    zip_path = tmp_dir / "mkw.zip"
    try:
        tmp_dir.mkdir(parents=True, exist_ok=True)
        print(f"updater: downloading {latest} from {asset_url}")
        fetch_bytes(asset_url, dest=zip_path, timeout=90)
        count = install_zip(zip_path, gamedir, expected_sha)
        msg = f"UPDATED TO {latest} ({count} FILES)"
        print(f"updater: {msg}")
        write_status(gamedir, msg)
        return 0
    except Exception as exc:
        msg = f"UPDATE FAILED: {str(exc)[:60]}"
        print(f"updater: {msg}: {exc}")
        write_status(gamedir, msg)
        return 2
    finally:
        if tmp_dir.exists():
            shutil.rmtree(tmp_dir, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Check/update mkw-portmaster from GitHub Releases.")
    parser.add_argument("--gamedir", default=".", help="Path to ports/mkw directory")
    parser.add_argument("--repo", default=os.environ.get("MKW_UPDATE_REPO", DEFAULT_REPO))
    parser.add_argument("--api-url", default=os.environ.get("MKW_UPDATE_API_URL"))
    parser.add_argument("--check", action="store_true", help="Only check for updates")
    parser.add_argument("--update", action="store_true", help="Download and install latest update")
    parser.add_argument("--install-zip", help="Install a local mkw.zip directly (for testing)")
    parser.add_argument("--expected-sha256", help="Expected SHA-256 hex digest for --install-zip")
    args = parser.parse_args()

    gamedir = Path(args.gamedir).resolve()
    if args.install_zip:
        return run_updater(
            gamedir,
            args.repo,
            args.api_url,
            do_update=True,
            local_zip=Path(args.install_zip).resolve(),
            local_sha=args.expected_sha256,
        )
    return run_updater(gamedir, args.repo, args.api_url, do_update=bool(args.update))


if __name__ == "__main__":
    raise SystemExit(main())
