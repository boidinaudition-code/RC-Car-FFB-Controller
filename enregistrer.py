"""Lecture seule de l’USB-UART de la station Rustler S3. Aucun ordre vers le G29."""
import json
import os
from datetime import datetime
from pathlib import Path
import re
import sys
from serial.tools import list_ports
import time

import serial

REASONS = {
    "SHARE": "La station a reçu une demande de désarmement.",
    "SQUARE": "La station a vu un appui sur Carré, qui coupe le retour de force.",
    "USB_GONE": "La station a perdu la connexion USB du G29.",
    "USB_ERR": "La station a détecté une erreur USB du volant.",
    "USB_STOP": "La tâche USB a engagé l’arrêt du retour de force.",
    "USB_EPOCH": "La connexion USB du volant a changé de session.",
    "USB_OUT": "Le transfert de la consigne de force vers le G29 a échoué ou dépassé le délai prévu.",
    "USB_GET": "La lecture de contrôle GET_REPORT du G29 était invalide.",
    "USB_AUTH": "La station S3 n’a pas renouvelé la commande de force dans les 40 ms.",
    "USB_INPUT": "Le rapport HID utilisé par la commande S3 était trop ancien, même si des mesures plus récentes ont pu arriver.",
    "USB_LIVE": "Le pilote USB n’avait plus de rapport HID récent du G29.",
    "USB_RX": "Le pilote USB a refusé la commande de force car la télémétrie associée était trop ancienne.",
    "USB_STATE": "L’état ou les données de l’effet de force étaient invalides.",
    "BTN_SHARE": "Le pilote USB a détecté le bit SHARE dans un rapport du G29. L’appui physique reste à confirmer.",
    "BTN_PS": "Le pilote USB a détecté le bit PS dans un rapport du G29. L’appui physique reste à confirmer.",
    "BTN_SQUARE": "Le pilote USB a détecté le bit Carré dans un rapport du G29. L’appui physique reste à confirmer.",
    "HID_DROP": "La station a perdu au moins un rapport de commandes du volant.",
    "HID_AGE": "Le dernier rapport du volant était trop ancien.",
    "HID": "La station ne disposait plus de commandes valides du volant.",
    "RADIO": "La dernière télémétrie de la voiture était trop ancienne.",
    "LINK": "La station a perdu la liaison ou les acquittements de la voiture.",
    "REMOTE": "La voiture ne confirmait plus l’état attendu par la station.",
    "IMU": "La télémétrie reçue ne contenait plus de mesures IMU valides.",
    "IMU_AGE": "La mesure IMU transmise par la voiture était trop ancienne.",
    "ZERO_GAIN": "Le gain global était à zéro.",
    "SESSION": "La session radio a changé.",
    "TOKEN": "L’autorisation USB du retour de force a été annulée.",
    "LOOP": "L’intervalle entre deux calculs de la station était hors plage.",
    "MODEL": "Le calcul du retour de force a refusé la consigne.",
    "DISARM": "La station a quitté l’état armé.",
    "DRIVER": "Le pilote du volant a interrompu le retour de force.",
}

PEAKS = rb"(?: pk=(?P<pk>\d{1,3}) dyn=(?P<dyn>\d{1,3}))?"

STATUS = re.compile(
    rb"(?P<version>V8F?|V9(?:\.[1-9])?|V10(?:\.1)?) (Sport|Race) (AV|AR) arm=(?P<arm>[01]) imu=(?P<imu>[01])"
    rb" ay=(?P<ay>-?\d{1,5}) gz=(?P<gz>-?\d{1,5}) ffb=(?P<ffb>OFF|READY|ON)"
    rb" cmd_pct=(?P<cmd>-?\d{1,3}) P(?P<profile>[123]) gain=(?P<gain>\d{1,3}) nvs=(OK|ERROR|PENDING)"
    + PEAKS
)

CUT = re.compile(
    rb"(?P<version>V8F|V9(?:\.[1-9])?|V10(?:\.1)?) CUT why=(?P<why>[A-Z_]{1,12}) from=(?P<previous>ON|READY) arm=(?P<arm>[01])"
    rb" rx=(?P<rx>\d{1,5}) imu=(?P<imu>\d{1,5}) hid=(?P<hid>\d{1,5}) dt=(?P<dt>\d{1,5})"
    rb" usb=[0-4] raw=(?P<raw>\d{1,5}) delta=(?P<delta>-?\d{1,5}) cmd=(?P<cmd>-?\d{1,3}) age=(?P<age>\d{1,10})"
    + PEAKS
)


