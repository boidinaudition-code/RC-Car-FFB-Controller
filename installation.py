"""G29 V11. Vérifie la station S3, le D1 et leur appairage. Écrit les seules zones à mettre à jour."""
from contextlib import ExitStack
from datetime import datetime
import hashlib
import os
from pathlib import Path
import struct
import time
import zlib

import esptool
from esptool import bin_image, cmds
from serial.tools import list_ports

import controle_image


BASE = Path(__file__).resolve().parent
SHA_D1 = '08fde480e209daf7ed19a8c2b07fd6b1e27dceb206fbd0e93b4be8a114af0136'
SHA_S3 = '05a92c9aad0fb46391d91f38cfb4d21f8c200bd6c00af3416bc7bc190a4d7e1f'
# La V5.2 mettait à jour le D1 seul. La station gardait le firmware V5.
D1_V5 = (289936, '4a053fe996e3698b00d67a9232406b9bc2a59ae3c04d7db23319e497252d72a9')
D1_V51 = (290416, 'ea2c9eed21c4b3aaa5d348c3c19c9cde3d00f3bc8da4343531efda1ce536eb52')
D1_V52 = (290416, '52052b7401c1f3e77d94d27731035e710861b1d7c2ea3707e66e578e4211d57b')
S3_V5 = (848512, '5119c71655f0a8430fb948ee016e594764f30e302235adf7a2dfbbc65608c781')
# La V4 est reconnue uniquement dans les sauvegardes réalisées par le banc V5.
D1_V4 = (288256, 'aebbe0020798b8aba8425bb5129aa225ab31dceb64957bb1c6263b2289dcf33d')
S3_V4 = (848096, '42ebe9b2af429296bafd55972eb922cd2389ee85fa4605eac96e38deb555fe76')
# Le D1 des kits V10 et V10.1 utilise déjà le même contrat radio.
D1_COMPATIBLE = (279440, 'f35803984474d5c645dbfee1af6fa2f92c30f8ecd60805002483999ef65ed752')
D1_CONNUS = (
    D1_COMPATIBLE,
    (294784, '758cde5a26043241adc76c4db91011d63f51bcbec47a09d6354c3f444470db94'),  # V7 et V8
    (290032, 'e8c1fc935a17ce72f614c1377a15d487a6e1aa0acd4971eb5599f195ad8ea40b'),  # V6
    D1_V5, D1_V51, D1_V52,
)
# La V11 fournie en archive avant publication utilise les mêmes commandes.
S3_V11_KIT = (877856, '4a0b0da2a5253cff177fbc7d629c9147cc078df8acae7ed80adb8f58012be5da')
S3_CONNUS = (
    S3_V11_KIT,
    (874208, 'd538e21073358ff9e73c2741ee6f7c8a0096e12444a2e73c05519a29cdb383b8'),  # V8
    (863984, 'a499c6c4cb74b08d4fb26b2a763bd03c08b19592f5460727f176ce8999ce6829'),  # V7
    (852176, 'bf9f3aa9ac59987e4f0ba01adbe5b2d67111283da2dfaaac16fa8397fe904b57'),  # V6
    S3_V5,
)
LIMITE = 0x49000
SECTEUR = controle_image.SECTOR
PAIRE_D1 = 0x48000
TABLE = 0x8000
FACTORY = 0x10000
CAPACITE = 16 * 1024 * 1024


def _sha(data):
    return hashlib.sha256(data).hexdigest()


