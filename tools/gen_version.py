#!/usr/bin/env python3
"""Generate version.h, version.rc, version.iss and manifest from VERSION."""
from __future__ import annotations

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--name", required=True)
    ap.add_argument("--description", default="")
    ap.add_argument("--internal", required=True)
    ap.add_argument("--exe", required=True)
    args = ap.parse_args()

    version = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise SystemExit(f"invalid VERSION: {version!r}")
    nums = [int(part) for part in version.split(".")]
    nums.append(0)
    comma = ",".join(str(n) for n in nums)
    dotted = ".".join(str(n) for n in nums)

    out = ROOT / "build" / "gen"
    out.mkdir(parents=True, exist_ok=True)

    (out / "version.h").write_text(
        "#pragma once\n"
        f'#define APP_VERSION_ASCII "{version}"\n'
        f'#define APP_VERSION L"{version}"\n'
        f"#define APP_VERSION_RC {comma}\n",
        encoding="utf-8",
    )
    (out / "version.iss").write_text(
        f'#define MyAppVersion "{version}"\n'
        f"#define MyAppVersionComma {comma}\n",
        encoding="utf-8",
    )

    manifest = (ROOT / "src" / "app.manifest").read_text(encoding="utf-8")
    manifest = re.sub(
        r'(<assemblyIdentity\b[^>]*\bversion=")[0-9.]+(")',
        rf'\g<1>{dotted}\g<2>',
        manifest,
        count=1,
    )
    (out / "gen_version.manifest").write_text(manifest, encoding="utf-8")

    rc = f'''#pragma code_page(65001)
#include <winver.h>
1 VERSIONINFO
FILEVERSION {comma}
PRODUCTVERSION {comma}
FILEOS 0x40004L
FILETYPE 0x1L
BEGIN
 BLOCK "StringFileInfo"
 BEGIN
  BLOCK "040904b0"
  BEGIN
   VALUE "CompanyName", "Ikhlasulov"
   VALUE "FileDescription", "{args.description}"
   VALUE "FileVersion", "{version}"
   VALUE "InternalName", "{args.internal}"
   VALUE "OriginalFilename", "{args.exe}"
   VALUE "ProductName", "{args.name}"
   VALUE "ProductVersion", "{version}"
  END
 END
 BLOCK "VarFileInfo"
 BEGIN
  VALUE "Translation", 0x409, 1200
 END
END
'''
    (out / "version.rc").write_text(rc, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
