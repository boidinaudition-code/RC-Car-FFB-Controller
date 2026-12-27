"""Read-only observation of the two setup images. No serial commands."""
import re
import time
from contextlib import ExitStack

FIELDS = {
    "S": ("Radio station", "Rendu CYD", "USB G29 + STOP", "Dossier G29"),
    "C": ("Radio voiture", "NC fermé et PWM inhibé", "Acquisition IMU", "Mesures IMU calibrées"),
}


class Window:
    """Require consecutive complete seconds on both live devices."""
    def __init__(self, role):
        self.role = role
        self.last = None
        self.at = None
        self.mask = 0
        self.count = 0
        self.optional = False
        self.buf = bytearray()

    def feed(self, raw, now):
        for byte in raw:
            if byte != 10:
                if len(self.buf) < 128:
                    self.buf.append(byte)
                continue
            line = bytes(self.buf).rstrip(b"\r")
            self.buf.clear()
            m = re.fullmatch(rb"RCCHK1 ([CS]) ([0-9]{1,10}) ([0-9]{1,2})", line)
            if not m:
                continue
            if m[1].decode() != self.role:
                raise ValueError("Rôles station et voiture inversés sur les ports indiqués")
            stamp, mask = int(m[2]), int(m[3])
            if not 0 <= stamp <= 0xffffffff or not 0 <= mask <= 15:
                continue
            follows = (self.last is not None and 1000 <= (stamp-self.last) % 2**32 <= 1100
                       and .65 <= now-self.at <= 1.4)
            self.count = (self.count + 1 if follows else 1) if mask & 7 == 7 else 0
            self.optional = follows and bool(mask & self.mask & 8)
            self.last, self.mask, self.at = stamp, mask, now

    def live(self, now):
        return self.at is not None and 0 <= now-self.at <= 1.4

    def ready(self, now):
        return self.live(now) and self.count >= 2

    def report(self, now):
        if not self.live(now):
            return ["Station muette" if self.role == "S" else "Voiture muette"]
        names = FIELDS[self.role]
        missing = [name for i, name in enumerate(names[:3]) if not self.mask & (1 << i)]
        if not missing and not self.ready(now):
            missing.append("Liaison instable " + self.role)
        return missing


def watch(ports, seconds=30):
    import serial
    with ExitStack() as stack:
        devices = {}
        for role, name in (("S", "station"), ("C", "car")):
            dev = serial.Serial(port=None, baudrate=115200, timeout=0)
            dev.dtr = dev.rts = False
            dev.port = ports[name]
            dev.open()
            stack.callback(dev.close)
            devices[role] = dev
        for dev in devices.values():
            dev.reset_input_buffer()
        windows = {key: Window(key) for key in devices}
        print("Contrôle passif des deux S3, du CYD et des capteurs…", flush=True)
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for role, dev in devices.items():
                windows[role].feed(dev.read(2048), time.monotonic())
            now = time.monotonic()
            if all(w.ready(now) for w in windows.values()):
                print("OK   Radio aller-retour, rendu CYD, G29 USB et STOP, contact NC, PWM inhibé, acquisition IMU.")
                for role, w in windows.items():
                    print(FIELDS[role][3], "OK" if w.optional else "à vérifier sur le CYD")
                print("Contrôle de liaison uniquement. Aucune autorisation de conduite.")
                return
            time.sleep(.025)
        now = time.monotonic()
        missing = [s for w in windows.values() for s in w.report(now)]
        raise ValueError("Contrôle incomplet. Vérifier " + ", ".join(missing) +
                         ". Voir docs/prototype.md. Aucun nouveau flash automatique.")