def _images():
    d1 = (BASE / "images" / "D1.bin").read_bytes()
    s3 = (BASE / "images" / "S3.bin").read_bytes()
    if _sha(d1) != SHA_D1 or _sha(s3) != SHA_S3:
        raise RuntimeError("Image différente de la référence. Extrais de nouveau le ZIP complet.")
    controle_image.verify(d1, report=False)
    if controle_image.sector_end(len(d1)) > PAIRE_D1:
        raise RuntimeError("L’application D1 dépasse la zone réservée au programme.")
    if s3[32:36] != b"\x32\x54\xcd\xab" or s3[80:112].split(b"\0", 1)[0] != b"station-s3":
        raise RuntimeError("S3.bin doit être l’application ESP-IDF seule.")
    app = bin_image.LoadFirmwareImage("esp32s3", s3)
    if (app.chip_id != 9 or not app.append_digest or app.data_length + 32 != len(s3)
            or app.calc_digest != app.stored_digest or app.calculate_checksum() != app.checksum):
        raise RuntimeError("Image de la station S3 non conforme.")
    return d1, s3, app


def ports():
    return {p.device: (p.vid, p.pid, p.serial_number, p.location) for p in list_ports.comports()}


def _ajout(avant, consigne):
    input(consigne + " Après détection par Windows, appuie sur Entrée. ")
    for _ in range(12):
        apres = ports()
        if not avant.items() <= apres.items():
            raise RuntimeError("Un autre port a changé. Laisse les autres câbles en place et recommence.")
        nouveaux = apres.keys() - avant.keys()
        if len(nouveaux) == 1:
            return nouveaux.pop(), apres
        if nouveaux:
            break
        time.sleep(0.5)
    raise RuntimeError("Il faut un seul nouveau port COM. Vérifie le câble USB de données.")


def detecter_ports():
    input("Débranche les câbles USB du D1 et de la station, puis appuie sur Entrée. ")
    d, actuels = _ajout(ports(), "Branche le D1 mini Pro en USB.")
    s, _ = _ajout(actuels, "Laisse le D1 branché et connecte la station sur USB-UART.")
    return d, s


def secteur_paire(data, mode=0):
    """Les deux cartes relisent le même enregistrement au démarrage."""
    if (not isinstance(data, bytes) or len(data) != 45 or not 1 <= data[12] <= 11
            or not any(data[:6]) or not any(data[6:12]) or (data[0] | data[6]) & 1
            or data[:6] == data[6:12] or not any(data[13:29]) or not any(data[29:])
            or data[13:29] == data[29:]):
        raise RuntimeError("Fichier d’appairage invalide.")
    if not isinstance(mode, int) or mode not in (0, 1):
        raise RuntimeError("Mode invalide. Aucune écriture.")
    entete = b"RC6PAIR1" + data + bytes([mode]) + bytes(6)
    return (entete + struct.pack("<I", zlib.crc32(entete))).ljust(SECTEUR, b"\xff")


def _ouvrir(pile, port, cible, app=None):
    print(f"Vérification de la carte {cible} sur {port}…")
    chip = pile.enter_context(cmds.detect_chip(port=port, baud=115200))
    if chip.CHIP_NAME != cible:
        raise RuntimeError(f"{port} contient une puce {chip.CHIP_NAME}. Il faut une {cible}.")
    if cible == "ESP32-S3":
        if (chip.secure_download_mode or chip.get_secure_boot_enabled()
                or chip.get_flash_encryption_enabled()):
            raise RuntimeError("Station protégée. Installation impossible avec ce kit.")
        if chip.uses_usb_otg() or chip.uses_usb_jtag_serial():
            raise RuntimeError("Utilise la prise USB-UART de la station et laisse la prise USB native libre.")
        if app.max_rev_full and not (app.max_rev_full == 65535 and not app.min_rev_full and app.min_rev):
            ok = app.min_rev_full <= chip.get_chip_revision() <= app.max_rev_full
        else:
            ok = chip.get_major_chip_version() >= app.min_rev
        if not ok:
            raise RuntimeError("Révision de la station incompatible avec cette application.")
    mac = bytes(chip.read_mac() or ())
    if len(mac) != 6 or not any(mac) or mac[0] & 1:
        raise RuntimeError(f"Adresse MAC invalide sur {port}.")
    esp = cmds.run_stub(chip)
    if not esp.IS_STUB:
        raise RuntimeError(f"Chargeur en RAM indisponible sur {port}.")
    if cible == "ESP32-S3":
        esp.change_baud(460800)
    cmds.attach_flash(esp)
    if cmds.detect_flash_size(esp) != "16MB":
        raise RuntimeError(f"Il faut une carte de 16 Mo sur {port}.")
    return esp, mac