TRACE = re.compile(
    rb"(?P<version>V[89]R|V10(?:\.1)?R) dir=(?P<direction>-?\d{1,4}) cmd=(?P<cmd>-?\d{1,3}) gz=(?P<gz>-?\d{1,5}) ay=(?P<ay>-?\d{1,5})"
    rb" mix=(?P<mix>\d{1,3}) move=(?P<move>\d{1,5}) rx=(?P<rx>\d{1,5})"
    rb" gap=(?P<gap>\d{1,5}) pauses=(?P<pauses>\d{1,10}) lo=(?P<lo>-?\d{1,3}) hi=(?P<hi>-?\d{1,3})"
    rb"(?: angle=(?P<angle>-?\d{1,4}) roll=(?P<roll>-?\d{1,3}) offset=(?P<offset>-?\d{1,4}) wall=(?P<wall>-?\d{1,3}))?"
    rb"(?: rawmix=(?P<rawmix>-?\d{1,3}) drive=(?P<drive>[0-4]) k=(?P<k>\d{1,2})"
    rb"(?: skip=(?P<skip>\d{1,10})(?: anchor=(?P<anchor>-?\d{1,4}))?)?)?"
)

CENTER = re.compile(
    rb"(?P<version>V9[2-9]C|V10(?:\.1)?C) state=(?P<state>WAIT|SEEK|OK|CANCEL|TIMEOUT|HOLD) raw=(?P<raw>-1|\d{1,5}) angle=(?P<angle>-?\d{1,4})"
    rb"(?: why=(?P<why>[A-Z]{1,8}) cmd=(?P<cmd>-?\d{1,4}))?"
    rb"(?: out=(?P<out>\d{1,10}) clip=(?P<clip>\d{1,3}))?"
    rb"(?: bias=(?P<bias>-?\d{1,4}) speed=(?P<speed>\d{1,6}))?"
)
CENTER_REASON = {
    b"INIT": "Initialisation du volant.",
    b"STILL": "Attente d’une position stable.",
    b"RANGE": "Position hors de la plage de départ admise.",
    b"MOVE": "Retour vers le centre.",
    b"SETTLE": "Vérification de la stabilité au centre.",
    b"DONE": "Position centrale atteinte.",
    b"STUCK": "Progression insuffisante vers le centre.",
    b"LIMIT": "Limite du centrage atteinte.",
    b"INPUT": "Interruption liée aux commandes du volant ou des pédales.",
    b"USB": "Interruption liée à la liaison USB.",
    b"RADIO": "Les conditions radio du centrage ne sont plus réunies.",
    b"AWAY": "Le volant s’éloigne du centre.",
}
CENTER_REASON_94 = {
    **CENTER_REASON,
    b"GUARD": "Pause après stabilisation du volant.",
    b"START": "Mise en mouvement initiale.",
}
CENTER_REASON_96 = {
    **CENTER_REASON_94,
    b"ASSIST": "Aide sur les derniers degrés.",
    b"HOLD": "Maintien du centrage.",
    b"CENTER": "Maintien sans effort demandé.",
    b"RELEASE": "Maintien relâché.",
}
CENTER_INFO = {
    b"HOLD": "Maintien du centrage.",
    b"WAIT": "Centrage en attente. Laisse le volant libre.",
    b"SEEK": "Recherche du centre. Laisse le volant tourner librement.",
    b"OK": "Centrage confirmé par la station.",
    b"CANCEL": "Centrage annulé.",
    b"TIMEOUT": "Délai de centrage dépassé. La station n’a pas confirmé le centre.",
}


V10_CENTER = (b"V10C", b"V10.1C")
V10_TRACE = (b"V10R", b"V10.1R")
FAST_STATUS = {b"V9.5", b"V9.6", b"V9.7", b"V9.8", b"V9.9", b"V10", b"V10.1"}


