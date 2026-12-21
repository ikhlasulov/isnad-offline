#!/usr/bin/env python3
"""Download the isnad.link app catalog and raw hadith book exports.

Raw files are placed into raw/ and are intentionally ignored by git. The
downloaded JSON is the public data used by app.isnad.link (isnad.link data).
"""
from __future__ import annotations

import json
import sys
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "raw"
LIBRARY_URL = "https://app.isnad.link/books/library.json"
BASE_URL = "https://app.isnad.link/books/"


def download(url: str, dest: Path, expected_size: int | None = None,
             attempts: int = 4) -> bool:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and (expected_size is None or dest.stat().st_size == expected_size):
        print(f"have {dest.name} ({dest.stat().st_size} bytes)")
        return True
    tmp = dest.with_suffix(dest.suffix + ".part")
    for attempt in range(1, attempts + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "isnad-offline-data/1.0"})
            with urllib.request.urlopen(request, timeout=300) as response:
                data = response.read()
            if expected_size is not None and len(data) != expected_size:
                raise RuntimeError(f"size {len(data)} != expected {expected_size}")
            tmp.write_bytes(data)
            tmp.replace(dest)
            print(f"downloaded {dest.name} ({len(data)} bytes)")
            return True
        except Exception as exc:  # noqa: BLE001
            print(f"attempt {attempt} failed for {url}: {exc}", file=sys.stderr)
            time.sleep(min(5 * attempt, 15))
    return False


def main() -> int:
    RAW.mkdir(parents=True, exist_ok=True)
    library_path = RAW / "library.json"
    tmp = library_path.with_suffix(".json.part")
    try:
        request = urllib.request.Request(LIBRARY_URL, headers={"User-Agent": "isnad-offline-data/1.0"})
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
        json.loads(data.decode("utf-8"))
        tmp.write_bytes(data)
        tmp.replace(library_path)
        print(f"downloaded library.json ({len(data)} bytes)")
    except Exception as exc:  # noqa: BLE001
        if library_path.exists():
            print(f"using existing raw/library.json ({exc})")
        else:
            print(f"cannot download library.json: {exc}", file=sys.stderr)
            return 1

    library = json.loads(library_path.read_text(encoding="utf-8"))
    books = library.get("books", [])
    if not books:
        print("library.json contains no books", file=sys.stderr)
        return 1

    failed = False
    for book in books:
        filename = book["file"]
        url = BASE_URL + filename + "?v=" + str(book.get("v", ""))
        if not download(url, RAW / filename, int(book.get("size", 0)) or None):
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
