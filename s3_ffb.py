"""Rustler V10 ou V10.1 → V11. Application de la station S3 uniquement."""
from contextlib import ExitStack
from datetime import datetime
import os
from pathlib import Path
import re
import sys

import banc
import installation as inst

ORIGINALS = {
    "0252d8ed05a0c018ce77f1f7ef3fa4a86637e67dabd3b4bcbdc1eece31ca47c8": (877424, "V10"),
    "4686a205ae351f701692a51e466f020469a7bcfaaa07625a46b815afd7c22d2c": (877808, "V10.1"),
}
ORIGIN_NAME = "Origine-S3.txt"
BACKUP_NAME = "Station-S3-0x10000.bin"
TABLE_NAME = "Table-S3-0x08000.bin"
MARKER = "en-cours-S3.txt"


def backups():
    return Path(os.environ["LOCALAPPDATA"]) / "Rustler-G29" / "Sauvegardes"


def suffix(pair):
    return "-V11S3-" + inst._sha(pair[:12])[:16]


def checked_file(folder, name):
    path = folder / name
    data = path.read_bytes()
    if path.with_suffix(".sha256").read_text(encoding="ascii").split() != [inst._sha(data), name]:
        raise ValueError
    return data


def identify(before):
    """Reconnaître le programme d’origine dans la partition, hors secteur d’appairage."""
    for digest, (size, _) in ORIGINALS.items():
        program = before[:size]
        if len(program) == size and inst._sha(program) == digest:
            return program
    return None


def original(pair, table=None):
    """Retrouver la version exacte avant la dernière migration de cette paire."""
    wanted = None
    for folder in sorted(backups().glob("*" + suffix(pair)), reverse=True):
        try:
            # L'empreinte d'origine accompagne les sauvegardes faites dans les
            # deux sens. Ne jamais substituer une autre version si la plus
            # récente est endommagée ou si la table a changé.
            digest = checked_file(folder, ORIGIN_NAME).decode("ascii")
            if digest not in ORIGINALS or (wanted is not None and digest != wanted):
                break
            wanted = digest
            saved_table = checked_file(folder, TABLE_NAME)
            if table is not None and saved_table != table:
                break
            data = checked_file(folder, BACKUP_NAME)
            if inst._sha(data) in (inst.SHA_S3, inst.S3_V11_KIT[1]):
                continue  # programme V11 sauvegardé avant un retour
            if len(data) == ORIGINALS[digest][0] and inst._sha(data) == digest:
                return data
            break
        except (OSError, ValueError):
            break
    raise RuntimeError("Sauvegarde V10 ou V10.1 absente ou incorrecte pour cette station. Aucune écriture.")


def validate(image):
    if image[32:36] != b"\x32\x54\xcd\xab" or image[80:112].split(b"\0", 1)[0] != b"station-s3":
        raise RuntimeError("L’image doit contenir l’application station-s3 seule.")
    app = inst.bin_image.LoadFirmwareImage("esp32s3", image)
    if (app.chip_id != 9 or not app.append_digest or app.data_length + 32 != len(image)
            or app.calc_digest != app.stored_digest or app.calculate_checksum() != app.checksum):
        raise RuntimeError("Image de la station S3 non conforme.")
    return app


def interrupted(pair, before, table, new, restore):
    """Reprise uniquement depuis un transfert connu et interrompu sur cette station."""
    folder = max(backups().glob("*" + suffix(pair)), default=None)
    if folder is None:
        return None
    try:
        log = (folder / MARKER).read_text(encoding="ascii")
        if checked_file(folder, TABLE_NAME) != table:
            return None
        old = original(pair, table)
        source = checked_file(folder, BACKUP_NAME)
    except (OSError, ValueError, RuntimeError):
        return None
    if source == old:
        if log != inst.SHA_S3:
            if log == inst.S3_V11_KIT[1]:
                raise RuntimeError("Reprends avec l’archive V11 qui a lancé l’écriture. Aucune écriture.")
            return None
    elif log == inst._sha(old) and inst._sha(source) in (inst.SHA_S3, inst.S3_V11_KIT[1]):
        if source != new and not restore:
            raise RuntimeError("Relance RETOUR pour finir la restauration déjà engagée. Aucune écriture.")
        new = source  # Vérifier le transfert avec l'image V11 exacte sauvegardée avant RETOUR.
    else:
        return None
    # Une reprise dans l'autre sens peut elle aussi avoir été interrompue.
    # Chaque secteur doit correspondre à un des deux programmes, éventuellement
    # interrompu en cours de secteur, ou à un secteur effacé.
    n = inst.SECTEUR
    end = min(len(old), len(new))
    for pos in range(0, end, n):
        limit = min(pos + n, end)
        data = before[pos:limit].rstrip(b"\xff")
        if not any(img[pos:limit].startswith(data) for img in (old, new)):
            return None
    return folder