def parse(line):
    """Filtrer les formats connus avant tout affichage de données série."""
    m = CENTER.fullmatch(line)
    if m:
        if m["state"] == b"HOLD" and m["version"] not in (b"V96C", b"V97C", b"V98C", b"V99C", *V10_CENTER):
            return None
        if m["version"] in (b"V94C", b"V95C", b"V96C", b"V97C", b"V98C", b"V99C", *V10_CENTER):
            reasons = (b"HOLD", b"MOVE", b"CENTER", b"RELEASE") if m["state"] == b"HOLD" else CENTER_REASON_94
            if m["version"] in (b"V98C",b"V99C", *V10_CENTER) and m["state"]==b"SEEK":
                reasons=(*reasons,b"ASSIST")
            if m["bias"] is not None and (m["version"] not in (b"V98C",b"V99C", *V10_CENTER) or m["state"]==b"HOLD" or
                    abs(int(m["bias"]))>(1400 if m["version"] in V10_CENTER else 720) or (int(m["bias"]) and m["why"]!=b"ASSIST")):
                return None
            if (m["why"] not in reasons or m["out"] is None or
                    int(m["out"])>0xffffffff or int(m["clip"])>255):
                return None
        elif m["out"] is not None or (m["why"] is not None and
                (m["version"]!=b"V93C" or m["why"] not in CENTER_REASON)):
            return None
        if abs(int(m["cmd"] or 0))>1000:
            return None
        return m if int(m["raw"])<=65535 and abs(int(m["angle"]))<=5000 else None
    m = TRACE.fullmatch(line)
    if m:
        v9 = m["version"] in (b"V9R", *V10_TRACE)
        if (m["version"] == b"V10.1R") != (m["anchor"] is not None):
            return None
        if abs(int(m["anchor"] or 0)) > 1190:
            return None
        if v9 != (m["angle"] is not None):
            return None
        if m["drive"] is not None and (not v9 or abs(int(m["rawmix"]))>100 or int(m["k"])>15):
            return None
        if v9 and (abs(int(m["roll"]))>900 or abs(int(m["wall"]))>100 or
                   abs(int(m["angle"]))>5000 or abs(int(m["offset"]))>(1350 if m["version"] in V10_TRACE else 5000)):
            return None
        if (not -100<=int(m["lo"])<=int(m["cmd"])<=int(m["hi"])<=100 or abs(int(m["direction"]))>1000 or
                int(m["mix"])>(100 if v9 else 60) or int(m["rx"])>(65535 if v9 else 99) or
                int(m["move"])>65535 or int(m["gap"])>65535 or
                int(m["pauses"])>0xffffffff or int(m["skip"] or 0)>0xffffffff or
                any(not -32768<=int(m[k])<=32767 for k in ("ay","gz"))):
            return None
        return m
    m = CUT.fullmatch(line)
    if m:
        if m["version"].startswith((b"V9",b"V10")) and m["pk"] is None:
            return None
        if m["why"].decode("ascii") not in REASONS or int(m["age"]) > 0xffffffff:
            return None
        if any(abs(int(m[key])) > 65535 for key in ("rx", "imu", "hid", "dt", "raw", "delta")):
            return None
    else:
        m = STATUS.fullmatch(line)
        if not m or (m["version"] != b"V8") != (m["pk"] is not None):
            return None
        if int(m["gain"]) > 100:
            return None
        if any(not -32768 <= int(m[key]) <= 32767 for key in ("ay", "gz")):
            return None
    if any(int(m[key] or 0) > 100 for key in ("pk", "dyn")):
        return None
    return m if abs(int(m["cmd"])) <= 100 else None


DURATION = 300
MAX_LINE = 256  # En octets, référence du ressort et fin de ligne comprises.
DRIVE_INFO = (
    "Effets IMU en attente. Sur le banc, braque d’environ 15° et reviens au centre.",
    "Effets IMU autorisés sur le profil sélectionné.",
    "Délai de 5 s écoulé. Pour reprendre l’essai, bouge légèrement le volant.",
    "Effets IMU en pause.",
    "Effets IMU amplifiés indisponibles pour ce profil dans la version enregistrée.",
)
BASE = Path(__file__).resolve().parent
LOCAL = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Rustler-G29"


def select_port():
    ports = sorted(p.device.upper() for p in list_ports.comports()
                   if re.fullmatch(r"COM\d+", p.device, flags=re.I))
    if not ports:
        raise RuntimeError("Aucun port COM. Relie la station au PC par USB-UART.")
    preferred = ""
    try:
        # Seul le nom du port de la S3 est utilisé. Aucun accès au fichier de la paire.
        saved = json.loads((LOCAL / "ports-v5.json").read_text(encoding="utf-8-sig"))
        if isinstance(saved, dict) and isinstance(saved.get("s3"), str):
            preferred = saved["s3"].upper()
    except (OSError, ValueError):
        pass
    if preferred not in ports:
        preferred = ports[0] if len(ports) == 1 else ""
    print("Ports disponibles   " + "   ".join(ports))
    prompt = f"Port de la station S3 (Entrée pour {preferred}) > " if preferred else "Port de la station S3 > "
    answer = input(prompt).strip().upper() or preferred
    if answer.isdecimal():
        answer = "COM" + answer
    if answer not in ports:
        raise RuntimeError("Port absent ou non sélectionné.")
    return answer


def stop_pressed():
    if os.name == "nt" and sys.stdin.isatty():
        import msvcrt
        while msvcrt.kbhit():
            if msvcrt.getwch() in ("\r", "\n"):
                return True
    return False


def stamp(seconds):
    ms = round(1000 * seconds)
    return f"{ms//60000:02d}:{(ms//1000)%60:02d}.{ms%1000:03d}"


def new_log():
    name = datetime.now().strftime("FFB-%Y%m%d-%H%M%S-%f.txt")
    for folder in (BASE, LOCAL / "Diagnostics"):
        try:
            folder.mkdir(exist_ok=True, parents=True)
            return (folder / name).open("x", encoding="utf-8-sig", newline="\r\n")
        except OSError:
            continue
    raise RuntimeError("Impossible de créer le journal. Extrais le ZIP dans un dossier accessible en écriture.")


def span(values, scale):
    if min(values)==max(values):
        return f"{values[0]/scale:+.1f}"
    return f"{min(values)/scale:+.1f} à {max(values)/scale:+.1f}"


