"""Client local du seul profil SERVO_CAPTURE PASSIVE V1. Aucune sortie de commande servo."""
from datetime import datetime
from pathlib import Path
import time

import direction

BOOT = b'{"kind":"log","code":"BOOT","data":{"identity":"D1 SERVO_CAPTURE PASSIVE V1"}}\n'
IDS = (10, 20, 30, 40)
SECONDES = 2
POSITIONS = ("Centre le volant.", "Tourne à gauche sans forcer.",
             "Tourne à droite sans forcer.", "Reviens au centre et lâche le volant.")


def _attendre_boot(liaison):
    liaison.reset_input_buffer()
    print("Bouton STOP déverrouillé. Appuie brièvement sur RST du D1 maintenant.", flush=True)
    limite = time.monotonic() + 60
    tampon = bytearray()
    while time.monotonic() < limite:
        octet = liaison.read(1)
        if not octet:
            continue
        tampon.extend(octet)
        if len(tampon) > 1024:
            raise RuntimeError("Démarrage illisible. Vérifie le port et le firmware.")
        if octet == b"\n":
            # Le chargeur peut laisser des octets ROM avant le premier JSON.
            if tampon.endswith(BOOT) and b'{"kind":' not in tampon[:-len(BOOT)]:
                time.sleep(0.06)  # Délai de fermeture du contact NC supérieur à 30 ms.
                return
            if any(m in tampon for m in (b'{"kind":', b'PWM STOP ', b'D1 UARTDIAG ', b'PWM LOOP ')):
                raise RuntimeError("Le D1 n'annonce pas le profil passif attendu.")
            tampon.clear()
    raise RuntimeError("Aucune identité SERVO_CAPTURE reçue dans les 60 s.")


def _silence(liaison):
    if liaison.in_waiting:
        raise RuntimeError("Données série non sollicitées. Vérifie le bouton STOP et le démarrage.")


def _ligne(liaison, secondes):
    limite = time.monotonic() + secondes
    tampon = bytearray()
    while time.monotonic() < limite:
        octet = liaison.read(1)
        if not octet:
            continue
        tampon.extend(octet)
        if len(tampon) >= 512:
            raise RuntimeError("Réponse série trop longue.")
        if octet == b"\n":
            if tampon == BOOT or b'"kind":"log"' in tampon:
                raise RuntimeError("Événement du bouton STOP ou redémarrage pendant la mesure.")
            return bytes(tampon)
    raise RuntimeError("Délai dépassé ou ligne de réponse incomplète.")


def _demander(liaison, identifiant, commande, delai=2):
    _silence(liaison)
    trame = f"{identifiant} {commande}\n".encode("ascii")
    if liaison.write(trame) != len(trame):
        # Fermer une éventuelle ligne partielle avant la demande STOP.
        liaison.write(b"\n")
        raise RuntimeError("Envoi série incomplet.")
    brut = _ligne(liaison, delai)
    r = direction._decoder(brut)
    if (r["kind"] != "response" or type(r["req_id"]) is not int
            or r["req_id"] != identifiant):
        raise RuntimeError("Réponse hors séquence.")
    if r["status"] != "OK" or r["code"] != "OK":
        d = r["data"]
        cause = d.get("quality") if isinstance(d, dict) else r["code"]
        raise RuntimeError(f"Le D1 refuse la demande {identifiant} ({cause!r}).")
    _silence(liaison)
    return r["data"], brut


def _etat(liaison, identifiant, service):
    d, _ = _demander(liaison, identifiant, "status")
    attendu = {
        "mode": "SERVICE_PASSIVE" if service else "PASSIVE_IDLE",
        "isolation_attested": service, "nc_open": False, "nc_healthy": True,
        "nc_event_latched": False, "radio_off": True, "capturing": False,
        "uart_faults": 0, "dropped_commands": 0,
    }
    if not isinstance(d, dict) or set(d) != set(attendu):
        raise RuntimeError("Statut du D1 absent ou incomplet.")
    for cle, valeur in attendu.items():
        if type(d[cle]) is not type(valeur) or d[cle] != valeur:
            raise RuntimeError(f"État du D1 incompatible avec la mesure ({cle}).")


def _service(liaison, identifiant, commande):
    d, _ = _demander(liaison, identifiant, commande)
    if d is not None:
        raise RuntimeError("Accusé de changement de mode inattendu.")


def session(liaison, dossier: Path) -> Path:
    """Port 115200 8N1 déjà ouvert, délais bornés en lecture et en écriture."""
    dossier = Path(dossier)
    dossier.mkdir(parents=True, exist_ok=True)
    racine = dossier / datetime.now().strftime("DIRECTION_%Y%m%d_%H%M%S_%f")
    brut = racine.with_suffix(".jsonl")
    final = racine.with_suffix(".json")
    print("Mesure du signal de la RADIO D'ORIGINE. Aucun signal servo produit par le D1.")
    print("Moteur déconnecté, variateur et servo isolés. D7 libre, aucun pont D6-D7.")
    print("Utilise uniquement une entrée D6 protégée dont les niveaux 3,3 V sont vérifiés.")
    print("Ne branche jamais directement une sortie de récepteur de tension inconnue.")
    if input("Si ces conditions sont réunies, tape ISOLE puis Entrée. ").strip().upper() != "ISOLE":
        raise RuntimeError("Isolation non confirmée. Aucune commande envoyée.")
    _attendre_boot(liaison)
    lignes = []
    try:
        _etat(liaison, 1, False)
        _service(liaison, 2, "service enter isolated")
        _etat(liaison, 3, True)
        for i, (req, consigne) in enumerate(zip(IDS, POSITIONS), 1):
            print(f"\n{i}/4   Radio d'origine. {consigne}")
            input("Maintiens la position, appuie sur Entrée et reste immobile pendant 2 s. ")
            _etat(liaison, req - 1, True)
            _, ligne = _demander(liaison, req, f"capture pwm {SECONDES}", SECONDES + 2)
            lignes.append(ligne)
            _etat(liaison, req + 1, True)
            data = direction.verifier_observation(ligne, req, SECONDES)
            print(f"Mesure reçue. {data['samples']} triplets, largeur moyenne "
                  f"{data['stats']['high_us']['mean']} µs, période moyenne "
                  f"{data['stats']['period_us']['mean']} µs.")
        _service(liaison, 49, "service exit")
        _etat(liaison, 50, False)
    except (Exception, KeyboardInterrupt):
        try:
            if liaison.write(b"STOP\n") != 5:
                raise RuntimeError("STOP incomplet.")
        except Exception:
            print("Envoi de STOP incertain. Interromps la mesure et garde le montage isolé.")
        if lignes:
            # Conserver les lignes pour le diagnostic, sans les confondre
            # avec les quatre réponses d'un service terminé normalement.
            partiel = racine.with_suffix(".interrompu.txt")
            try:
                with partiel.open("xb") as f:
                    f.writelines(lignes)
                print(f"Session interrompue. Réponses reçues dans {partiel}")
            except OSError:
                print("Les réponses partielles n'ont pas pu être sauvegardées.")
        raise
    with brut.open("xb") as f:
        f.writelines(lignes)
    print(f"Réponses brutes dans {brut}")
    try:
        rapport = direction.analyser(lignes, IDS, SECONDES)
    except ValueError as exc:
        print("Aucun aperçu calculé. Les quatre relevés bruts restent disponibles dans le fichier JSONL.")
        raise ValueError(f"Vérification des mesures nécessaire. {exc}") from exc
    direction.enregistrer(rapport, final)
    print(direction.apercu(rapport))
    print(f"Rapport de direction dans {final}")
    return final
