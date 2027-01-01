"""Rustler V11. Application de l'écran ESP32 CYD, orientation 180°."""
from datetime import datetime
import hashlib
import os
from pathlib import Path
import re
import sys

import esptool
from esptool import bin_image, cmds
from serial.tools import list_ports


BASE = Path(__file__).resolve().parent
APP = 0x10000
TABLE = 0x8000
SECTOR = 0x1000
CAPACITY = 0x200000
OLD_SIZE = 276512
OLD_SHA = "e30da0fc2577a332913dccb2d4ba9db1a94d67d84f9fbd6585d84ceb6053bfc0"
OLD_VERSION = "1.7.0-cyd180"
VERSION = "1.8.0-cyd180"
SHA = "7a39b269e897610164957c588be939754a7d3077ed0d09f986a333959a94712e"
# La V11 fournie en ZIP diffère uniquement par les métadonnées de compilation.
KIT_SIZE = 1198720
KIT_SHA = "dbdc3a7248f5b5f6a308b4bd9794a616e696499de9d1b28b39ba088e09ccd17a"
# Table ESP-IDF de cet écran, 3 Kio avec son contrôle, NVS, PHY, factory unique.
TABLE_SHA = "5e71c3c890e04714daa03b21a0d23953a2dadf9fdf15eec02b886f7b6e9f8c81"
BACKUP = "CYD-0x10000.bin"
MARKER = "en-cours-CYD.txt"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def extent(n):
    return (n + SECTOR - 1) // SECTOR * SECTOR


def validate(data, version, digest):
    if (sha(data) != digest or extent(len(data)) > CAPACITY
            or data[32:36] != b"\x32\x54\xcd\xab"
            or data[48:80].split(b"\0", 1)[0] != version.encode("ascii")
            or data[80:112].split(b"\0", 1)[0] != b"dashboard_cyd"):
        raise RuntimeError(f"Image CYD {version} non reconnue. Aucune écriture.")
    app = bin_image.LoadFirmwareImage("esp32", data)
    if (app.chip_id != 0 or app.data_length + 32 != len(data) or not app.append_digest
            or app.stored_digest != app.calc_digest or app.checksum != app.calculate_checksum()):
        raise RuntimeError("Image CYD non conforme. Aucune écriture.")
    return app


def ports():
    return {p.device.upper(): (p.vid, p.pid, p.serial_number, p.location)
            for p in list_ports.comports() if re.fullmatch(r"COM\d+", p.device.upper())}


def select():
    available = ports()
    if not available:
        raise RuntimeError("Aucun port série. Vérifie le câble USB de l’écran.")
    print("Ports Windows disponibles  " + "  ".join(sorted(available)))
    default = next(iter(available)) if len(available) == 1 else ""
    prompt = f"Entrée pour {default}" if default else "saisis le numéro"
    port = input(f"Port de l’écran CYD ({prompt}, Q pour quitter) > ").strip().upper() or default
    if port == "Q":
        return None
    if port.isdigit():
        port = "COM" + port
    if port not in available:
        raise RuntimeError("Choisis un port de la liste.")
    return port


def read(esp, addr, size):
    data = cmds.read_flash(esp, addr, size, no_progress=size < APP)
    if data is None or len(data) != size:
        raise RuntimeError(f"Lecture incomplète à {addr:#x}.")
    return data