def describe_center(t,m):
    angle = f"{int(m['angle'])/10:+.1f}°" if int(m["raw"])>=0 else "angle indisponible"
    info = CENTER_INFO[m["state"]]
    if m["why"] is not None:
        cmd = int(m["cmd"])
        direction = " vers la gauche" if cmd>0 else " vers la droite" if cmd<0 else ""
        info = f"{CENTER_REASON_96[m['why']]} Consigne {abs(cmd)/10:.1f} %{direction}."
        if m["state"]==b"HOLD":
            info += f" Compteur USB {int(m['out'])}, maximum {int(m['clip'])}/255."
        elif m["out"] is not None:
            info += f" Envois USB acquittés {int(m['out'])}, maximum {int(m['clip'])}/255."
        if m["why"]==b"ASSIST" and m["bias"] is not None:
            info+=f" Décalage {int(m['bias']):+d} unités, vitesse {int(m['speed'])/10:.1f} °/s."
        if m["state"] in (b"WAIT",b"SEEK"):
            info += " Laisse le volant libre."
    return f"  {stamp(t)}  {m['state'].decode()}  {angle}   {info}"


def describe_v92_wait(waiting, end_t, end):
    """Reconstituer l'attente de la V9.2, qui n'indiquait pas son motif."""
    outside = [(t,m) for t,m in waiting if abs(int(m["angle"]))>2400]
    if not outside:
        return
    yield ("  La V9.2 exigeait un angle compris entre −240° et +240°"
           " et 0,8 s de stabilité. Le journal passe de WAIT à TIMEOUT sans étape SEEK.")
    # Un balayage de calibration peut passer aux butées. Rechercher un
    # plateau hors plage sans confondre ces points avec un volant au repos.
    start = None
    last,reference = 0,0
    best = None
    for t,m in waiting:
        pos = int(m["raw"])
        if pos in (0,65535) or abs(int(m["angle"]))<=2400:
            start = None
        elif start is None or t-last>1.5 or abs(pos-reference)>24:
            start,reference = t,pos
        elif t-start>=0.8 and (best is None or t-start>best[0]):
            best = (t-start,int(m["angle"])/10)
        last = t
    if best:
        yield f"  Volant observé autour de {best[1]:+.1f}° pendant {best[0]:.1f} s, hors plage pour la V9.2."
    if abs(int(end["angle"]))<=2400 and int(end["raw"])>=0:
        inside = [(t,m) for t,m in waiting if t>outside[-1][0]]
        if inside:
            t,m = inside[0]
            yield (f"  Retour dans la plage observé à {int(m['angle'])/10:+.1f}°,"
                   f" puis fin du délai {end_t-t:.2f} s plus tard à {int(end['angle'])/10:+.1f}°.")


def describe_target(full):
    """Séparer les cas visibles à la précision du journal de la V10.1."""
    zeros = [m for m in full if m["anchor"] is not None and not int(m["cmd"])]
    if not zeros:
        return
    # Le mélange signé est positif à gauche, contrairement à l’angle.
    # anchor peut rester mémorisé. Seul offset désigne la cible demandée.
    gaps = [abs(int(m["offset"])) - abs(int(m["angle"])) for m in zeros
            if int(m["angle"]) * int(m["rawmix"]) < 0 and
               int(m["angle"]) * int(m["offset"]) > 0]
    reached = sum(d <= 0 for d in gaps)
    # Les 32 points de silence du ressort correspondent à environ 0,4°.
    # Les valeurs affichées en dixièmes imposent de séparer les cas proches.
    near = sum(0 < d <= 5 for d in gaps)
    yield (f"  Détail des consignes à zéro ({len(zeros)}). "
           f"Cible extérieure atteinte ou dépassée {reached} fois, "
           f"encore à 0,5° ou moins {near} fois. Il reste {len(zeros)-reached-near} autre{'s' if len(zeros)-reached-near!=1 else ''} cas.")
    yield "  Les angles sont affichés au dixième de degré. Une consigne à zéro peut survenir avec le FFB actif."