def update(port, pair, restore=False):
    if inst.esptool.__version__ != "5.1.0":
        raise RuntimeError("Utilise l’environnement de G29.cmd avec esptool 5.1.0.")
    path = inst.BASE / "images" / "S3.bin"
    if not path.is_file():
        raise RuntimeError("Image S3.bin absente. Extrais le ZIP entier avant toute mise à jour.")
    new = path.read_bytes()
    if inst._sha(new) != inst.SHA_S3 or inst.SHA_S3 in ORIGINALS:
        raise RuntimeError("Image V11 non reconnue. Aucune écriture.")
    image = original(pair) if restore else new
    target = "la V11"
    if restore:
        version = ORIGINALS[inst._sha(image)][1]
        target = f"la {version} sauvegardée"
        if version == "V10":
            print("Après retour en V10, laisse le FFB désactivé. Cette version précède le correctif du ressort.")

    app = validate(image)
    sectors = tuple(inst.secteur_paire(pair, mode) for mode in (0, 1))
    ports = inst.ports()
    if port not in ports:
        raise RuntimeError("Le port de la station n’est plus disponible.")
    with ExitStack() as stack:
        chip, mac = inst._ouvrir(stack, port, "ESP32-S3", app)
        if mac != pair[:6]:
            raise RuntimeError("La station diffère de celle appairée. Aucune écriture.")
        print("Lecture de la station. Laisse la prise USB-UART branchée.")
        table = inst._lire(chip, inst.TABLE, inst.SECTEUR)
        capacity = inst._factory(table, max(len(new), inst.S3_V11_KIT[0], *(size for size, _ in ORIGINALS.values())))
        if restore and original(pair, table) != image:
            raise RuntimeError("La sauvegarde a changé. Aucune écriture.")
        offset = capacity - inst.SECTEUR
        before = inst._lire(chip, inst.FACTORY, capacity)
        sector = before[offset:]
        if sector in (bytes(inst.SECTEUR), b"\xff" * inst.SECTEUR):
            raise RuntimeError("Appairage absent. Aucune écriture.")
        if sector not in sectors:
            raise RuntimeError("Appairage S3 différent. Aucune écriture.")
        installed = new if before.startswith(new) else None
        if installed is None and inst._correspond(before[:offset], inst.S3_V11_KIT):
            installed = before[:inst.S3_V11_KIT[0]]
        if (restore and before.startswith(image)) or (not restore and installed is not None):
            print("Programme déjà présent. Aucune écriture.")
        else:
            previous = installed if restore else identify(before[:offset])
            if previous is not None:
                folder = backups() / (datetime.now().strftime("%Y%m%d_%H%M%S_%f") + suffix(pair))
                folder.mkdir(parents=True)
                inst._sauver(folder, BACKUP_NAME, previous)
                inst._sauver(folder, TABLE_NAME, table)
                origin = inst._sha(image if restore else previous)
                inst._sauver(folder, ORIGIN_NAME, origin.encode("ascii"))
                print(f"Sauvegarde vérifiée dans {folder}")
                print(f"Version d’origine de cette station  {ORIGINALS[origin][1]}")
                resumed = False
            else:
                folder = interrupted(pair, before, table, new, restore)
                if folder is None:
                    raise RuntimeError("Programme S3 non reconnu. Ce kit met à jour la V10 ou la V10.1 uniquement. Aucune écriture.")
                print(f"Transfert interrompu reconnu. Reprise avec la sauvegarde de {folder}")
                resumed = True
            print("Le profil, les réglages et l’appairage sont hors de la zone écrite.")
            token = "RETOUR" if restore else "FLASH"
            verb = "rétablir" if restore else "installer"
            if input(f"Tape {token} pour {verb} {target} sur la S3 seule > ").strip().upper() != token:
                inst.cmds.reset_chip(chip, "hard-reset")
                return False
            if inst.ports().get(port) != ports[port] or bytes(chip.read_mac() or ()) != mac:
                raise RuntimeError("La carte ou le port a changé. Aucune écriture.")
            # Compare la zone NVS et PHY en mémoire, sans la sauvegarder sur disque.
            params_start = inst.TABLE + inst.SECTEUR
            params_size = inst.FACTORY - params_start
            parameters = inst._lire(chip, params_start, params_size)
            print("Écriture puis vérification de la station. Ne débranche pas le câble USB.")
            marker = folder / MARKER
            try:
                if not resumed:
                    with marker.open("x", encoding="ascii") as f:
                        f.write(inst._sha(image))
                        f.flush()
                        os.fsync(f.fileno())
                inst._installer_s3(chip, inst.FACTORY, before, offset, image, sector)
                if inst._lire(chip, inst.TABLE, inst.SECTEUR) != table:
                    raise RuntimeError("La table de partitions a changé.")
                if inst._lire(chip, params_start, params_size) != parameters:
                    raise RuntimeError("La zone NVS ou PHY a changé.")
                marker.unlink()
            except (Exception, KeyboardInterrupt):
                raise RuntimeError("Écriture ou vérification incomplète. Laisse le moteur et le G29 débranchés, "
                                   "conserve la sauvegarde et relance Installer-V11.cmd.") from None
            print("Programme S3 relu et vérifié. Appairage, paramètres NVS et table de partitions inchangés.")
        inst.cmds.reset_chip(chip, "hard-reset")
    if restore:
        print(f"{version} restaurée sur la S3.")
    return True


