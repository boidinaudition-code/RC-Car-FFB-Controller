"""Installation USB du kit G29 V11 avec contrôle des deux cartes."""
import json
import os
from pathlib import Path
import re
import sys

import installation

NOM = 'rc_pairing_local.hpp'
DOSSIER = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Rustler-G29"
CONFIG = DOSSIER / "ports-v5.json"
CONFIG_V4 = DOSSIER / "ports.json"


def lire_paire(path):
    # Format agrégat émis par tools/rc_pair.py. Lecture seule, aucun code évalué.
    try:
        if path.stat().st_size > 2048:
            raise ValueError
        text = path.read_text(encoding="utf-8-sig")
        # Accepte aussi une liste C++ de valeurs hexadécimales écrite par un autre outil.
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S).strip().removesuffix(";")
        text = re.sub(r"\b0[xX][0-9A-Fa-f]{1,2}\b", lambda m: str(int(m[0], 16)), text)
        text = re.sub(r",\s*}", "}", text)
        fields = json.loads(text.replace("{", "[").replace("}", "]"))
        station, voiture, canal, pmk, lmk, accord = fields
        if type(canal) is not int or not 1 <= canal <= 11 or accord is not True:
            raise ValueError
        for data, n in ((station, 6), (voiture, 6), (pmk, 16), (lmk, 16)):
            if (not isinstance(data, list) or len(data) != n or not any(data)
                    or any(type(v) is not int or not 0 <= v <= 255 for v in data)):
                raise ValueError
        if pmk == lmk or station == voiture or (station[0] | voiture[0]) & 1:
            raise ValueError
        return bytes(station + voiture + [canal] + pmk + lmk)
    except (OSError, ValueError, TypeError, RecursionError):
        raise RuntimeError("Appairage non reconnu. Sélectionne le fichier de cette paire au format rc_pair.py.") from None


def choisir_paire(pref):
    candidates = []
    if pref.get("fichier"):
        candidates.append(Path(pref["fichier"]))
    if os.environ.get("RC_PAIRING_DIR"):
        candidates.append(Path(os.environ["RC_PAIRING_DIR"]) / NOM)
    candidates.append(Path.home() / "RC-local" / NOM)
    for path in candidates:
        if path.is_file():
            try:
                return path, lire_paire(path)
            except RuntimeError:
                continue
    return parcourir()


def parcourir():
    import tkinter as tk
    from tkinter import filedialog
    root = tk.Tk()
    root.withdraw()
    try:
        nom = filedialog.askopenfilename(title="Appairage de la station S3 et du D1 — " + NOM,
                                         filetypes=[("Appairage ESP-NOW", NOM), ("En-tête", "*.hpp")])
    finally:
        root.destroy()
    if not nom:
        raise RuntimeError("Sélection annulée. Le fichier d’origine est inchangé.")
    return Path(nom), lire_paire(Path(nom))


def _preferences(path):
    try:
        pref = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(pref, dict) and all(isinstance(v, str) for v in pref.values()):
            return pref
    except (OSError, ValueError):
        pass
    return {}


def charger():
    pref = _preferences(CONFIG)
    if pref:
        return pref
    # Pour une ancienne configuration V4, on reprend uniquement la paire.
    ancien = _preferences(CONFIG_V4)
    return {"fichier": ancien["fichier"]} if ancien.get("fichier") else {}


def selection(pref):
    d, s = pref.get("d1"), pref.get("s3")
    presents = installation.ports()
    if d != s and d in presents and s in presents:
        print(f"D1 sur {d}    •    Station S3 sur {s}")
        cmd = input("Entrée conserve le profil XL-5, P redétecte les ports, M change Sport ou Race. ").strip().upper()
        if cmd in ("", "M"):
            return d, s, cmd == "M"
        if cmd != "P":
            raise RuntimeError("Lancement annulé.")
    print("Détection des ports USB du D1 et de la station.")
    d, s = installation.detecter_ports()
    return d, s, False


def main():
    print("Débranche la 2S et la 3S vidéo si présente, le 5 V externe du D1, les fils du moteur, le 24 V et l’USB du G29. Ferme les anciens panneaux.")
    print("Hors tension, retire le faisceau du CYD. Branche le D1 et la station S3 (USB-UART) sur le PC.")
    pref = charger()
    fichier, data = choisir_paire(pref)
    d, s, modifier = selection(pref)
    mode = installation.profil() if modifier else None
    DOSSIER.mkdir(exist_ok=True, parents=True)
    installation.installer(d, s, data, mode)
    try:
        CONFIG.write_text(json.dumps({"d1": d, "s3": s, "fichier": str(fichier)}), encoding="utf-8")
    except OSError:
        print("Ports non mémorisés. Les cartes ont bien été vérifiées.")
    print("Station S3 V11 et D1 vérifiés. Les deux cartes restent appairées sans PC.")
    print("Vérifie le CYD séparément (1.8.0-cyd180). Fixe le G29 et laisse la jante libre au démarrage.")
    print("Garde le moteur débranché pour le premier essai. Lis README.md avant d’armer.")


if __name__ == "__main__":
    try:
        main()
    except (EOFError, KeyboardInterrupt):
        sys.exit("Arrêt demandé. Débranche les batteries de la voiture.")
    except (RuntimeError, OSError, ValueError) as exc:
        sys.exit(f"Arrêt. {exc}")
    except Exception as exc:
        sys.exit(f"Arrêt ({type(exc).__name__}). Débranche les batteries et vérifie les ports USB.")