def describe_v9(trace):
    """Résumé des angles en degrés et des consignes en %, jamais du couple réel."""
    # rx is the age of the last valid radio reception at the S3 tick.
    ages = sorted(int(m["rx"]) for _,m in trace)
    n = len(ages)
    yield (f"  Temps depuis la dernière réception radio valide sur la S3 (rx),"
           f" médiane {ages[(n-1)//2]} ms, 95e centile {ages[(95*n-1)//100]} ms,"
           f" maximum {ages[-1]} ms.")
    yield "  Ces temps ne mesurent pas le délai entre le mouvement du châssis et celui du volant."
    data = [m for _,m in trace if m["drive"] is not None]
    if data:
        skips = [int(m["skip"]) for m in data if m["skip"] is not None]
        if skips:
            yield (f"  Mises au repos brèves de la force pour copie HID trop ancienne."
                   f" Compteur USB depuis le démarrage de la station, premier relevé {skips[0]}, dernier {skips[-1]}.")
            if any(b<a for a,b in zip(skips,skips[1:])):
                yield "  Le compteur est redescendu pendant la capture. Le total de l’essai est indéterminé."
            elif len(skips)>1:
                yield f"  Augmentation entre le premier et le dernier relevé USB   {skips[-1]-skips[0]}."
        if any(m["anchor"] is not None for m in data):
            refs = [int(m["anchor"]) for m in data if int(m["anchor"] or 0)]
            if refs:
                yield f"  Référence du ressort mémorisée (anchor) sur {len(refs)} relevé{'s' if len(refs)>1 else ''}, angle {span(refs,10)} °."
            yield "  Le champ anchor vaut zéro sans référence. Le champ offset donne la cible du ressort."
        yield "  États des effets IMU pendant l’essai et conseils pour le prochain test sur banc"
        for state,info in enumerate(DRIVE_INFO):
            count = sum(int(m["drive"])==state for m in data)
            if count:
                yield f"    {count} relevé{'s' if count>1 else ''}   {info}"
        active = [m for m in data if m["drive"]==b"1"]
        if active:
            raw = [int(m["rawmix"]) for m in active]
            raw_range = f"{raw[0]:+d}" if min(raw)==max(raw) else f"{min(raw):+d} à {max(raw):+d}"
            yield (f"  Mélange IMU avant amplification {raw_range} %."
                   f" Pic après amplification {max(int(m['mix']) for m in active)} %."
                   f" Pente maximale du ressort {max(int(m['k']) for m in active)}/15.")
            # Même décompte en V9.9 et V10 pour comparer une capture de banc.
            # Un mélange IMU maximal et une consigne nulle ne constituent pas
            # une mesure de latence ni, à eux seuls, un défaut de restitution.
            turns=[m for m in active if not int(m["wall"]) and abs(int(m["angle"]))>=300]
            if turns:
                full=[m for m in turns if int(m["mix"])==100]
                no_cmd=sum(int(m["cmd"])==0 for m in full)
                beyond=sum(abs(int(m["offset"]))>300 for m in turns)
                yield (f"  Grand braquage hors butée, dès 30° à gauche ou à droite. "
                       f"{len(turns)} relevés dont {beyond} avec une cible au-delà de 30°.")
                if full:
                    yield (f"  Parmi ces relevés, {len(full)} avec mélange IMU à 100 %, "
                           f"dont {no_cmd} avec consigne arrondie à zéro.")
                    yield from describe_target(full)
    for key, label in (("angle","Volant"), ("roll","roulis"), ("offset","cible du ressort")):
        yield f"  {label.capitalize()} {span([int(m[key]) for _,m in trace],10)} °."
    yield "  Angles positifs vers la droite. Un roulis positif indique que le côté droit descend."
    yield "  Pour les consignes, le signe + indique un effort vers la gauche et le signe − vers la droite."
    for sign, side in ((1,"droit"),(-1,"gauche")):
        t,m = max(trace, key=lambda pair: sign*int(pair[1]['roll']))
        if sign*int(m["roll"])>0:
            yield (f"  {stamp(t)}  Roulis maximal côté {side} {abs(int(m['roll']))/10:.1f} °"
                   f"   volant {int(m['angle'])/10:+.1f} °   cible {int(m['offset'])/10:+.1f} °"
                   f"   consigne {int(m['cmd']):+d} %   butée {int(m['wall']):+d} %.")
    if not any(int(m["roll"]) for _,m in trace):
        yield "  Aucun roulis détecté sur les relevés rapides."
    walls = [int(m['wall']) for _,m in trace if int(m['wall'])]
    if walls:
        yield (f"  Butées virtuelles actives sur {len(walls)} relevés. Effort maximal demandé"
               f" vers la gauche {max(0,max(walls))} %, vers la droite {max(0,-min(walls))} %.")
    else:
        yield "  Aucune butée active sur les relevés rapides."
    yield "  Les pourcentages indiquent les consignes calculées par la station. Le couple réel du volant n’est pas mesuré."


