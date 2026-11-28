#!/usr/bin/env python3
"""Build and stage the exact Band 10 resource library module."""

import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tomllib


MODULE = Path(__file__).resolve().parents[1]
TARGET = "xiaomi-band-10-3.1.28"
MANIFEST = MODULE / "Canopus.band10.toml"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--canopus-root", required=True, type=Path)
    parser.add_argument("--cli", type=Path)
    parser.add_argument("--cc", default=os.environ.get("CC", "clang"))
    parser.add_argument("--ld", default=os.environ.get("LD", "ld.lld"))
    args = parser.parse_args()
    sdk = args.canopus_root.resolve()
    cli = args.cli.resolve() if args.cli else sdk / "target" / "debug" / (
        "canopus.exe" if os.name == "nt" else "canopus"
    )
    env = {**os.environ, "CANOPUS_ROOT": str(sdk), "CC": args.cc, "LD": args.ld}
    with MANIFEST.open("rb") as config:
        manifest = tomllib.load(config)
    package = MODULE / "dist" / f"corona-{manifest['module']['version']}-band10-preview.canopus"

    def run(*command):
        subprocess.run(command, cwd=MODULE, env=env, check=True)

    run(cli, "build", "--manifest", MANIFEST, "--target", TARGET)

    # The CLI's default relocatable link keeps one section per function.
    # The same merge script used by Corona upstream fits the device loader.
    target_build = MODULE / "build" / TARGET
    elf = target_build / "corona.elf"
    compact = target_build / "corona.compact.elf"
    obj_dir = target_build / "corona.obj"
    objects = [obj_dir / f"{index}.o" for index, _ in enumerate(manifest["build"]["sources"])]
    objects.append(obj_dir / "canopus_aeabi_mem.o")
    # Drop catalog routines only referenced by the full upstream UI.
    run(args.ld, "-r", "--gc-sections", "-T", sdk / "scripts" / "canopus_supervisor_sections.ld",
        "-T", MODULE / "scripts" / "band10-drop-unwind.ld", "-o", compact, *objects)
    data = compact.read_bytes()
    table = struct.unpack_from("<I", data, 32)[0]
    entry_size, sections = struct.unpack_from("<HH", data, 46)
    limit_header = sdk / "runtime" / "loader" / "canopus_elf32_loader.h"
    limit = int(re.search(r"^#define CANOPUS_ELF32_MAX_SECTIONS (\d+)u?$",
                          limit_header.read_text(encoding="utf-8"), re.M)[1])
    if not 0 < sections <= limit:
        raise SystemExit(f"Device ELF section limit exceeded ({sections} / {limit})")
    # SHT_INIT_ARRAY must survive collection so the module can register.
    headers = [struct.unpack_from("<IIIIII", data, table + index * entry_size)
               for index in range(sections)]
    if not any(header[1] == 14 and header[5] > 0 for header in headers):
        raise SystemExit("Corona constructor array was removed by the linker")
    print(f"Device ELF sections {sections} / {limit}", flush=True)
    run(cli, "verify", compact, "--target", TARGET, "--targets-dir", sdk / "targets")
    compact.replace(elf)
    run(cli, "package", "--manifest", MANIFEST, "--installer", "--output", package)
    run(cli, "package", "verify", package)


if __name__ == "__main__":
    main()
