"""Provision a single isolated pair of ESP32-S3s outside the checkout."""
import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
HEADER = "rc_pairing_local.hpp"
DEFAULT_DIR = Path.home() / "RC-local"
MAC = r"(?:[\da-fA-F]{2}:){5}[\da-fA-F]{2}"


@dataclass(frozen=True, repr=False)
class Pair:
    station: bytes
    car: bytes
    channel: int
    pmk: bytes
    lmk: bytes


def external(path):
    out = Path(path).expanduser().resolve()
    if out == ROOT or ROOT in out.parents:
        raise ValueError("Choisir un répertoire privé hors du dépôt")
    return out


def mac(value):
    if not re.fullmatch(MAC, value):
        raise ValueError("Adresse MAC invalide, format XX:XX:XX:XX:XX:XX")
    result = bytes.fromhex(value.replace(":", ""))
    if not any(result) or result[0] & 1:
        raise ValueError("Adresse MAC unicast requise")
    return result


def read_mac(port, chip="esp32s3"):
    # esptool v4 from IDF 5.4.2. Explicit target prevents a CYD/S3 mix-up.
    # This resets the board, but neither writes flash nor runs a flasher stub.
    if not port or port.startswith(("-", "@")) or "://" in port or chip not in ("esp32s3", "esp32"):
        raise ValueError("Port série local requis")
    try:
        proc = subprocess.run([sys.executable, "-m", "esptool", "--chip", chip,
                               "--port", port, "--no-stub", "read_mac"],
                              text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              errors="replace", timeout=30, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise ValueError(f"Lecture impossible sur {port}, vérifier le câble et le mode BOOT") from exc
    # Some releases print the same address both on connect and on read_mac.
    found = {m.lower() for m in re.findall(r"(?im)^\s*MAC:\s*(" + MAC + r")\b", proc.stdout)}
    expected = r"ESP32-S3\b" if chip == "esp32s3" else r"ESP32(?:\s|-(?:D|S0|PICO|U4))"
    if proc.returncode or len(found) != 1 or not re.search(r"(?im)^Chip is " + expected, proc.stdout):
        raise ValueError(f"Lecture {chip} impossible sur {port}. Fermer les terminaux et vérifier ESP-IDF")
    return mac(found.pop())


def validate(pair):
    for addr in (pair.station, pair.car):
        mac(addr.hex(":"))
    if pair.station == pair.car:
        raise ValueError("Les deux cartes doivent être distinctes")
    if type(pair.channel) is not int or not 1 <= pair.channel <= 11:
        raise ValueError("Canal attendu de 1 à 11")
    if (any(len(key) != 16 or not any(key) for key in (pair.pmk, pair.lmk))
            or pair.pmk == pair.lmk):
        raise ValueError("Matériel d’appairage invalide")


def encode(pair):
    validate(pair)
    # A C++ aggregate initializer only. No secret is passed on a command line.
    def array(data):
        return "{" + ",".join(map(str, data)) + "}"
    rows = (array(pair.station), array(pair.car), str(pair.channel), array(pair.pmk),
            array(pair.lmk), "true")
    return ("{\n  " + ",\n  ".join(rows) + "\n}\n").encode("ascii")


def load(directory):
    path = external(directory) / HEADER
    if not path.is_file() or path.is_symlink() or path.stat().st_size > 512:
        raise ValueError("Fichier radio local manquant ou invalide")
    try:
        raw = path.read_bytes()
        fields = json.loads(raw.decode("ascii").replace("{", "[").replace("}", "]"))
        station, car, channel, pmk, lmk, attested = fields
        if not all(isinstance(v, list) for v in (station, car, pmk, lmk)):
            raise ValueError
        pair = Pair(bytes(station), bytes(car), channel, bytes(pmk), bytes(lmk))
        if attested is not True or encode(pair) != raw.replace(b"\r\n", b"\n"):
            raise ValueError
    except (ValueError, TypeError, OverflowError):
        raise ValueError("Appairage local endommagé, créer une nouvelle paire dans un dossier vide") from None
    return pair


def provision(directory, station, car, channel, isolated):
    if not isolated:
        raise ValueError("Isoler les cartes, sorties sans énergie, puis ajouter --bench-isolated")
    out = external(directory)
    dest = out / HEADER
    if dest.exists() or dest.is_symlink():
        previous = load(out)
        if (previous.station, previous.car, previous.channel) != (station, car, channel):
            raise ValueError("Identités ou canal différents. Utiliser un autre répertoire pour une nouvelle paire")
        return previous
    pair = Pair(station, car, channel, secrets.token_bytes(16), secrets.token_bytes(16))
    data = encode(pair)
    out.mkdir(mode=0o700, parents=True, exist_ok=True)
    # O_EXCL prevents replacement, including a concurrent writer or a symlink.
    with os.fdopen(os.open(dest, os.O_CREAT | os.O_WRONLY | os.O_EXCL, 0o600), "wb") as file:
        file.write(data)
        file.flush()
        os.fsync(file.fileno())
    if load(out) != pair:
        raise ValueError("Échec de relecture de l’appairage local")
    return pair


def main():
    parser = argparse.ArgumentParser(allow_abbrev=False, description="Appairage ESP-NOW local de deux S3 isolées. Les ports série redémarrent les cartes.")
    for name in ("station", "car"):
        group = parser.add_mutually_exclusive_group(required=True)
        group.add_argument(f"--{name}-port")
        group.add_argument(f"--{name}-mac")
    parser.add_argument("--channel", type=int, required=True)
    parser.add_argument("--out", type=Path, default=DEFAULT_DIR)
    parser.add_argument("--bench-isolated", action="store_true", required=True,
                        help="Confirme le banc isolé, sorties sûres, traction et 24 V débranchés")
    args = parser.parse_args()
    try:
        if args.station_port and args.station_port.casefold() == (args.car_port or "").casefold():
            raise ValueError("Choisir deux ports distincts")
        out = external(args.out)
        station = read_mac(args.station_port) if args.station_port else mac(args.station_mac)
        car = read_mac(args.car_port) if args.car_port else mac(args.car_mac)
        provision(out, station, car, args.channel, args.bench_isolated)
        print(f"Appairage local vérifié, canal {args.channel}. Conserver ce dossier privé.")
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
