from __future__ import annotations

import argparse
import json
import zipfile
from pathlib import Path


EXTRACT_SUFFIXES = {".png", ".txt", ".ogg"}


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Extract original Beta 1.7.3 runtime assets from the provided reference pack."
    )
    parser.add_argument("--reference-dir", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path)
    return parser.parse_args()


def extract_jar_assets(jar_path: Path, output_dir: Path) -> int:
    extracted = 0
    with zipfile.ZipFile(jar_path) as jar_file:
        for member in jar_file.infolist():
            if member.is_dir():
                continue

            member_path = Path(member.filename)
            if member_path.suffix.lower() not in EXTRACT_SUFFIXES:
                continue

            target_path = output_dir / member.filename
            target_path.parent.mkdir(parents=True, exist_ok=True)
            target_path.write_bytes(jar_file.read(member))
            extracted += 1

    return extracted


def copy_sound_manifest(index_path: Path, output_dir: Path) -> Path:
    manifest = json.loads(index_path.read_text(encoding="utf-8"))
    manifest_path = output_dir / "sound_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
    return manifest_path


def main() -> int:
    args = parse_args()
    reference_dir = args.reference_dir.resolve()
    output_dir = args.output_dir.resolve()

    jar_path = reference_dir / "jars" / "minecraft.jar"
    index_path = reference_dir / "minecraft" / "game" / "assets" / "indexes" / "b1.7.json"

    if not jar_path.exists():
        raise FileNotFoundError(f"Missing reference jar: {jar_path}")
    if not index_path.exists():
        raise FileNotFoundError(f"Missing asset index: {index_path}")

    output_dir.mkdir(parents=True, exist_ok=True)
    extracted_count = extract_jar_assets(jar_path, output_dir)
    manifest_path = copy_sound_manifest(index_path, output_dir)

    summary = {
        "reference_dir": str(reference_dir),
        "jar_path": str(jar_path),
        "output_dir": str(output_dir),
        "extracted_files": extracted_count,
        "sound_manifest": str(manifest_path),
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
