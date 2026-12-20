"""Banc local G29 sous Windows. python tools/g29_drive.py --port COM6

Fermer Miniterm. La station assure sa propre expiration du maintien.
Aucun enregistrement des lignes série ou des jetons.
"""
import argparse
from collections import deque
import ctypes
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import sys
import time

PROFILE = "G29_FFB_DRIVE_V5"
PROFILE_52 = "G29_FFB_DRIVE_V5_2"
PROFILE_51 = "G29_FFB_DRIVE_V5_1"
EFFECTS = ("spring", "offset", "positive", "negative")
PERCENT_STEPS = tuple(range(25, 301, 25))  # Integer per mille throughout the panel.
RAW_STEPS = tuple(range(1, 7))
DEFAULT_LEVEL = object()
REPLY_MS = 180
BEFORE_CHECK = "Cliquer sur « Activer direction » avant de tester le clavier"
MODES = {"check": "Clavier seul", "spring": "Ressort", "offset": "Ressort décalé +900",
         "positive": "Force +", "negative": "Force −"}
GUIDE = {
    "turn_left": "Tourner vers la gauche (−1100)",
    "turn_right": "Tourner vers la droite (+1100)",
    "center": "Revenir au centre (±200) et stabiliser",
    "ready": "Prêt • Dégager la jante puis choisir un effet",
}


def clock_ms():
    return time.monotonic_ns() // 1_000_000


def percent(permille):
    """Firmware format, e.g. 7.5% and 10%."""
    return f"{permille / 10:g}%"


def display_percent(permille):
    return percent(permille).replace(".", ",").replace("%", " %")


def valid_limits(values):
    return (type(values) is list and len(values) == len(EFFECTS) and
            all(type(n) is int and n in PERCENT_STEPS for n in values))


def sanitized_summary(data, profile):
    """Only bounded measurements and known labels may reach disk or clipboard."""
    if profile not in (PROFILE, PROFILE_51, PROFILE_52):
        return {}
    clean = {"profile": profile}
    for key in ("k", "damping", "friction", "trial_id", "epoch", "stop_epoch", "errors", "updates", "peak", "cap",
                "play_ack", "stop_request_ms", "stop_ack_ms", "stop_ack", "stop_ok",
                "healthy", "max_gap_ms", "pre", "samples", "post", "center_raw", "origin_raw",
                "steer_raw", "sign", "min_delta_raw", "max_delta_raw", "requested_permille",
                "peak_permille", "allowed", "checked", "sensor_ok", "boot_stop_ok", "stops", "state"):
        value = data.get(key)
        if type(value) is int and -65535 <= value <= 0xffffffff:
            clean[key] = value
    for key in ("locked", "output_enabled", "allowed"):
        if type(data.get(key)) is bool:
            clean[key] = data[key]
    allowed = {
        "method": EFFECTS + ("none",),
        "fault": ("none", "reset", "usb", "storage", "deadline", "trial"),
        "phase": ("idle", "turn_left", "turn_right", "center", "ready", "before", "playing",
                  "stopping", "after", "done", "abort"),
        "reason": ("none", "timeout", "stop_or_interlock", "hid_gap", "step_timeout",
                   "step_limit", "button", "pedal", "travel_limit", "off_center", "center_moved",
                   "late_stop", "usb_or_interlock", "ready_expired", "hold_lost", "precheck",
                   "update_gap", "enable_timeout"),
    }
    for key, choices in allowed.items():
        if type(data.get(key)) is str and data[key] in choices:
            clean[key] = data[key]
    if profile in (PROFILE_51, PROFILE_52) and valid_limits(data.get("limits")):
        clean["limits"] = data["limits"].copy()
    return clean


