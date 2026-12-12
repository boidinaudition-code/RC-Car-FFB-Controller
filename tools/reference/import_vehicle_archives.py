"""Import exact original vehicle exports; no generation, no Git/network writes."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import zipfile

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / "hardware" / "vehicle"
MANIFEST = BASE / "artifacts-manifest.json"

def sha(data):
    return hashlib.sha256(data).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive_v04", type=Path)
    parser.add_argument("archive_v05", type=Path)
    parser.add_argument("--apply", action="store_true", help="copy verified missing files and update inventory")
    args = parser.parse_args()
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    if manifest["schema_version"] != 2 or not manifest["archives_verified"]:
        raise ValueError("unexpected manifest")
    pending = []
    for pack, archive in zip(manifest["packs"], [args.archive_v04, args.archive_v05], strict=True):
        if sha(archive.read_bytes()) != pack["archive_sha256"]:
            raise ValueError(f"archive SHA256 mismatch: {archive}")
        expected = [n for names in pack["expected"].values() for n in names]
        if len(expected) != len(set(expected)) or set(expected) != set(pack["sha256"]):
            raise ValueError("invalid inventory")
        with zipfile.ZipFile(archive) as z:
            if z.testzip() is not None:
                raise ValueError("ZIP CRC mismatch")
            prefix = pack["archive_prefix"]
            allowed = {prefix + n for n in expected} | {prefix + "README.md"}
            members = [n for n in z.namelist() if not n.endswith("/")]
            if len(members) != len(set(members)) or set(members) != allowed:
                raise ValueError("unexpected archive members")
            for rel in expected:
                parts = PurePosixPath(rel).parts
                if PurePosixPath(rel).is_absolute() or ".." in parts or "\\" in rel:
                    raise ValueError("unsafe path")
                data = z.read(prefix + rel)
                if sha(data) != pack["sha256"][rel]:
                    raise ValueError(f"file SHA256 mismatch: {rel}")
                dest = BASE / pack["revision"] / rel
                if not dest.resolve().is_relative_to(BASE.resolve()):
                    raise ValueError("unsafe destination")
                if dest.exists():
                    if not dest.is_file() or dest.is_symlink() or dest.read_bytes() != data:
                        raise ValueError(f"refusing to overwrite differing file: {dest}")
                else:
                    pending.append((dest, data))
    print(f"Both archives verified; {len(pending)} files absent locally.")
    if not args.apply:
        return
    for dest, data in pending:
        dest.parent.mkdir(parents=True, exist_ok=True)
        with dest.open("xb") as out:
            out.write(data)
    for pack in manifest["packs"]:
        pack["published"] = pack["expected"]
    manifest["status"] = "complete_publication"
    tmp = MANIFEST.with_suffix(".json.tmp")
    tmp.write_bytes((json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8"))
    tmp.replace(MANIFEST)
    print("Exports restored exactly. Stage the files in Git, run the preflight, then review and commit.")

if __name__ == "__main__":
    main()