def write_file(path, data):
    with path.open("xb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    if path.read_bytes() != data:
        raise RuntimeError("Sauvegarde locale incorrecte.")


def backup(mac, data=None):
    """Conserver uniquement le programme d'origine, hors des paramètres NVS."""
    root = Path(os.environ["LOCALAPPDATA"]) / "Rustler-G29" / "Sauvegardes"
    suffix = "-V11CYD-" + sha(mac)[:16]
    checksum = f"{OLD_SHA}  {BACKUP}\n".encode("ascii")
    if data is not None:
        if len(data) != OLD_SIZE:
            raise RuntimeError("Taille de la sauvegarde CYD incorrecte.")
        validate(data, OLD_VERSION, OLD_SHA)
        folder = root / (datetime.now().strftime("%Y%m%d_%H%M%S_%f") + suffix)
        folder.mkdir(parents=True)
        path = folder / BACKUP
        write_file(path, data)
        write_file(path.with_suffix(".sha256"), checksum)
        print(f"Sauvegarde de l’écran vérifiée dans {folder}")
        return folder, data
    for folder in sorted(root.glob("*" + suffix), reverse=True):
        path = folder / BACKUP
        try:
            if path.stat().st_size != OLD_SIZE or path.with_suffix(".sha256").read_bytes() != checksum:
                continue
            data = path.read_bytes()
            if sha(data) == OLD_SHA:
                return folder, data
        except OSError:
            continue
    raise RuntimeError("Sauvegarde CYD 1.7.0-cyd180 absente ou incorrecte pour cet écran. Aucune écriture.")


def partial(folder, current, old, new):
    """Autorise une reprise seulement après le lancement d'une écriture sur ce CYD."""
    try:
        log = (folder / MARKER).read_bytes()
    except OSError:
        return False
    if log not in (SHA.encode("ascii"), OLD_SHA.encode("ascii")):
        return False
    # Une tentative de rétablissement peut elle-même avoir été interrompue.
    for pos in range(0, min(len(old), len(new)), SECTOR):
        end = min(pos + SECTOR, len(old), len(new))
        chunk = current[pos:end].rstrip(b"\xff")
        if not any(image[pos:end].startswith(chunk) for image in (old, new)):
            return False
    return True


def update(port, restore=False):
    if esptool.__version__ != "5.1.0":
        raise RuntimeError("Lance Installer-CYD.cmd pour utiliser esptool 5.1.0.")
    new = (BASE.parent / "images" / "dashboard_cyd.bin").read_bytes()
    app = validate(new, VERSION, SHA)
    if SHA == OLD_SHA:
        raise RuntimeError("Le nouveau programme est identique à l’ancien.")
    available = ports()
    if port not in available:
        raise RuntimeError("Port série indisponible.")
    print(f"Vérification de l’écran ESP32 sur {port}…")
    with cmds.detect_chip(port=port, baud=115200) as chip:
        if chip.CHIP_NAME != "ESP32":
            raise RuntimeError(f"{port} contient une puce {chip.CHIP_NAME}. Il faut le CYD ESP32 classique.")
        if chip.secure_download_mode or chip.get_secure_boot_enabled() or chip.get_flash_encryption_enabled():
            raise RuntimeError("Écran protégé. Aucune écriture.")
        mac = bytes(chip.read_mac() or ())
        if len(mac) != 6 or not any(mac) or mac[0] & 1:
            raise RuntimeError("Identité de l’écran invalide.")
        revision = chip.get_chip_revision()
        esp = cmds.run_stub(chip)
        if not esp.IS_STUB:
            raise RuntimeError("Chargeur en RAM indisponible.")
        try:
            cmds.attach_flash(esp)
            if cmds.detect_flash_size(esp) != "4MB":
                raise RuntimeError("Ce lanceur exige le CYD 4 Mo.")
            # Cette plage contient la table et les paramètres. Elle ne quitte jamais la RAM.
            params = read(esp, TABLE, APP - TABLE)
            if sha(params[:0xc00]) != TABLE_SHA:
                raise RuntimeError("Table de partitions du CYD incompatible. Aucune écriture.")
            print("Lecture du programme de l’écran. Laisse l’USB branché.")
            before = read(esp, APP, extent(max(OLD_SIZE, KIT_SIZE, len(new))) + SECTOR)
            old_present = sha(before[:OLD_SIZE]) == OLD_SHA
            new_present = before.startswith(new) or sha(before[:KIT_SIZE]) == KIT_SHA
            if (restore and old_present) or (not restore and new_present):
                print("Programme déjà présent sur l’écran. Aucune écriture.")
                return True
            if old_present:
                folder, old = backup(mac, before[:OLD_SIZE])
            else:
                try:
                    folder, old = backup(mac)
                except RuntimeError:
                    if restore:
                        raise
                    raise RuntimeError("Programme de l’écran non reconnu. Ce kit attend le CYD 1.7.0-cyd180.") from None
                if not new_present and not partial(folder, before, old, new):
                    raise RuntimeError("Programme de l’écran inconnu. Aucune écriture.")
            target, version = (old, OLD_VERSION) if restore else (new, VERSION)
            if restore:
                app = validate(target, OLD_VERSION, OLD_SHA)
            if not app.min_rev_full <= revision <= app.max_rev_full:
                raise RuntimeError("Révision de l’ESP32 incompatible.")
            confirm = "RETOUR" if restore else "FLASH"
            if input(f"Tape {confirm} pour écrire {version} sur le CYD seul > ").strip().upper() != confirm:
                print("Annulé. Aucune écriture.")
                return False
            if ports().get(port) != available[port] or bytes(esp.read_mac() or ()) != mac:
                raise RuntimeError("Le port ou l’écran a changé. Aucune écriture.")
            marker = folder / MARKER
            if not marker.exists():
                write_file(marker, sha(target).encode("ascii"))
            print("Écriture puis relecture de l’écran. Laisse l’USB branché.")
            try:
                cmds.write_flash(esp, [(APP, target)], flash_mode="keep", flash_size="keep",
                                 flash_freq="keep", erase_all=False)
                after = read(esp, APP, len(before))
                end = extent(len(target))
                if (not after.startswith(target) or after[end:] != before[end:]
                        or read(esp, TABLE, APP - TABLE) != params):
                    raise RuntimeError
                marker.unlink()
            except (Exception, KeyboardInterrupt):
                raise RuntimeError("Écriture ou vérification incomplète. Conserve la sauvegarde, "
                                   "relance Installer-CYD.cmd et reprends le transfert.") from None
        finally:
            cmds.reset_chip(esp, "hard-reset")
    print(f"CYD {version} relu et vérifié. Orientation 180°. Table, NVS et PHY inchangées.")
    return True


def main():
    print("Rustler V11  /  Écran CYD seul  /  180°\n")
    print("Hors tension, débranche le faisceau UART de la station.")
    print("Branche uniquement l’écran en USB au PC. Ferme les lecteurs série.\n")
    port = select()
    if port is None:
        return
    action = input("Entrée pour installer, RETOUR pour restaurer le CYD 1.7.0-cyd180 > ").strip().upper()
    if action not in ("", "FLASH", "RETOUR"):
        print("Annulé.")
        return
    if update(port, restore=action == "RETOUR"):
        print("Débranche l’USB de l’écran. Laisse le faisceau débranché pendant le flash de la S3.")
        print("Restaure aussi la S3 avec Installer-V11.cmd et RETOUR." if action == "RETOUR"
              else "Installe aussi la V11 sur la S3 avec Installer-V11.cmd.")
        print("Une fois les deux cartes prêtes, rebranche le faisceau hors tension.")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nOpération interrompue.")
        sys.exit(1)
    except Exception as exc:
        print(f"\nArrêt. {exc}")
        sys.exit(1)