class TrialLog:
    """A session file with one line per trial. Never store raw serial input."""

    def __init__(self, directory):
        name = datetime.now().strftime("g29-%Y%m%d-%H%M%S-%f.jsonl")
        self.path = Path(directory).expanduser().absolute() / name
        self.last_id = None

    def append(self, result):
        record = sanitized_summary(result, result.get("profile"))
        if record.get("trial_id", 0) <= 0:
            return
        key = (record["profile"], record["trial_id"])
        if key == self.last_id:
            return
        record["logged_utc"] = datetime.now(timezone.utc).isoformat(timespec="milliseconds")
        line = json.dumps(record, separators=(",", ":"), allow_nan=False)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with self.path.open("a", encoding="utf-8") as file:
            file.write(line + "\n")
        self.last_id = key


class Drive:
    """Machine locale sans reprise automatique, horloge monotone en ms."""

    def __init__(self, write):
        self.write = write
        self.profile = False
        self.tune = (5, 3, 0)
        self.profile_name = ""
        self.limits = {}
        self.snapshot = None
        self.checked = False
        self.guide = ""
        self.ready_until = 0
        self.info = "Attente du profil V5, V5.1 ou V5.2"
        self.status = ""
        self.stop_pending = False
        self.result = None
        self.reset()

    def reset(self):
        self.mode = self.token = ""
        self.level = 0
        self.prepared_at = self.start = self.last = self.seq = 0
        self.pending = deque()
        self.progress = 0
        self.key_up_wait = self.check_sent = None
        self.released = False
        self.trial_echo_pending = False

    def stop(self, why, command="STOP"):
        # Invalidate first, even on a write failure. No renewal from an old line.
        self.reset()
        self.guide = ""
        self.ready_until = 0
        self.info = why
        self.stop_pending = True
        self.write(command)

    @property
    def percent_mode(self):
        return self.profile_name in (PROFILE_51, PROFILE_52)

    def set_limits(self, data):
        values = data.get("limits")
        self.limits = dict(zip(EFFECTS, values)) if self.percent_mode and valid_limits(values) else {}

    def dynamic(self, mode):
        return self.profile_name == PROFILE_52 and mode in ("spring", "offset")

    def title(self, mode):
        if self.dynamic(mode):
            return "Rappel S3" if mode == "spring" else "Décalage puis retour"
        return MODES.get(mode, "")

    def level_allowed(self, mode, level):
        if type(level) is not int or level not in (PERCENT_STEPS if self.percent_mode else RAW_STEPS):
            return False
        return mode == "check" or not self.percent_mode or level <= self.limits.get(mode, 0)

    def prepare(self, mode, now, focused, down, level=DEFAULT_LEVEL):
        if level is DEFAULT_LEVEL:
            level = 50 if self.percent_mode else 6
        if self.dynamic(mode) and (len(self.tune)!=3 or any(type(x)!=int or not 0<=x<=9 for x in self.tune)):
            return False
        if not self.level_allowed(mode, level):
            return False
        if self.mode or not self.profile or mode not in MODES or down or not focused:
            return False
        if mode == "check":
            if self.guide:
                return False
            self.checked = False
        elif not self.checked or now >= self.ready_until:
            return False
        self.mode = mode
        self.prepared_at = now
        self.info = "Attente de la station • Laisser Espace relâchée"
        self.level = 0 if mode == "check" else level
        suffix = ""
        if mode != "check":
            suffix = " " + percent(level) if self.percent_mode else (f" {level}" if level != 6 else "")
        if self.dynamic(mode):
            suffix = " " + "".join(map(str, self.tune)) + suffix
            mode = "dynamic" if mode == "spring" else "return"
        self.write("drive prepare " + mode + suffix)
        return True

    def reply_late(self, now):
        return ((self.pending and now - self.pending[0][1] >= REPLY_MS)
                or (self.seq and now - self.progress >= REPLY_MS)
                or (self.check_sent is not None and now - self.check_sent >= REPLY_MS))

    def hold(self, now):
        self.seq += 1
        self.last = now
        self.pending.append((self.seq, now))
        self.write(f"drive hold {self.token} {self.seq}")

    def poll(self, now, focused, down, *, key_up=False):
        if not focused and (self.mode or self.guide):
            self.stop("Fenêtre inactive • STOP demandé")
            return
        if not self.mode:
            if self.ready_until and now >= self.ready_until:
                self.stop("Préparation expirée • Refaire les mouvements")
            return
        if not self.seq:
            if now - self.prepared_at >= 9900 or (self.mode != "check" and now >= self.ready_until):
                self.stop("Confirmation expirée • STOP demandé")
            elif self.token:
                if not down:
                    self.released = True
                elif self.released:
                    self.start = self.progress = now
                    self.guide = ""
                    self.ready_until = 0
                    self.write("drive confirm " + self.token)
                    self.hold(now)
            return
        if self.reply_late(now):
            self.stop("Retour série absent • STOP demandé")
        elif now - self.start >= 4900 or now - self.prepared_at >= 9900:
            self.stop("Limite de temps • STOP demandé")
        elif self.check_sent is not None:
            if down:
                self.stop("Nouvel appui • STOP demandé")
        elif now - self.last >= 80:
            self.stop("Retard du clavier • STOP demandé")
        elif (key_up or self.key_up_wait is not None) and down:
            self.stop("Relâchement non confirmé • STOP demandé")
        elif not down:
            # A zero GetAsyncKeyState may mean a desktop switch. Both passive
            # validation and V5.1 progression require a real Tk release too.
            # No hold can be sent while waiting for this event.
            motor = self.mode in EFFECTS and self.percent_mode and bool(self.token)
            check = self.mode == "check" and self.last - self.start >= 1000
            if not (motor or check):
                self.stop("Espace relâchée • STOP demandé")
            elif self.key_up_wait is not None and now - self.key_up_wait >= 40:
                self.stop("Relâchement non confirmé • STOP demandé")
            elif key_up and motor:
                self.stop("Espace relâchée • STOP demandé", "drive release " + self.token)
            elif key_up:
                self.check_sent = now
                token, self.token = self.token, ""
                self.write("drive checked " + token)
            elif self.key_up_wait is None:
                self.key_up_wait = now
        elif now - self.last >= 45:
            self.hold(now)

    def remember(self, data, *, snapshot=False):
        clean = sanitized_summary(data, self.profile_name)
        if not clean:
            return False
        clean["received_utc"] = datetime.now(timezone.utc).isoformat(timespec="milliseconds")
        if snapshot:
            self.snapshot = clean
            # A failed calibration retains the previous trial counter.
            if clean.get("phase") not in ("done", "abort") or clean.get("method") not in EFFECTS:
                return False
        if (clean.get("trial_id", 0) <= 0 or "min_delta_raw" not in clean or
                "max_delta_raw" not in clean):
            return False
        self.result = clean
        return True

    def receive(self, data, now):
        # Only display individual fields, never echo a line containing a token.
        if "token" in data and data.get("drive") != "prepared":
            self.stop("Réponse inattendue • STOP demandé")
            return
        # main.cpp follows a trial summary with a phase line. Only suppress
        # this immediate echo, never an abort during a new preparation.
        if self.trial_echo_pending:
            self.trial_echo_pending = False
            if (not self.mode and not self.guide and data.get("phase") == "abort" and
                    data.keys() <= {"phase", "reason", "delta_raw", "remaining_ms"}):
                return
        if "profile" in data:
            previous = self.profile_name
            self.profile = data["profile"] in (PROFILE, PROFILE_51, PROFILE_52)
            self.profile_name = data["profile"] if self.profile else ""
            self.set_limits(data)
            if not self.profile:
                self.checked = False
                self.stop("Profil incompatible • V5, V5.1 ou V5.2 requise")
                return
            if self.mode or (previous != self.profile_name and self.guide):
                self.stop("Changement d’état pendant la préparation • STOP demandé")
                return
            self.remember(data, snapshot=True)
            self.checked = bool(data.get("checked", self.checked))
            if data.get("stop_ok") == 1 and not data.get("output_enabled"):
                self.stop_pending = False
            self.status = (("V5.2" if self.profile_name == PROFILE_52 else "V5.1" if self.percent_mode else "V5") +
                           "   •   Défaut " + str(data.get("fault", "?")) +
                           "   •   Santé " + str(data.get("healthy", "?")) +
                           "   •   STOP USB " + str(data.get("stop_ok", "?")) +
                           "   •   Position " + str(data.get("steer_raw", "?")) +
                           "   •   Clavier " + ("validé" if self.checked else "à tester"))
            if data.get("fault") != "none" or not data.get("healthy"):
                if self.mode or self.guide:
                    self.stop("Défaut ou liaison indisponible • STOP demandé")
                else:
                    self.info = "Vérifier le lien et le défaut avant tout acquittement"
            elif not self.guide and not self.mode:
                self.info = "Vérifier la direction puis suivre le guide" if self.checked else BEFORE_CHECK
            return
        event = data.get("drive")
        if data.get("prepare") is False:
            if self.mode:
                self.stop("Préparation refusée • STOP demandé")
            self.guide = ""
            self.ready_until = 0
            self.info = "Préparation refusée • " + str(data.get("reason", "Consulter l’état"))
        elif event in ("active", "held"):
            # A final in-flight hold may cross a voluntary STOP. The lease
            # is already gone, so do not issue a second emergency stop.
            if not self.mode and self.stop_pending:
                return
            seq = data.get("seq")
            if (not self.pending or type(seq) is not int or seq != self.pending[0][0]
                    or event != ("active" if seq == 1 else "held") or self.reply_late(now)):
                self.stop("Retour série invalide ou tardif • STOP demandé")
                return
            self.pending.popleft()
            self.progress = now
        elif event == "checked":
            if self.check_sent is None or self.pending or self.reply_late(now):
                self.stop("Validation clavier inattendue • STOP demandé")
                return
            self.reset()
            self.checked = True
            self.stop_pending = False  # passive test, no motor command
            self.info = "Clavier validé • Vérifier la direction puis préparer le volant"
        elif event == "prepared":
            token = data.get("token")
            if not self.mode or self.seq or self.token or not isinstance(token, str) or not re.fullmatch("[0-9a-f]{32}", token) or token == "0"*32:
                self.stop("Préparation invalide • STOP demandé")
                return
            self.token = token
            if self.mode == "check":
                self.info = "Maintenir Espace 1,5 s puis relâcher • Test sans force"
            elif self.dynamic(self.mode):
                self.info = "Jante dégagée • Maintenir Espace 3,5 s maximum • Relâcher pour arrêter"
            elif self.percent_mode:
                self.info = "Jante dégagée • Maintenir Espace 2,5 s puis relâcher"
            else:
                self.info = "Jante dégagée • Maintenir Espace • Relâcher pour arrêter"
        elif "trial_id" in data and "min_delta_raw" in data:
            self.reset()
            self.guide = ""
            self.ready_until = 0
            self.set_limits(data)
            if not self.remember(data):
                self.stop("Bilan invalide • Couper le 24 V")
                return
            self.trial_echo_pending = self.result.get("phase") in (None, "abort")
            self.stop_pending = self.result.get("stop_ack") != 1
            self.info = "Essai terminé • STOP USB acquitté" if not self.stop_pending else "STOP incertain • Couper le 24 V"
        elif event in ("stopped", "refused", "expired", "error") or data.get("queued") is False or "error" in data:
            if self.mode and event != "stopped":
                self.stop("Refus • STOP demandé")
            else:
                self.reset()
                self.guide = ""
                self.ready_until = 0
            if event == "stopped":
                self.info = "Arrêt signalé • Vérifier le STOP USB"
            else:
                self.info = "Commande refusée • " + str(data.get("reason", "Consulter l’état"))
        elif data.get("phase") in GUIDE and self.guide and not self.mode:
            self.guide = data["phase"]
            remaining = max(0, min(30000, int(data.get("remaining_ms", 0))))
            if self.guide == "ready":
                self.ready_until = now + remaining
            self.info = f"{GUIDE[self.guide]}   •   Δ {data.get('delta_raw', '?')}   •   {remaining/1000:.1f} s"
        elif data.get("phase") == "abort":
            self.stop("Préparation annulée • " + str(data.get("reason", "Vérifier le volant")))
        elif "ack" in data:
            self.info = "Défaut acquitté • " + BEFORE_CHECK if data["ack"] else "Acquittement refusé"
        elif "ok" in data:
            self.info = "Commande acceptée" if data["ok"] else "Commande refusée"
        elif "steer_raw" in data:
            self.info = f"Position {data['steer_raw']}   •   Direction qualifiée {data.get('steer_qual', '?')}"

    def label(self, now):
        if self.check_sent is not None:
            return "Validation du clavier en attente"
        if self.seq:
            if self.mode == "check":
                return f"Clavier seul   •   {(now-self.start)/1000:.1f} s   •   Relâcher Espace après 1,5 s"
            level = (" • " + display_percent(self.level) if self.percent_mode else f" • Niveau {self.level}")
            hint = "Relâcher à 3,5 s ou dès mouvement imprévu" if self.dynamic(self.mode) else "Relâcher à 2,5 s ou dès mouvement imprévu" if self.percent_mode else "Relâcher Espace pour arrêter"
            return f"{self.title(self.mode)}{level}   •   {max(0, now-self.start)/1000:.1f} s   •   {hint}"
        if self.mode and self.token:
            return self.info + f"   •   {max(0, 10000-now+self.prepared_at)/1000:.1f} s"
        if self.ready_until:
            return GUIDE["ready"] + f"   •   {max(0, self.ready_until-now)/1000:.1f} s"
        if self.stop_pending:
            return self.info + " • STOP USB non confirmé"
        return self.info