def _factory(table, taille):
    """Accepte la table ESP-IDF à application unique, sans OTA ni chevauchement."""
    if len(table) != SECTEUR:
        raise RuntimeError("Table de partitions S3 incomplète.")
    zones = []
    capacite = None
    for pos in range(0, 0xC00, 32):
        entree = table[pos:pos + 32]
        if entree[:16] == b"\xeb\xeb" + b"\xff" * 14:
            if (entree[16:] != hashlib.md5(table[:pos]).digest()
                    or table[pos + 32:] != b"\xff" * (SECTEUR - pos - 32)):
                raise RuntimeError("Contrôle de la table de partitions S3 incorrect.")
            break
        magic, typ, sous_type, debut, n, _, flags = struct.unpack("<HBBII16sI", entree)
        fin = debut + n
        if (magic != 0x50AA or debut < TABLE + SECTEUR or fin > CAPACITE
                or debut % SECTEUR or not n or n % SECTEUR
                or any(debut < b and a < fin for a, b in zones)):
            raise RuntimeError("Table de partitions S3 incompatible.")
        zones.append((debut, fin))
        if typ == 0:
            if sous_type or debut != FACTORY or flags or capacite is not None:
                raise RuntimeError("Il faut une seule application factory S3 à 0x10000.")
            capacite = n
        if typ == 1 and sous_type == 0:
            raise RuntimeError("La station utilise une table OTA incompatible.")
    else:
        raise RuntimeError("Table de partitions S3 sans contrôle MD5.")
    if not capacite or controle_image.sector_end(taille) > capacite - SECTEUR:
        raise RuntimeError("Partition factory S3 absente ou trop petite.")
    return capacite


def _lire(esp, adresse, taille):
    data = cmds.read_flash(esp, adresse, taille)
    if not data or len(data) != taille:
        raise RuntimeError(f"Lecture incomplète à {adresse:#x}.")
    return data


