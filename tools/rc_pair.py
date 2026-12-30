"""Crée hors dépôt la paire locale S3 / D1 mini Pro à partir des deux MAC STA."""
import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import secrets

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


def validate_identity(station, car, channel):
    for addr in (station, car):
        mac(addr.hex(":"))
    if station == car:
        raise ValueError("Les deux cartes doivent être distinctes")
    if type(channel) is not int or not 1 <= channel <= 11:
        raise ValueError("Canal attendu de 1 à 11")


def validate(pair):
    validate_identity(pair.station, pair.car, pair.channel)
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
        raise ValueError("Appairage local endommagé, retrouver la sauvegarde d’origine") from None
    return pair


def provision(directory, station, car, channel, isolated):
    if not isolated:
        raise ValueError("Isoler les cartes, sorties sans énergie, puis ajouter --bench-isolated")
    validate_identity(station, car, channel)
    out = external(directory)
    dest = out / HEADER
    if dest.exists() or dest.is_symlink():
        previous = load(out)
        if (previous.station, previous.car, previous.channel) != (station, car, channel):
            raise ValueError("Identités ou canal différents. Le fichier existant est conservé.")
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


def main(argv=None):
    parser = argparse.ArgumentParser(
        allow_abbrev=False,
        description="Prépare le fichier privé pour une station ESP32-S3 et un D1 mini Pro neufs. "
                    "Aucun accès série et aucune écriture sur les cartes.")
    parser.add_argument("--station-mac", required=True, help="MAC Wi-Fi STA de la station S3")
    parser.add_argument("--car-mac", required=True, help="MAC Wi-Fi STA du D1 mini Pro (ESP8266)")
    parser.add_argument("--channel", type=int, required=True, help="Canal fixe commun, de 1 à 11")
    parser.add_argument("--out", type=Path, default=DEFAULT_DIR,
                        help="Dossier privé hors du dépôt (RC-local sous le profil utilisateur par défaut)")
    parser.add_argument("--bench-isolated", action="store_true", required=True,
                        help="Confirme le banc isolé, traction, BEC et alimentation du G29 débranchés")
    args = parser.parse_args(argv)
    try:
        provision(args.out, mac(args.station_mac), mac(args.car_mac), args.channel, args.bench_isolated)
    except ValueError as exc:
        parser.error(str(exc))
    except OSError:
        parser.error("Accès impossible au dossier privé. Vérifier son emplacement et ses droits.")
    print(f"Fichier d’appairage local vérifié, canal {args.channel}. Conserver ce fichier privé.")


if __name__ == "__main__":
    main()