class History:
    def __init__(self):
        self.rows = []
        self.events = []
        self.sessions = []
        self.prev_cut = None
        self.in_run = False
        self.longest = 0
        self.detail = []
        self.drive = None
        self.center = []
        self.last_skip = None
        self.skip_time = 0

    @property
    def line_count(self):
        return len(self.rows)+len(self.detail)+len(self.center)

    def add(self, t, m):
        if m.re is CENTER:
            if not self.center or any(self.center[-1][1][k]!=m[k] for k in ("version","state","why")):
                print(describe_center(t,m))
            self.center.append((t,m))
            return
        if m.re is TRACE:
            if m["skip"] is not None:
                value = int(m["skip"])
                if self.last_skip is None or (value!=self.last_skip and t-self.skip_time>=1):
                    print(f"  {stamp(t)}  Mises au repos USB brèves depuis le démarrage   {value}")
                    self.last_skip, self.skip_time = value,t
            if m["drive"] is not None and m["drive"] != self.drive:
                print(f"  {stamp(t)}  {DRIVE_INFO[int(m['drive'])]}")
            self.drive = m["drive"]
            if not self.detail or int(m["pauses"])!=int(self.detail[-1][1]["pauses"]):
                print(f"  {stamp(t)}  {m['version'].decode()}   pauses radio {int(m['pauses'])}   intervalle maximal {int(m['gap'])} ms")
            self.detail.append((t,m))
            return
        if self.rows:
            self.longest = max(self.longest, t-self.rows[-1][0])
        self.rows.append((t,m))
        if m.re is CUT:
            self.in_run = False
            self.drive = None
            # age and arm evolve on repeated output of the same captured cut.
            key = tuple(m[k] for k in ("why","previous","rx","imu","hid","dt","raw","delta","cmd","pk","dyn"))
            if self.prev_cut is None or self.prev_cut[0] != key or int(m["age"]) < self.prev_cut[1]:
                self.events.append((t,m))
                print(f"  {stamp(t)}  {m['why'].decode()}   " + REASONS[m["why"].decode()])
                print("  " + m[0].decode("ascii"))
                if int(m["age"]) > t:
                    print("  La S3 signale une coupure antérieure au début de la lecture.")
            elif m["arm"] != self.prev_cut[2]:
                print(f"  {stamp(t)}  Armement actuel {int(m['arm'])}")
            self.prev_cut = (key,int(m["age"]),m["arm"])
            if m["arm"] == b"1" and (len(self.rows)<2 or self.rows[-2][1].re is not CUT
                                      or self.rows[-2][1]["arm"] != b"1"):
                print("  La voiture reste armée. Désarme avec PS. La capture continue.")
            return
        self.prev_cut = None
        if len(self.rows)<2 or self.rows[-2][1]["arm"]!=m["arm"]:
            if m["arm"]==b"1":
                print(f"  {stamp(t)}  Voiture armée. PS permet de désarmer.")
            else:
                print(f"  {stamp(t)}  Voiture désarmée.")
        active = m["ffb"] == b"ON"
        if active:
            if not self.in_run:
                self.sessions.append([])
            self.sessions[-1].append((t,m))
        self.in_run = active
        if not active:
            self.drive = None
        peaks = (f"  dyn {int(m['dyn']):2d} %  pic {int(m['pk']):3d} %" if m["pk"] else "")
        yaw = f"{int(m['gz'])/10:+6.1f} °/s" if m["imu"] == b"1" else "indisponible"
        if active and m["version"].startswith((b"V9",b"V10")) and self.detail:
            when, recent = self.detail[-1]
            trace_version = m["version"] + b"R" if m["version"].startswith(b"V10") else b"V9R"
            if t-when<0.5 and recent["version"]==trace_version:
                # Toutes les valeurs sur cette ligne proviennent du même relevé.
                extra = (f"  IMU avant amplification {int(recent['rawmix']):+d} %  k {int(recent['k'])}/15"
                         if recent["drive"]==b"1" else "")
                if int(recent["anchor"] or 0):
                    extra += f"  référence {int(recent['anchor'])/10:+.1f}°"
                print(f"  {stamp(when)}  {recent['version'].decode()}  volant {int(recent['angle'])/10:+.1f}°"
                      f"  roulis {int(recent['roll'])/10:+.1f}°  cible {int(recent['offset'])/10:+.1f}°"
                      f"  consigne {int(recent['cmd']):+d} %  butée {int(recent['wall']):+d} %{extra}")
                return
        print(f"  {stamp(t)}  {m['version'].decode()} P{int(m['profile'])}  {m['ffb'].decode():5s}"
              f"  lacet {yaw}  consigne {int(m['cmd']):+4d} %{peaks}")

    def summary(self):
        yield f"Lignes de statut  {len(self.rows)}     Périodes FFB ON  {len(self.sessions)}"
        if self.center:
            yield "Centrage automatique du G29   •   Angle positif vers la droite"
            previous = None
            waiting = []
            seeking = None
            for t,m in self.center:
                step = (m["version"],m["state"],m["why"])
                if step!=previous:
                    yield describe_center(t,m)
                    previous=step
                if m["state"]==b"SEEK" and int(m["raw"])>=0:
                    if seeking is None or seeking[1]["version"]!=m["version"]:
                        seeking=(t,m)
                else:
                    if (seeking and seeking[1]["version"]==m["version"] and
                            m["state"] in (b"TIMEOUT",b"CANCEL",b"OK") and int(m["raw"])>=0):
                        start_t,start=seeking
                        change=int(m["raw"])-int(start["raw"])
                        yield (f"  Position brute de {int(start['raw'])} à {int(m['raw'])}, "
                               f"écart de {abs(change)} unités en {t-start_t:.2f} s.")
                        if m["why"]==b"STUCK" and m["out"]==b"0":
                            yield "  Aucun envoi de ressort non nul confirmé par USB pendant cette tentative."
                        if m["version"] in (b"V97C", b"V98C", b"V99C", *V10_CENTER) and m["why"]==b"STUCK" and m["clip"] is not None:
                            clip=int(m["clip"])
                            yield f"  Pic transmis pendant la tentative {clip}/255, soit {clip*100/255:.1f} %."
                            yield "  Le retour a été interrompu. Coupe le 24 V avant de contrôler la jante."
                    seeking=None
                if m["version"]==b"V92C" and m["state"]==b"WAIT" and int(m["raw"])>=0:
                    waiting.append((t,m))
                else:
                    if m["version"]==b"V92C" and m["state"]==b"TIMEOUT":
                        yield from describe_v92_wait(waiting,t,m)
                    waiting.clear()
            assists=[m for _,m in self.center if m["why"]==b"ASSIST"]
            if assists:
                maximum=max(abs(int(m["cmd"])) for m in assists)
                bias=max(abs(int(m["bias"] or 0)) for m in assists)
                yield f"  Approche lente sur {len(assists)} relevés. Consigne maximale {maximum/10:.1f} %, décalage maximal {bias} unités."
            commands = [abs(int(m["cmd"])) for _,m in self.center
                        if m["state"]!=b"HOLD" and m["cmd"] is not None]
            if commands:
                yield f"  Consigne maximale de centrage observée {max(commands)/10:.1f} %."
            hold = [abs(int(m["cmd"])) for _,m in self.center if m["state"]==b"HOLD"]
            if hold:
                yield f"  Maintien HOLD sur {len(hold)} relevé{'s' if len(hold)>1 else ''}. Consigne maximale observée {max(hold)/10:.1f} %."
                yield "  HOLD décrit le ressort de centrage. Le champ arm indique séparément l’armement."
            if any(m["out"] is not None for _,m in self.center):
                yield ("  Les acquittements USB confirment les transferts de commandes de ressort non nulles. "
                       "Le couple du volant n’est pas mesuré.")
            if previous[1] in (b"WAIT",b"SEEK"):
                yield "  Aucun résultat de centrage reçu après la dernière étape."
        if self.detail:
            trace=[m for _,m in self.detail]
            positions=[int(m["direction"]) for m in trace]
            values=[int(m[k]) for m in trace for k in ("lo","hi")]
            yield f"{len(trace)} relevés rapides. Consigne {min(values):+d} à {max(values):+d} %."
            yield f"  Plus long intervalle radio observé {max(int(m['gap']) for m in trace)} ms. Compteur le plus élevé de pauses sur un essai  {max(int(m['pauses']) for m in trace)}."
            traces9=[(t,m) for t,m in self.detail if m["version"] in (b"V9R", *V10_TRACE)]
            if traces9:
                yield from describe_v9(traces9)
            else:
                yield f"  Direction {min(positions):+d} à {max(positions):+d} ‰."
                if not any(positions):
                    yield "  Volant au centre sur tous les relevés rapides. Le ressort est nul au centre."
                elif any(int(m["mix"]) and int(m["direction"]) and int(m["move"])<5000 for m in trace):
                    yield "  Mouvement du châssis détecté pendant un braquage récent."
        if not self.rows:
            if self.detail:
                yield "Capture courte sans ligne de statut. Désarme avec PS."
                return
            if self.center:
                yield "Seules les étapes du centrage ont été reçues. L’état d’armement est inconnu."
                return
            yield "Aucune ligne reconnue. Vérifie le port USB-UART de la station et ferme les autres lecteurs série."
            return
        if self.longest > 2.5:
            yield f"Intervalle le plus long entre lignes reçues sur le PC {self.longest:.1f} s. Ce délai ne mesure pas la radio."
        if any(m.re is STATUS and m["version"] == b"V8" for _,m in self.rows):
            yield "V8 d’origine détectée. Cette version ne transmet ni pics ni motif de coupure."
        for number, group in enumerate(self.sessions, 1):
            samples = [m for _,m in group]
            cmds = [int(m["cmd"]) for m in samples]
            gyros = [int(m["gz"]) for m in samples if m["imu"] == b"1"]
            accels = [int(m["ay"]) for m in samples if m["imu"] == b"1"]
            profiles = sorted(set('P'+m["profile"].decode() for m in samples))
            gains = sorted(set(int(m["gain"]) for m in samples))
            gain = str(gains[0]) if len(gains)==1 else f"{gains[0]} à {gains[-1]}"
            yield f"Essai {number}   {stamp(group[0][0])} à {stamp(group[-1][0])}   {', '.join(profiles)}   gain {gain} %"
            cmd = f"{cmds[0]:+d}" if min(cmds)==max(cmds) else f"{min(cmds):+d} à {max(cmds):+d}"
            yield (f"  Consigne échantillonnée {cmd} %   •   Échantillons ON  {len(samples)}"
                   f"   •   Durée observée {group[-1][0]-group[0][0]:.1f} s")
            if gyros:
                yield f"  Lacet {span(gyros,10)} °/s. Accélération latérale {span(accels,100)} m/s²."
            if samples[-1]["pk"] is not None:
                dyn = max(int(m["dyn"] or 0) for m in samples)
                pk = max(int(m["pk"] or 0) for m in samples)
                yield f"  Pics vus pendant ON, depuis R3   dyn {dyn} %   pk {pk} %."
                if dyn == 0:
                    yield "  Aucune contribution IMU visible à la résolution de 1 %. Vérifie les réglages du profil actif."
                elif pk == 0:
                    yield "  Contribution IMU présente, consigne maximale arrondie à zéro. Vérifie le braquage après armement."
                elif min(cmds)==max(cmds) and len(cmds)>1:
                    yield "  Contribution IMU présente. Les relevés à 1 Hz ont tous la même consigne. Les variations brèves peuvent leur échapper."
                if pk > max(abs(c) for c in cmds):
                    yield "  La station a mémorisé une consigne plus forte que celles échantillonnées par le PC."
        if self.events:
            yield "Événements mémorisés, classés par première lecture"
            for t,m in self.events:
                why = m["why"].decode()
                old = " (déjà en mémoire avant la lecture)" if int(m["age"])>t else ""
                yield f"  {stamp(t)}  {why}{old}   {REASONS[why]}"
                yield "  " + m[0].decode("ascii")
        else:
            yield "Aucune ligne CUT reçue."
        if self.rows[-1][1]["arm"]==b"1":
            yield "Dernier état armé. Désarme avec PS."
        if any(m["dyn"] is not None for _,m in self.rows):
            yield "Les pics dyn et pk sont des valeurs absolues depuis R3. dyn est calculé avant gain et pk après limitation."
        if self.detail:
            versions = {m["version"] for _,m in self.rows}
            if versions <= FAST_STATUS:
                yield "La station vise 20 relevés rapides par seconde (50 ms) pendant l’essai."
            elif versions.isdisjoint(FAST_STATUS):
                yield "La station vise 5 relevés rapides par seconde pendant l’essai."
            yield "Le champ dir est positif à gauche. La cadence du journal est distincte de celle du calcul FFB."
        else:
            yield "Les lignes de statut seules ne donnent pas l’angle du volant pendant l’essai."


