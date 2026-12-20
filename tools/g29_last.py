"""Lecture ponctuelle du dernier bilan RAM avant redémarrage de la S3.

Une fois l'essai terminé, fermer le panneau et Miniterm, garder la S3 branchée.
Depuis la racine du dépôt, exécuter python tools/g29_last.py --port COM6.
"""
import argparse
import json
import sys
import time

if __package__:
    from .g29_drive import PROFILE, PROFILE_51, PROFILE_52, sanitized_summary
else:
    from g29_drive import PROFILE, PROFILE_51, PROFILE_52, sanitized_summary


class ReadError(Exception):
    pass


def read_last(port, timeout=3.0):
    query = b"sv_status\n"
    if port.write(query) != len(query):
        raise ReadError("Envoi incomplet de la demande d’état.")
    deadline = time.monotonic() + timeout
    pending = bytearray()
    while time.monotonic() < deadline:
        pending.extend(port.read_until(b"\n", size=2048))
        if len(pending) > 2048:
            raise ReadError("Ligne série trop longue. Vérifier le port et le débit 115200.")
        if not pending.endswith(b"\n"):
            continue
        line = bytes(pending).strip()
        pending.clear()
        if b"ESP-ROM:esp32" in line or b"rst:0x" in line:
            raise ReadError("La S3 a redémarré. Le bilan précédent en mémoire est perdu.")
        if not line.startswith(b"{"):
            continue
        try:
            data = json.loads(line.decode("ascii"))
        except (ValueError, RecursionError):
            continue
        if not isinstance(data, dict) or "profile" not in data:
            continue
        if data["profile"] not in (PROFILE, PROFILE_51, PROFILE_52):
            raise ReadError("Profil incompatible. Cette lecture nécessite la V5, la V5.1 ou la V5.2.")
        result = sanitized_summary(data, data["profile"])
        if {"trial_id", "phase", "healthy", "stop_ok"} <= result.keys():
            return result
    raise ReadError("Aucun état complet reçu. Vérifier le port et la connexion de la station S3.")


def capture(serial_factory, name):
    # Le pont série peut réinitialiser la carte à l’ouverture malgré ces précautions.
    port = serial_factory(port=None, baudrate=115200, timeout=0.25, write_timeout=0.5)
    port.port = name
    port.dtr = port.rts = False
    port.open()
    try:
        return read_last(port)
    finally:
        port.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="COM6")
    args = parser.parse_args()
    try:
        from serial import Serial
    except ImportError:
        parser.error("Installer pyserial avec python -m pip install pyserial")
    try:
        result = capture(Serial, args.port)
    except ReadError as exc:
        print(exc, file=sys.stderr)
        return 1
    except (OSError, ValueError):
        print("Port série indisponible. Fermer le panneau et Miniterm puis vérifier le port.",
              file=sys.stderr)
        return 1

    print(json.dumps(result, separators=(",", ":")))
    if (result.get("output_enabled") or result["phase"] in ("before", "playing", "stopping")
            or (result.get("play_ack") and (not result.get("stop_ack") or not result["stop_ok"]))):
        print("Arrêt non confirmé. Couper le 24 V. Cet outil lit uniquement l’état.", file=sys.stderr)
        return 2
    if not result["trial_id"] or result.get("method") == "none" or result["phase"] not in ("done", "abort"):
        print("Aucun bilan moteur conservé. Un redémarrage ou une nouvelle préparation l’efface.",
              file=sys.stderr)
        return 2
    print("Copier la ligne JSON ci-dessus dans la conversation.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