class Keys:
    """Vérifier la vraie fenêtre Win32 de Tk, y compris depuis Windows Terminal."""

    def __init__(self, widget):
        from ctypes import wintypes as w
        u = ctypes.WinDLL("user32", use_last_error=True)
        self.down = u.GetAsyncKeyState
        self.down.argtypes, self.down.restype = [ctypes.c_int], ctypes.c_short
        self.foreground = u.GetForegroundWindow
        self.foreground.argtypes, self.foreground.restype = [], w.HWND
        u.GetAncestor.argtypes, u.GetAncestor.restype = [w.HWND, w.UINT], w.HWND
        self.window = u.GetAncestor(widget.winfo_id(), 2)  # GA_ROOT
        if not self.window:
            raise OSError("Fenêtre Windows indisponible")

    def focused(self):
        return self.window == self.foreground()

    def space(self):
        return bool(self.down(0x20) & 0x8000)


def panel(root, port, log_dir="ffb-logs"):
    import tkinter as tk
    from tkinter import ttk

    def write(line):
        packet = (line + "\n").encode("ascii")
        if port.write(packet) != len(packet):
            raise OSError("Transmission incomplète")

    drive = Drive(write)
    history = TrialLog(log_dir)
    root.title("G29   •   Banc FFB   •   " + port.port)
    root.configure(background="#132431")
    frame = tk.Frame(root, bg="#132431", padx=12, pady=6)
    frame.pack(fill="both", expand=True)

    def label(text="", size=11, color="#eaf4fb"):
        obj = tk.Label(frame, text=text, bg="#132431", fg=color, justify="left", anchor="w",
                       font=("Segoe UI", size), wraplength=760)
        obj.pack(fill="x", pady=3)
        return obj

    label("G29    /    BANC FFB    •    " + port.port, 17)
    label("Voiture hors tension. Ne pas tenir le volant pendant l’effet. Coupure 24 V accessible. Échap demande STOP.", 10, "#ffd080")
    status = label("Connexion…", 10)
    guide = label(size=14, color="#54e3de")
    guide.configure(height=2)
    root.update_idletasks()
    keys = Keys(root)
    buttons = []
    level_buttons = []
    level_var = tk.IntVar(master=root, value=0)
    shown_profile = None
    shown_limits = None
    connected = True

    def shutdown():
        nonlocal connected
        connected = False
        drive.reset()
        try:
            # End any partial line before the emergency command.
            write("\nSTOP")
        except Exception:
            pass
        try:
            port.close()
        except Exception:
            pass

    def failure(*_):
        shutdown()
        guide.configure(text="Liaison interrompue • Couper le 24 V puis fermer la fenêtre", fg="#ffb799")
        for button, _ in buttons:
            button.configure(state="disabled")
        for button in level_buttons:
            button.configure(state="disabled")

    def command(name):
        if not connected:
            return
        if name in ("STOP", "ffb_stop"):
            drive.stop("STOP demandé", "STOP" if drive.mode else name)
        elif drive.mode or (not drive.profile and name != "sv_status"):
            return
        elif name in MODES:
            drive.tune = tuple(int(s.get()) for s in sliders)
            drive.prepare(name, clock_ms(), keys.focused(), keys.space(), level_var.get())
        elif name == "pulse_prepare":
            if not drive.checked or drive.guide or not keys.focused() or keys.space():
                return
            drive.guide = "waiting"
            drive.ready_until = 0
            drive.info = "Attente du guide • Pédales et boutons relâchés, volant centré"
            write(name)
        else:
            write(name)

    def row(items):
        bar = tk.Frame(frame, bg="#132431")
        bar.pack(fill="x", pady=5)
        for name, title in items:
            button = ttk.Button(bar, text=title, takefocus=False, command=lambda n=name: command(n))
            # Space must never press a Tk button, even on autorepeat.
            button.bind("<KeyPress-space>", lambda e: "break")
            button.pack(side="left", expand=True, fill="x", padx=3, ipady=5)
            buttons.append((button, name))

    row([("sv_status", "État"), ("get_report", "Lire USB"), ("sv_ack", "Acquitter"),
         ("steer_display_on", "0   Activer direction"), ("decoded", "Position")])
    row([("check", "1   Tester le clavier sans force"), ("pulse_prepare", "2   Vérifier gauche / droite / centre")])
    limits = tk.Frame(frame, bg="#132431")
    limits.pack(fill="x", pady=4)
    level_label = tk.Label(limits, fg="#eaf4fb", bg="#132431", font=("Segoe UI", 10))
    level_label.pack(side="left")
    instruction = label(size=10)
    controls = tk.Frame(frame, bg="#132431")
    sliders = []
    for caption, initial in (("Rappel", 5), ("Amortissement", 3), ("Frottements", 0)):
        s = tk.Scale(controls, label=caption, from_=0, to=9, orient="horizontal",
                     bg="#132431", fg="white", highlightthickness=0, takefocus=False, length=160)
        s.set(initial)
        s.pack(side="left", fill="x", expand=True)
        sliders.append(s)
    row([(k, MODES[k]) for k in EFFECTS])

    def sync_profile():
        nonlocal shown_profile, shown_limits
        if drive.profile_name != shown_profile:
            shown_profile = drive.profile_name
            if shown_profile == PROFILE_52:
                controls.pack(fill="x", before=instruction)
            else:
                controls.pack_forget()
            for b in level_buttons:
                b.destroy()
            level_buttons.clear()
            level_var.set(50 if drive.percent_mode else 6)
            level_label.configure(text="3    Plafond de commande" if drive.percent_mode else "3    Niveau brut")
            steps = PERCENT_STEPS if drive.percent_mode else RAW_STEPS
            for level in steps:
                title = display_percent(level) if drive.percent_mode else str(level)
                b = tk.Radiobutton(limits, text=title, value=level, variable=level_var, indicatoron=False,
                                   selectcolor="#65e5de", width=6, takefocus=False, font=("Segoe UI", 10))
                b.bind("<KeyPress-space>", lambda e: "break")
                b.pack(side="left", padx=2)
                level_buttons.append(b)
            instruction.configure(text=(
                "4    Réglages S3 pour rappel et retour uniquement • Espace 3,5 s • Forces fixes 2,5 s"
                if shown_profile == PROFILE_52 else
                "4    Force + pour tester le seuil. Montée en 2 s. Maintenir Espace 2,5 s puis relâcher."
                if drive.percent_mode else
                "4    Choisir un effet puis maintenir Espace. Maximum 5 s. Aucune reprise automatique."))
        if shown_limits != (shown_profile, drive.limits):
            shown_limits = (shown_profile, drive.limits.copy())
            for button, name in buttons:
                if name in EFFECTS:
                    suffix = ""
                    if drive.percent_mode:
                        suffix = ("\nmax. " + display_percent(drive.limits[name])
                                  if name in drive.limits else "\nLire l’état")
                    button.configure(text=drive.title(name) + suffix)

    tk.Button(frame, text="STOP    •    Échap", bg="#a62532", fg="white", activebackground="#c73543",
              activeforeground="white", font=("Segoe UI", 13, "bold"), takefocus=False,
              command=lambda: command("STOP")).pack(fill="x", ipady=4, pady=6)
    row([("ffb_stop", "Annuler la préparation et arrêter les effets (ffb_stop)")])
    results = label("Déplacement mesuré depuis le début de l’essai, en unités du capteur", 10)
    graph = tk.Canvas(frame, height=62, bg="#0b1922", highlightthickness=0)
    graph.pack(fill="x")
    displayed = None

    def copy_last():
        if drive.mode or drive.guide:
            return
        result = drive.result or drive.snapshot
        if result:
            try:
                root.clipboard_clear()
                root.clipboard_append(json.dumps(result, ensure_ascii=False, separators=(",", ":")))
                copy_button.configure(text="Bilan copié")
            except tk.TclError:
                copy_button.configure(text="Réessayer la copie")

    export = tk.Frame(frame, bg="#132431")
    export.pack(fill="x", pady=5)
    copy_button = ttk.Button(export, text="Copier le bilan", takefocus=False, command=copy_last)
    copy_button.pack(side="left", ipady=4)
    path_info = tk.Label(export, text="Journal après essai  •  " + str(history.path),
                         wraplength=590, justify="left", anchor="w", font=("Segoe UI", 9),
                         bg="#132431", fg="#eaf4fb")
    path_info.pack(side="left", padx=8)

    def draw(result):
        lo, hi = result["min_delta_raw"], result["max_delta_raw"]
        stop = (f"STOP USB acquitté à t = {result.get('stop_ack_ms', '?')} ms"
                if result.get("stop_ack") == 1 else "STOP USB non confirmé")
        requested = display_percent(result["requested_permille"]) if "requested_permille" in result else ""
        peak = f"Pic brut {result.get('peak', '?')}"
        if "peak_permille" in result:
            peak += " (" + display_percent(result["peak_permille"]) + ")"
        method = drive.title(result.get("method"))
        results.configure(text=(f"Essai {result['trial_id']}  •  {method} {requested}  •  Actualisations {result.get('updates', '?')}"
                                 f"  •  {peak}  •  {stop}  •  {result.get('reason', '?')}"))
        graph.delete("all")
        mid = graph.winfo_width() / 2
        scale = max(1, mid - 75) / max(20, abs(lo), abs(hi))
        graph.create_line(mid, 5, mid, 34, fill="#ffffff")
        graph.create_line(mid+lo*scale, 20, mid+hi*scale, 20, fill="#54e3de", width=9, capstyle="round")
        graph.create_text(mid, 46, text=f"Écart brut    {lo:+d}   à   {hi:+d}     •     référence 0", fill="#ffffff")

    def focus_changed(_):
        if connected and not keys.focused():
            drive.poll(clock_ms(), False, False)

    def release(_):
        if connected and drive.seq:
            drive.poll(clock_ms(), keys.focused(), keys.space(), key_up=True)

    def close():
        shutdown()
        root.destroy()

    root.bind("<FocusOut>", focus_changed)
    root.bind("<KeyRelease-space>", release)
    root.bind("<Escape>", lambda _: command("STOP"))
    root.protocol("WM_DELETE_WINDOW", close)
    root.report_callback_exception = failure
    incoming = bytearray()

    def tick():
        nonlocal displayed
        if not connected:
            return
        now = clock_ms()
        drive.poll(now, keys.focused(), keys.space())
        incoming.extend(port.read(min(4096, port.in_waiting)))
        while b"\n" in incoming:
            line, _, tail = incoming.partition(b"\n")
            incoming[:] = tail
            line = line.strip()
            if line.startswith(b"ESP-ROM:"):
                drive.stop("Redémarrage détecté • Lire l’état")
                drive.profile = drive.checked = False
                drive.profile_name = ""
                drive.limits = {}
                history.last_id = None
            if line.startswith(b"{"):
                data = json.loads(line.decode("utf-8"))
                if not isinstance(data, dict):
                    raise ValueError("Format série invalide")
                drive.receive(data, clock_ms())
        if len(incoming) > 4096:
            raise ValueError("Ligne trop longue")
        sync_profile()
        guide.configure(text=drive.label(now))
        if drive.seq:
            status.configure(text="Test du clavier sans force" if drive.mode == "check" else "Effet demandé • Jante dégagée")
        else:
            status.configure(text="STOP demandé • En attente de confirmation USB" if drive.stop_pending else drive.status)
        steps = PERCENT_STEPS if drive.percent_mode else RAW_STEPS
        for button, level in zip(level_buttons, steps):
            enabled = drive.profile and not drive.mode and any(drive.level_allowed(m, level) for m in EFFECTS)
            button.configure(state="normal" if enabled else "disabled")
        for button, name in buttons:
            enabled = not drive.mode and (drive.profile or name == "sv_status")
            if name in ("sv_status", "ffb_stop"):
                enabled = name == "ffb_stop" or not drive.mode
            elif name == "pulse_prepare":
                enabled &= drive.checked and not drive.guide
            elif name in MODES and name != "check":
                enabled &= drive.checked and drive.ready_until > now and drive.level_allowed(name, level_var.get())
            elif drive.guide:
                enabled = False
            button.configure(state="normal" if enabled else "disabled")
        for slider in sliders:
            slider.configure(state="disabled" if drive.mode else "normal")
        can_copy = not drive.mode and not drive.guide and (drive.result or drive.snapshot)
        copy_button.configure(state="normal" if can_copy else "disabled")
        if drive.result is not displayed and not drive.mode:
            displayed = drive.result
            draw(displayed)
            copy_button.configure(text="Copier le bilan")
            try:
                history.append(displayed)
                path_info.configure(text="Journal  •  " + str(history.path))
            except OSError:
                path_info.configure(text="Journal indisponible. Utiliser « Copier le bilan ».")
        root.after(8, tick)

    root.after(1500, lambda: write("sv_status") if connected and not drive.mode else None)
    root.after(8, tick)


def main():
    parser = argparse.ArgumentParser(description="Banc local G29 • Windows")
    parser.add_argument("--port", default="COM6")
    parser.add_argument("--log-dir", default="ffb-logs", help="Dossier des bilans JSONL, ffb-logs par défaut")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("Windows requis pour vérifier la fenêtre et la touche Espace")
    try:
        import tkinter as tk
        import serial
    except ImportError:
        parser.error("Installer Tk avec Python et pyserial via python -m pip install pyserial")
    try:
        root = tk.Tk()
        port = serial.Serial(port=None, baudrate=115200, timeout=0, write_timeout=0.025)
        port.port = args.port
        port.dtr = port.rts = False
        port.open()
    except Exception:
        parser.error("Ouverture impossible. Fermer Miniterm, vérifier le port et Tk.")
    try:
        panel(root, port, args.log_dir)
        root.mainloop()
    finally:
        if port.is_open:
            try:
                port.write(b"\nSTOP\n")
            finally:
                port.close()


if __name__ == "__main__":
    main()