def record(port, log, duration=DURATION, stop=stop_pressed):
    history=History()
    def save(line):
        log.write(line + "\n")
        log.flush()
    save("Rustler   |   G29   |   Journal USB-UART S3")
    save(datetime.now().astimezone().isoformat(timespec="seconds") + f"   Durée prévue {duration} s")
    save("Temps écoulé sur le PC   /   Lignes de la station")
    reader=serial.Serial(port=None, baudrate=115200, timeout=0.2)
    reader.dtr=reader.rts=False
    reader.port=port
    reader.open()
    start=time.monotonic()
    note="Durée écoulée"
    next_progress=30
    warned=False
    buf=bytearray()
    discard=False
    try:
        with reader:
            print("Capture en cours. Entrée termine la lecture et conserve le fichier.")
            print("Laisse le moteur et les batteries de la voiture débranchés. PS désarme la voiture.")
            while True:
                dt=time.monotonic()-start
                if dt>=duration:
                    break
                if stop():
                    note="Fin manuelle"
                    break
                if dt>=5 and not history.line_count and not warned:
                    print("Aucune ligne S3 reconnue. Vérifie le port. Entrée permet de terminer.")
                    warned=True
                if dt>=next_progress:
                    print(f"  {int(dt)} / {duration} s    {history.line_count} lignes enregistrées")
                    next_progress+=30
                # A line can be split by a short timeout. Reject oversized lines in full.
                block=reader.read_until(b"\n", MAX_LINE)
                if not block:
                    continue
                if not discard:
                    buf.extend(block)
                    if len(buf)>MAX_LINE:
                        discard=True
                        buf.clear()
                if not block.endswith(b"\n"):
                    continue
                m=None if discard else parse(bytes(buf).rstrip(b"\r\n"))
                buf.clear()
                discard=False
                if m is None:
                    continue
                elapsed=time.monotonic()-start
                save(stamp(elapsed)+"   "+m[0].decode("ascii"))
                history.add(elapsed,m)
    except KeyboardInterrupt:
        note="Fin manuelle"
    except (serial.SerialException, OSError):
        note="Lecture série interrompue. Vérifie le câble USB-UART et relance le lecteur."
    elapsed=time.monotonic()-start
    for line in ["", "BILAN   /   "+note+"   /   "+stamp(elapsed), *history.summary()]:
        save(line)
        print(line)
    return history


def main():
    print("\nRUSTLER   /   S3   /   FFB V11     /   5 MINUTES\n")
    print("Le préfixe V10.1 des relevés USB est normal avec le kit V11.")
    print("Ferme les autres lecteurs série. Utilise la prise USB-UART de la station.")
    print("Le G29 peut tourner seul après calibration. Lance la capture avant de le brancher et laisse la jante libre.")
    print("Démarre la capture voiture désarmée. Aucun flash.\n")
    port=select_port()
    with new_log() as log:
        print("\nFichier   "+log.name)
        try:
            record(port,log)
        except serial.SerialException:
            raise RuntimeError("Impossible d’ouvrir le port de la S3. Ferme les autres lecteurs série.") from None
    print("\nFichier à transmettre   "+log.name)


if __name__=="__main__":
    try:
        main()
    except (KeyboardInterrupt,EOFError):
        sys.exit("Arrêt demandé.")
    except RuntimeError as err:
        sys.exit(str(err))
    except OSError:
        sys.exit("Vérifie le port USB et l’espace disponible dans le dossier du journal.")
