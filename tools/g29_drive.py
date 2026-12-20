"""Banc local G29 sous Windows. python tools/g29_drive.py --port COM6

Fermer Miniterm. La station assure sa propre expiration du maintien.
Aucun enregistrement des lignes série ou des jetons.
"""
import argparse
from collections import deque
import ctypes
import json
import re
import sys
import time

PROFILE = "G29_FFB_DRIVE_V5"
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


class Drive:
    """Machine locale sans reprise automatique, horloge monotone en ms."""

    def __init__(self, write):
        self.write = write
        self.profile = False
        self.checked = False
        self.guide = ""
        self.ready_until = 0
        self.info = "Attente du profil V5"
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

    def stop(self, why, command="STOP"):
        # Invalidate first, even on a write failure. No renewal from an old line.
        self.reset()
        self.guide = ""
        self.ready_until = 0
        self.info = why
        self.stop_pending = True
        self.write(command)

    def prepare(self, mode, now, focused, down, level=6):
        if type(level) is not int or not 1 <= level <= 6:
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
        self.write("drive prepare " + mode + (f" {level}" if mode != "check" and level != 6 else ""))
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
            # A zero GetAsyncKeyState may mean a desktop switch. Check requires
            # a real Tk key-up too. Never renew while waiting for that event.
            if self.mode != "check" or self.last - self.start < 1000:
                self.stop("Espace relâchée • STOP demandé")
            elif self.key_up_wait is not None and now - self.key_up_wait >= 40:
                self.stop("Relâchement non confirmé • STOP demandé")
            elif key_up:
                self.check_sent = now
                token, self.token = self.token, ""
                self.write("drive checked " + token)
            elif self.key_up_wait is None:
                self.key_up_wait = now
        elif now - self.last >= 45:
            self.hold(now)

    def receive(self, data, now):
        # Only display individual fields, never echo a line containing a token.
        if "token" in data and data.get("drive") != "prepared":
            self.stop("Réponse inattendue • STOP demandé")
            return
        if "profile" in data:
            self.profile = data["profile"] == PROFILE
            if not self.profile:
                self.checked = False
                self.stop("Profil incompatible • V5 requise")
                return
            self.checked = bool(data.get("checked", self.checked))
            if data.get("stop_ok") == 1 and not data.get("output_enabled"):
                self.stop_pending = False
            self.status = ("Défaut " + str(data.get("fault", "?")) +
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
            self.info = ("Maintenir Espace 1,5 s puis relâcher • Test sans force"
                         if self.mode == "check" else "Jante dégagée • Maintenir Espace • Relâcher pour arrêter")
        elif "trial_id" in data and "min_delta_raw" in data:
            self.reset()
            self.guide = ""
            self.ready_until = 0
            self.result = {k: data.get(k, "?") for k in (
                "trial_id", "min_delta_raw", "max_delta_raw", "stop_ack", "stop_ack_ms", "updates", "peak", "reason")}
            self.stop_pending = data.get("stop_ack") != 1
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
            level = f" • Niveau {self.level}" if self.level else ""
            return f"{MODES[self.mode]}{level}   •   {max(0, now-self.start)/1000:.1f} s   •   Relâcher Espace pour arrêter"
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


def panel(root, port):
    import tkinter as tk
    from tkinter import ttk

    def write(line):
        packet = (line + "\n").encode("ascii")
        if port.write(packet) != len(packet):
            raise OSError("Transmission incomplète")

    drive = Drive(write)
    root.title("G29   •   Banc FFB V5   •   " + port.port)
    root.configure(background="#132431")
    frame = tk.Frame(root, bg="#132431", padx=22, pady=17)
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
    level_var = tk.IntVar(master=root, value=6)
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
    tk.Label(limits, text="3    Plafond brut", fg="#eaf4fb", bg="#132431", font=("Segoe UI", 10)).pack(side="left")
    for level in range(1, 7):
        button = tk.Radiobutton(limits, text=str(level), value=level, variable=level_var, indicatoron=False,
                                selectcolor="#65e5de", width=4, takefocus=False, font=("Segoe UI", 10))
        button.bind("<KeyPress-space>", lambda e: "break")
        button.pack(side="left", padx=3)
        level_buttons.append(button)
    tk.Label(limits, text="Ressort • clip = 2 × niveau", fg="#eaf4fb", bg="#132431",
             font=("Segoe UI", 10)).pack(side="left", padx=8)
    label("4    Choisir un effet puis maintenir Espace. Maximum 5 s. Aucune reprise automatique.", 10)
    row([(k, v) for k, v in MODES.items() if k != "check"])
    tk.Button(frame, text="STOP    •    Échap", bg="#a62532", fg="white", activebackground="#c73543",
              activeforeground="white", font=("Segoe UI", 13, "bold"), takefocus=False,
              command=lambda: command("STOP")).pack(fill="x", ipady=4, pady=6)
    row([("ffb_stop", "Annuler la préparation et arrêter les effets (ffb_stop)")])
    results = label("Déplacement mesuré depuis le début de l’essai, en unités du capteur", 10)
    graph = tk.Canvas(frame, height=62, bg="#0b1922", highlightthickness=0)
    graph.pack(fill="x")
    displayed = None

    def draw(result):
        lo, hi = int(result["min_delta_raw"]), int(result["max_delta_raw"])
        stop = f"STOP USB acquitté à t = {result['stop_ack_ms']} ms" if result["stop_ack"] == 1 else "STOP USB non confirmé"
        results.configure(text=(f"Essai {result['trial_id']}   •   Mises à jour {result['updates']}   •   Pic brut {result['peak']}"
            f"   •   {stop}   •   {result['reason']}"))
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
            if line.startswith(b"{"):
                data = json.loads(line.decode("utf-8"))
                if not isinstance(data, dict):
                    raise ValueError("Format série invalide")
                drive.receive(data, clock_ms())
        if len(incoming) > 4096:
            raise ValueError("Ligne trop longue")
        guide.configure(text=drive.label(now))
        if drive.seq:
            status.configure(text="Test du clavier sans force" if drive.mode == "check" else "Effet demandé • Jante dégagée")
        else:
            status.configure(text="STOP demandé • En attente de confirmation USB" if drive.stop_pending else drive.status)
        for button in level_buttons:
            button.configure(state="disabled" if drive.mode else "normal")
        for button, name in buttons:
            enabled = not drive.mode and (drive.profile or name == "sv_status")
            if name in ("sv_status", "ffb_stop"):
                enabled = name == "ffb_stop" or not drive.mode
            elif name == "pulse_prepare":
                enabled &= drive.checked and not drive.guide
            elif name in MODES and name != "check":
                enabled &= drive.checked and drive.ready_until > now
            elif drive.guide:
                enabled = False
            button.configure(state="normal" if enabled else "disabled")
        if drive.result is not displayed:
            displayed = drive.result
            draw(displayed)
        root.after(8, tick)

    root.after(1500, lambda: write("sv_status") if connected and not drive.mode else None)
    root.after(8, tick)


def main():
    parser = argparse.ArgumentParser(description="Banc local G29 • Windows")
    parser.add_argument("--port", default="COM6")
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
        panel(root, port)
        root.mainloop()
    finally:
        if port.is_open:
            try:
                port.write(b"\nSTOP\n")
            finally:
                port.close()


if __name__ == "__main__":
    main()