def _sauver(dossier, nom, data):
    fichier = dossier / nom
    with fichier.open("xb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    if fichier.read_bytes() != data:
        raise RuntimeError("Sauvegarde locale incorrecte. Aucune écriture sur les cartes.")
    with fichier.with_suffix(".sha256").open("x", encoding="ascii") as f:
        f.write(f"{_sha(data)}  {nom}\n")
        f.flush()
        os.fsync(f.fileno())


def _correspond(image, reference):
    taille, empreinte = reference
    return len(image) >= taille and _sha(image[:taille]) == empreinte


def _sauvegarde_v5(nom, position, bloc):
    """Les kits V5 copiaient la fin de la zone programme avant toute mise à jour."""
    racine = Path(os.environ["LOCALAPPDATA"]) / "Rustler-G29" / "Sauvegardes"
    fichier = "D1-0x00000.bin" if nom == "D1" else "Station-S3-0x10000.bin"
    references = (D1_V4, D1_V5, D1_V51) if nom == "D1" else (S3_V4,)
    for chemin in sorted(racine.glob("*/" + fichier), reverse=True):
        try:
            controle = chemin.with_suffix(".sha256")
            if chemin.stat().st_size != position + SECTEUR or controle.stat().st_size > 160:
                continue
            copie = chemin.read_bytes()
            if (copie[position:] == bloc
                    and controle.read_text(encoding="ascii").split() == [_sha(copie), fichier]
                    and any(_correspond(copie, ref) for ref in references)):
                return True
        except (OSError, UnicodeError):
            continue
    return False


def _zones_v52(d1, s3, position_s3, secteurs):
    """N’accepte un reliquat que sur la combinaison exacte du banc V5.2."""
    if not (_correspond(d1, D1_V52) and _correspond(s3, S3_V5)):
        return set()
    print("Banc V5.2 reconnu (D1 V5.2, station V5). Passage direct à la V11.")
    zones = set()
    for nom, image, pos in (("D1", d1, PAIRE_D1), ("S3", s3, position_s3)):
        bloc = image[pos:pos + SECTEUR]
        if bloc in secteurs or bloc in (bytes(SECTEUR), b"\xff" * SECTEUR):
            continue
        if b"RC6PAIR1" in bloc or bloc.startswith(b"RC6") or bloc[3:8] == b"PAIR1":
            raise RuntimeError(f"[{nom}-PAIRE] Secteur occupé par une paire différente ou endommagée. "
                               "Vérifie le fichier d’origine. Aucune écriture.")
        if not _sauvegarde_v5(nom, pos, bloc):
            raise RuntimeError(f"[{nom}-HISTORIQUE] Secteur occupé sans sauvegarde V5 correspondante. "
                               r"Vérifie %LOCALAPPDATA%\Rustler-G29\Sauvegardes. Aucune écriture.")
        zones.add(nom)
        print(f"{nom} — les 4 096 octets correspondent à une sauvegarde antérieure au mode autonome.")
    return zones


def _controle(ancien, emplacement, cible, connus, secteurs, nom, zones_v52=()):
    """Sépare l'image identifiée et le secteur privé, avant tout enregistrement."""
    if ancien.startswith(cible):
        programme = None
    else:
        programme = next((ancien[:n] for n, sha in connus
                          if n > 0 and controle_image.sector_end(n) <= emplacement
                          and _sha(ancien[:n]) == sha), None)
        if programme is None:
            raise RuntimeError(f"Programme {nom} non reconnu. Aucune écriture. Consulte README.md.")
    bloc = ancien[emplacement:emplacement + SECTEUR]
    # Le profil à l’octet 53 n’est retenu que si toute la paire correspond,
    # y compris le CRC et le remplissage du secteur.
    if nom in zones_v52 or bloc in (b"\xff" * SECTEUR, bytes(SECTEUR)):
        return programme, None
    if bloc not in secteurs:
        raise RuntimeError(f"Secteur d’appairage {nom} déjà occupé ou différent. Aucune écriture.")
    return programme, secteurs.index(bloc)


def profil():
    print("Le profil du XL-5 doit correspondre au choix ci-dessous.")
    print("Le logiciel ne peut ni le lire ni le modifier sur le variateur.")
    print("  1   Sport   •   palette gauche pour la marche arrière, droite pour la marche avant")
    print("  2   Race    •   marche avant seule, frein proportionnel")
    choix = input("Choisis 1 ou 2 puis appuie sur Entrée. ").strip()
    if choix == "1":
        print("Sport    •    Après une marche avant, une seule pression continue permet de freiner.")
        print("Les appuis suivants sont inhibés. À l’arrêt, tire la palette gauche puis accélère pour reculer.")
        return 1
    if choix == "2":
        print("Race    •    Marche avant seule. Le XL-5 doit être réglé sur le profil 2.")
        return 0
    raise RuntimeError("Profil non choisi. Aucune écriture. Relance G29.cmd et choisis 1 ou 2.")


def _mode_actuel(mode_d, mode_s):
    profils = {mode_d, mode_s} - {None}
    if len(profils) == 1:
        mode = profils.pop()
        print("Profil XL-5 conservé sur les cartes — " + ("Sport (1)." if mode else "Race (2)."))
        return mode
    if profils:
        print("Les profils du D1 et de la station diffèrent. Choisis celui du XL-5.")
    return profil()


def _ecrire(esp, adresse, data):
    cmds.write_flash(esp, [(adresse, data)], flash_mode="keep", flash_freq="keep",
                     flash_size="keep", erase_all=False)


def _ecrire_programme(esp, base, avant, emplacement, image):
    fin = controle_image.sector_end(len(image))
    if not image or fin > emplacement or emplacement + SECTEUR > len(avant):
        raise RuntimeError("Zone réservée à l’appairage. Aucune écriture.")
    _ecrire(esp, base, image)
    apres = _lire(esp, base, len(avant))
    # esptool peut compléter le dernier secteur. Tout le reste est immuable.
    if not apres.startswith(image) or apres[fin:] != avant[fin:]:
        raise RuntimeError("Échec du contrôle du programme.")
    return apres


def _installer_s3(esp, base, avant, emplacement, image, secteur):
    """Parcours V10 ou V10.1 ↔ V11. Aucun accès en écriture au secteur privé."""
    if esp.CHIP_NAME != "ESP32-S3" or base != FACTORY or emplacement != len(avant) - SECTEUR:
        raise RuntimeError("Écriture hors de la zone application de la station interdite.")
    if secteur != avant[emplacement:]:
        raise RuntimeError("Zone réservée à l’appairage. Aucune écriture.")
    _ecrire_programme(esp, base, avant, emplacement, image)


def _installer(esp, base, avant, emplacement, image, secteur, programme, ecrire_paire):
    if programme is not None:
        avant = _ecrire_programme(esp, base, avant, emplacement, image)
    if ecrire_paire:
        attendu = bytearray(avant)
        _ecrire(esp, base + emplacement, secteur)
        attendu[emplacement:emplacement + SECTEUR] = secteur
        if _lire(esp, base, len(avant)) != attendu:
            raise RuntimeError("Échec du contrôle de l’appairage.")


def installer(port_d, port_s, data, mode=None):
    """Vérifie les deux cartes avant écriture. La paire reste en RAM sur le PC."""
    if esptool.__version__ != "5.1.0":
        raise RuntimeError("Ce kit nécessite esptool 5.1.0.")
    if mode is not None and (type(mode) is not int or mode not in (0, 1)):
        raise RuntimeError("Mode invalide. Aucune écriture.")
    secteurs = (secteur_paire(data, 0), secteur_paire(data, 1))
    d1, s3, app = _images()
    presents = ports()
    if port_d == port_s or port_d not in presents or port_s not in presents:
        raise RuntimeError("Ports absents ou identiques. Relance G29.cmd et tape P.")
    with ExitStack() as pile:
        d, mac_d = _ouvrir(pile, port_d, "ESP8266")
        s, mac_s = _ouvrir(pile, port_s, "ESP32-S3", app)
        if mac_s + mac_d != data[:12]:
            raise RuntimeError("Ces cartes ne correspondent pas au fichier d’appairage. Aucune écriture.")
        table = _lire(s, TABLE, SECTEUR)
        capacite = _factory(table, len(s3))
        paire_s3 = capacite - SECTEUR
        print("Lecture des programmes du D1 et de la station. Laisse les câbles branchés.")
        ancien_d = _lire(d, 0, LIMITE + SECTEUR)
        ancien_s = _lire(s, FACTORY, capacite)
        zones = _zones_v52(ancien_d, ancien_s, paire_s3, secteurs)
        prog_d, mode_d = _controle(ancien_d, PAIRE_D1, d1, D1_CONNUS, secteurs, "D1", zones)
        if prog_d is not None and _correspond(prog_d, D1_COMPATIBLE):
            prog_d = None  # Garder le programme lors d’un changement Sport/Race.
        prog_s, mode_s = _controle(ancien_s, paire_s3, s3, S3_CONNUS, secteurs, "S3", zones)
        if prog_s is not None and _correspond(prog_s, S3_V11_KIT):
            prog_s = None
        if mode is None:
            mode = _mode_actuel(mode_d, mode_s)
        secteur = secteurs[mode]
        donnees_d, donnees_s = mode_d != mode, mode_s != mode
        changement = any((prog_d, donnees_d, prog_s, donnees_s))
        if not prog_d and not donnees_d:
            print("D1 et appairage vérifiés. Aucune écriture sur le D1.")
        if not prog_s and not donnees_s:
            print("Station S3 V11 et appairage vérifiés. Aucune écriture sur la station.")
        if prog_d or prog_s:
            dossier = (Path(os.environ["LOCALAPPDATA"]) / "Rustler-G29" / "Sauvegardes"
                       / datetime.now().strftime("%Y%m%d_%H%M%S_%f"))
            dossier.mkdir(parents=True)
            # Sauvegarder exclusivement les binaires identifiés. Ne jamais
            # inclure le secteur d’appairage ni les espaces hors programme.
            if prog_d:
                _sauver(dossier, "D1-0x00000.bin", prog_d)
            if prog_s:
                _sauver(dossier, "Station-S3-0x10000.bin", prog_s)
                _sauver(dossier, "Table-S3-0x08000.bin", table)
            if "D1" in zones:
                _sauver(dossier, "Avant-V11-D1.bin", ancien_d[PAIRE_D1:PAIRE_D1 + SECTEUR])
            if "S3" in zones:
                _sauver(dossier, "Avant-V11-S3.bin", ancien_s[paire_s3:paire_s3 + SECTEUR])
            print(f"Sauvegardes privées vérifiées dans {dossier}")
        if changement:
            if not prog_d and not prog_s:
                print("Programmes déjà installés. Seuls les réglages nécessaires seront écrits.")
            print("Profil XL-5 demandé sur les deux cartes — " + ("Sport (1)." if mode else "Race (2)."))
            if zones:
                print("Après confirmation, les anciens secteurs sauvegardés seront réutilisés pour la paire sur "
                      + " et ".join(sorted(zones)) + ".")
            print("L’appairage sera conservé en mémoire flash sur les cartes, en clair.")
            if input("Batteries débranchées (2S et éventuelle 3S vidéo), tape FLASH puis Entrée pour installer la V11. ").strip().upper() != "FLASH":
                raise RuntimeError("Installation annulée. Aucune écriture sur les cartes.")
        actuels = ports()
        if (any(actuels.get(p) != presents[p] for p in (port_d, port_s))
                or bytes(d.read_mac() or ()) != mac_d or bytes(s.read_mac() or ()) != mac_s):
            raise RuntimeError("Carte ou port modifié depuis la détection. Aucune écriture.")
        debut_params = TABLE + SECTEUR
        if prog_s or donnees_s:
            params = _lire(s, debut_params, FACTORY - debut_params)
        try:
            # Traiter les reliquats avant de changer de programme. En cas d’arrêt
            # entre deux étapes, les deux images V5 restent alors identifiables.
            if "D1" in zones:
                _installer(d, 0, ancien_d, PAIRE_D1, d1, secteur, None, True)
                ancien_d = ancien_d[:PAIRE_D1] + secteur + ancien_d[PAIRE_D1 + SECTEUR:]
                donnees_d = False
            if "S3" in zones:
                _installer(s, FACTORY, ancien_s, paire_s3, s3, secteur, None, True)
                ancien_s = ancien_s[:paire_s3] + secteur
                donnees_s = False
            if prog_s or donnees_s:
                print("Station S3 — écriture et relecture…")
                _installer(s, FACTORY, ancien_s, paire_s3, s3, secteur, prog_s, donnees_s)
                if _lire(s, debut_params, FACTORY - debut_params) != params:
                    raise RuntimeError("Modification inattendue des réglages NVS ou PHY.")
                if _lire(s, TABLE, SECTEUR) != table:
                    raise RuntimeError("Modification inattendue de la table de partitions S3.")
            if prog_d or donnees_d:
                print("D1 mini Pro — écriture et relecture…")
                _installer(d, 0, ancien_d, PAIRE_D1, d1, secteur, prog_d, donnees_d)
        except (Exception, KeyboardInterrupt):
            raise RuntimeError("Installation incomplète. Laisse les batteries débranchées et conserve les sauvegardes.") from None
        cmds.reset_chip(s, "hard-reset")
        cmds.reset_chip(d, "hard-reset")
    print("Réglage requis sur le XL-5 — " + ("Sport, profil 1." if mode else "Race, profil 2."))
    return port_d, port_s