def main():
    print("Rustler V11  /  Station S3 seule\n")
    print("Débranche les batteries de la voiture, le moteur, le 24 V et l’USB du G29.")
    print("Hors tension, débranche le faisceau du CYD. Relie seulement la S3 au PC par USB-UART. Ferme les lecteurs série.")
    print("V11 • mouvement automatique du G29 après calibration. Fixe le volant et laisse la jante libre.")
    print("Ce lanceur met à jour la S3 seule. Utilise Installer-CYD.cmd pour l’écran. Garde le D1 actuel.\n")
    pref = banc.charger()
    ports = inst.ports()
    if not ports:
        raise RuntimeError("Aucun port COM. Branche la station par USB-UART.")
    default = pref.get("s3", "").upper()
    if default not in ports:
        default = next(iter(ports)) if len(ports) == 1 else ""
    print("Ports Windows disponibles  " + "  ".join(sorted(ports)))
    prompt = f"Port de la station (Entrée pour {default}) > " if default else "Port de la station > "
    port = input(prompt).strip().upper() or default
    if port.isdecimal():
        port = "COM" + port
    if port not in ports or not re.fullmatch(r"COM\d+", port):
        raise RuntimeError("Port absent ou non sélectionné.")
    action = input("Entrée pour préparer la V11, RETOUR pour restaurer la version sauvegardée > ").strip().upper()
    if action not in ("", "FLASH", "RETOUR"):
        print("Opération annulée. Aucune écriture.")
        return
    if action == "RETOUR":
        print("Pour revenir au duo précédent, restaure aussi le CYD avec Installer-CYD.cmd.")
    _, pair = banc.choisir_paire(pref)
    if not update(port, pair, restore=action=="RETOUR"):
        print("Opération annulée. Aucune écriture.")
        return
    if action != "RETOUR":
        print("V11 vérifiée sur la S3.")
    print("Débranche l’USB et vérifie que les deux cartes ont reçu la mise à jour ou le retour.")
    print("Rebranche le faisceau du CYD hors tension. Au prochain démarrage du G29, laisse la jante libre.")
    print("Lance FFB-5min.cmd de ce dossier pour enregistrer un essai.")


if __name__ == "__main__":
    try:
        main()
    except (KeyboardInterrupt, EOFError):
        sys.exit("Arrêt demandé.")
    except (OSError, ValueError, RuntimeError) as exc:
        sys.exit(f"Arrêt. {exc}")
    except Exception as exc:
        sys.exit(f"Arrêt ({type(exc).__name__}). Vérifie la liaison USB-UART de la station.")
