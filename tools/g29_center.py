"""Panneau Windows du banc V5.3. python tools/g29_center.py --port COM6"""
import argparse
from collections import deque
import json
import re
import sys

if __package__:
    from .g29_drive import Keys, clock_ms
else:
    from g29_drive import Keys, clock_ms

PROFILE = "G29_FFB_DRIVE_V5_3"
DEADLINE = 180
DURATION = 29000


def integer(value, low, high):
    return type(value) is int and low <= value <= high


def summary(data):
    """Only copy measurements, never the challenge or the serial buffer."""
    result = {"profile": PROFILE}
    for key in ("trial_id", "epoch", "stop_epoch", "errors", "updates", "peak", "play_ack",
                "stop_request_ms", "stop_ack_ms", "stop_ack", "stop_ok", "healthy", "max_gap_ms",
                "step_raw", "step_dt_ms", "step_limit_raw",
                "samples", "origin_raw", "min_delta_raw", "max_delta_raw", "requested_permille",
                "peak_permille", "center_raw", "steer_raw", "angle10", "clip", "qualified"):
        if integer(data.get(key), -65535, 0xffffffff):
            result[key] = data[key]
    for key in ("phase", "reason", "fault", "method"):
        if isinstance(data.get(key), str) and re.fullmatch("[a-z_]{1,28}", data[key]):
            result[key] = data[key]
    return result


class Center:
    """Single writer. No worker thread may keep a spring alive if Tk stops."""
    def __init__(self, write):
        self.write = write
        self.gain = 10
        self.state = "idle"
        self.status = {}
        self.status_at = self.poll_at = self.aux_at = -10000
        self.await_state = False
        self.pending = deque()
        self.angle = None
        self.clip = None
        self.token = ""
        self.live = False
        self.result = None
        self.notice = ""
        self.cooldown = 0
        self.since = self.last_tick = self.started = self.seq = self.last_tx = 0

    @property
    def busy(self):
        return self.state not in ("idle", "stop")

    def healthy(self, now):
        s = self.status
        return (self.state == "idle" and now >= self.cooldown and now-self.status_at < 600
                and s.get("profile") == PROFILE and s.get("healthy") == 1
                and s.get("stop_ok") == 1 and s.get("output_enabled") is False
                and s.get("phase") in ("idle", "done", "abort")
                and integer(s.get("epoch"), 1, 0xffffffff))

    def can_start(self, now):
        return (self.healthy(now) and self.status.get("fault") == "none"
                and self.status.get("qualified") == 1 and self.angle is not None
                and self.centered()
                and integer(self.gain, 1, 100))

    def centered(self):
        raw = self.status.get("steer_raw")
        center = self.status.get("axis_center")
        return (abs(raw-center) <= 200 if integer(raw, 0, 65535) and integer(center, 0, 65535)
                else self.angle is not None and abs(self.angle) <= 25)

    def can_ack(self, now):
        return self.healthy(now) and self.status.get("fault") in ("usb", "reset")

    def ack(self, now):
        if self.can_ack(now):
            self.status = {}
            self.cooldown = now + 250
            self.write("sv_ack")

    def set_gain(self, gain, now):
        if self.state == "token" and gain != self.gain:
            self.stop(now, "Gain modifié pendant la confirmation")
        self.gain = gain if integer(gain, 0, 100) else 0
        if not self.gain and self.busy:
            self.stop(now, "Gain à zéro")

    def start(self, now, focused):
        if not focused or not self.can_start(now):
            return False
        self.notice = ""
        self.result = None
        self.last_tick = self.since = now
        self.seq = 0
        # A previous status reply can be in flight when the user clicks.
        if self.await_state:
            self.state = "verify"
        else:
            self.prepare(now)
        return True

    def prepare(self, now):
        self.state = "queue"
        self.since = now
        self.write("pulse_prepare")

    def stop(self, now, why):
        self.state = "stop"
        self.status = {}
        self.await_state = False
        self.live = False
        self.pending.clear()
        self.clip = None
        self.token = ""
        self.notice = why
        self.since = self.poll_at = now
        self.cooldown = now + 550
        self.write("STOP")

    def hold(self, now):
        self.seq += 1
        self.last_tx = now
        self.pending.append((self.seq, now))
        self.write(f"drive hold {self.token} {self.seq} {self.gain}")

    def check(self, now, focused):
        if not focused:
            return "Fenêtre inactive"
        if now-self.last_tick >= 100:
            return "Retard du panneau"
        if not integer(self.gain, 1, 100):
            return "Gain invalide"
        if self.state == "running":
            if now-self.started >= DURATION:
                return "Fin des 29 s"
            if self.pending and now-self.pending[0][1] >= DEADLINE:
                return "Réponse tardive"
        elif now-self.since >= (2000 if self.state == "center" else DEADLINE):
            return "Délai de préparation dépassé"
        return ""

    def poll(self, now, focused):
        if not self.busy:
            if now-self.poll_at >= 300:
                self.poll_at = now
                self.await_state = True
                self.write("sv_status")
            return
        why = self.check(now, focused)
        if why:
            return self.stop(now, why)
        self.last_tick = now
        if self.state == "running" and now-self.last_tx >= 50:
            self.hold(now)

    def receive(self, data, now, focused):
        if self.busy:
            why = self.check(now, focused)
            if why:
                return self.stop(now, why)
        if "profile" in data:
            if self.busy and self.state != "verify":
                return self.stop(now, "État inattendu")
            verify = self.state == "verify"
            epoch = self.status.get("epoch")
            self.await_state = False
            self.status = data
            self.status_at = now
            angle = data.get("angle10") if data.get("steer_raw") != -1 else None
            self.angle = angle if integer(angle, -9000, 9000) else None
            if verify:
                self.state = "idle"
                if not self.can_start(now) or epoch != data.get("epoch"):
                    return self.stop(now, "État modifié")
                return self.prepare(now)
            if data["profile"] != PROFILE:
                return
            if self.state == "stop" and data.get("stop_ok") == 1 and data.get("output_enabled") is False:
                self.state = "idle"
                self.clip = 0
            elif self.state == "idle" and data.get("output_enabled") is True:
                return self.stop(now, "Sortie imprévue")
            if self.state == "idle" and now-self.aux_at >= 1000:
                if self.healthy(now) and data.get("fault") == "none" and data.get("qualified") == 0:
                    self.aux_at = now
                    self.write("steer_display_on")
                elif data.get("healthy") == 0 and data.get("stop_ok") == 1:
                    self.aux_at = now
                    self.write("get_report")
            return
        if "trial_id" in data and "stop_ack" in data and self.status.get("profile", PROFILE) == PROFILE:
            if self.busy:
                self.stop(now, "Essai terminé par la station")
            self.result = summary(data)
            self.result["gain_ui"] = self.gain
            return
        if not self.busy:
            return
        event = data.get("drive")
        phase = data.get("phase")
        if (event in ("error", "expired", "refused", "stopped") or "error" in data
                or data.get("prepare") is False or data.get("queued") is False
                or phase in ("abort", "done")):
            return self.stop(now, "Arrêt ou refus de la station")
        if self.state == "queue" and data.get("queued") is True:
            self.state = "center"
            self.since = now
        elif self.state == "center" and phase == "ready":
            self.state = "token"
            self.since = now
            self.write(f"drive prepare center {self.gain}")
        elif self.state == "token" and event == "prepared":
            token = data.get("token")
            if not isinstance(token, str) or not re.fullmatch("[a-f0-9]{32}", token) or token == "0"*32:
                return self.stop(now, "Confirmation invalide")
            self.token = token
            self.started = now
            self.state = "running"
            self.write("drive confirm " + token)
            self.hold(now)
        elif self.state == "running" and event in ("active", "held"):
            seq = data.get("seq")
            if (not self.pending or type(seq) is not int or seq != self.pending[0][0]
                    or (event == "active") != (seq == 1)
                    or not integer(data.get("angle10"), -1350, 1350)
                    or not integer(data.get("clip"), 0, 255)
                    or not integer(data.get("live"), 0, 1)
                    or (self.live and not data["live"])):
                return self.stop(now, "Retour de maintien invalide")
            self.pending.popleft()
            self.angle = data["angle10"]
            self.clip = data["clip"]
            self.live = bool(data["live"])
        elif event or phase == "ready":
            self.stop(now, "Séquence inattendue")

    def caption(self, now):
        if self.state == "stop":
            if now-self.since >= 1000:
                return "STOP non confirmé • Couper le 24 V"
            return "STOP demandé • Attente de la station"
        if self.busy:
            if self.live:
                return f"Rappel actif   •   {(DURATION-now+self.started)/1000:.1f} s restantes"
            if self.state == "running" and self.clip:
                return "Tourner doucement • Attente du premier mouvement"
            return "Rester au centre • Vérification en cours"
        if now-self.status_at >= 600:
            return "En attente de la station sur le port série"
        if self.status.get("profile") != PROFILE:
            return "Profil incompatible • V5.3 requise"
        if self.can_ack(now):
            return f"Défaut {self.status['fault']} • Vérifier avant d’acquitter"
        if self.status.get("fault") != "none":
            return "Défaut " + str(self.status.get("fault", "?")) + " • Vérifier la station"
        if not self.healthy(now):
            return "En attente du volant et du STOP USB"
        if self.status.get("qualified") != 1:
            return "Vérifier la direction et le CYD sur Conduite"
        if not self.centered():
            return "Replacer le volant au centre avant l’activation"
        if not self.gain:
            return "Rappel désactivé • Gain à zéro"
        return "Prêt • Volant centré et jante dégagée au départ"


def panel(root, port):
    import tkinter as tk

    def send(line):
        packet = (line+"\n").encode("ascii")
        if port.write(packet) != len(packet):
            raise OSError("Écriture incomplète")

    c = Center(send)
    bg, ink, muted = "#10212d", "#eff6fa", "#b8cbd8"
    teal, peach, red = "#62e9cf", "#ffc68b", "#af3443"
    root.title(f"G29   •   Recentrage V5.3   •   {port.port}")
    root.configure(background=bg, padx=20, pady=14)
    root.minsize(540, 420)

    def label(parent, text="", color=ink, size=11, bold=False, **options):
        return tk.Label(parent, text=text, bg=bg, fg=color, anchor="w", justify="left",
                        font=("Segoe UI", size, "bold" if bold else "normal"), **options)

    def row():
        frame = tk.Frame(root, bg=bg)
        frame.pack(fill="x", pady=4)
        return frame

    header = row()
    label(header, "Retour au centre", size=18, bold=True).pack(side="left")
    label(header, "G29   /   270°   /   "+port.port, muted, 10).pack(side="right")
    caption = label(root, color=teal, size=12, bold=True)
    caption.pack(fill="x", pady=5)
    dial = tk.Canvas(root, height=70, width=545, bg="#172f40", highlightthickness=0)
    dial.pack(fill="x", pady=3)
    power = row()
    label(power, "Gain du ressort", size=12).pack(side="left")
    pct = label(power, color=teal, size=14, bold=True)
    pct.pack(side="right")
    scale = tk.Scale(root, from_=0, to=100, resolution=1, orient="horizontal",
                     showvalue=False, sliderlength=22, width=18, relief="flat",
                     bg=teal, troughcolor="#315064", activebackground="#fafbff",
                     highlightthickness=0, borderwidth=0, takefocus=False)
    scale.set(c.gain)
    scale.configure(command=lambda value: c.set_gain(int(value), clock_ms()))
    scale.pack(fill="x")
    bar = row()
    label(bar, "0 %  ·  Arrêt", muted, 10).pack(side="left")
    clip = label(bar, color=muted, size=10)
    clip.pack(side="right")

    # A pointer click is the only activation path. Space/Enter must not toggle the motor.
    action = label(root, size=14, bold=True, height=2)
    action.configure(anchor="center")
    action.pack(fill="x", pady=6)
    note = label(root, color=muted, size=10)
    note.pack(fill="x")
    label(root, "Échap pour arrêter  •  Session de 29 s au premier plan\n"
          "Voiture déconnectée. Garder la coupure 24 V accessible.", peach, 10).pack(fill="x", pady=4)
    row_end = row()
    root.update_idletasks()
    keys = Keys(root)
    connected = True

    def toggle(_):
        if not connected:
            return
        now = clock_ms()
        if c.busy or c.state == "stop":
            c.stop(now, "Arrêt demandé")
        elif action.cget("text") == "Activer le rappel" and action.cget("cursor") == "hand2":
            c.start(now, keys.focused())

    def copy():
        if not c.busy and c.result:
            root.clipboard_clear()
            root.clipboard_append(json.dumps(c.result, separators=(",", ":")))
            copy_button.configure(text="Bilan copié")

    ack = tk.Button(row_end, text="Acquitter le défaut", takefocus=False,
                    command=lambda: c.ack(clock_ms()), state="disabled")
    copy_button = tk.Button(row_end, text="Copier le bilan", command=copy,
                            takefocus=False, state="disabled")
    ack.pack(side="left")
    copy_button.pack(side="right")

    def escape(_):
        if connected:
            c.stop(clock_ms(), "Arrêt demandé")

    def blur(_):
        if connected and c.busy and not keys.focused():
            c.stop(clock_ms(), "Fenêtre inactive")

    def shutdown():
        nonlocal connected
        connected = False
        try:
            port.write(b"\nSTOP\n")
        except OSError:
            pass

    def failure(*_):
        shutdown()
        caption.configure(text="Liaison interrompue • Couper le 24 V", fg=peach)
        action.configure(text="STOP non confirmé", bg=red, fg=ink)
        scale.configure(state="disabled")
        ack.configure(state="disabled")
        note.configure(text="Fermer et relancer le panneau après vérification.")

    def close():
        shutdown()
        root.destroy()

    action.bind("<ButtonPress-1>", toggle)
    root.bind("<Escape>", escape)
    root.bind("<FocusOut>", blur)
    root.protocol("WM_DELETE_WINDOW", close)
    root.report_callback_exception = failure
    incoming = bytearray()
    last_render = -100

    def render(now):
        caption.configure(text=c.caption(now), fg=peach if c.state == "stop" else teal)
        pct.configure(text=f"{c.gain} %")
        clip.configure(text="Limite USB (CLIP)    " +
                       (f"{c.clip} / 255" if c.clip is not None else "—"))
        if c.busy or c.state == "stop":
            action.configure(text="STOP    •    Échap", bg=red, fg=ink, cursor="hand2")
        else:
            ok = c.can_start(now)
            action.configure(text="Activer le rappel", bg=teal if ok else "#334955",
                             fg=bg if ok else muted, cursor="hand2" if ok else "")
        ack.configure(state="normal" if c.can_ack(now) else "disabled")
        copy_button.configure(state="normal" if not c.busy and c.result else "disabled")
        if not c.result:
            copy_button.configure(text="Copier le bilan")
        note.configure(text=c.notice or "La hausse du gain est progressive. Zéro demande le STOP.")
        dial.delete("all")
        w = dial.winfo_width()
        mid = w/2
        dial.create_line(32, 46, w-32, 46, fill="#506c7a", width=4)
        dial.create_text(32, 20, text="−135°", fill=muted)
        dial.create_text(w-32, 20, text="+135°", fill=muted)
        dial.create_line(mid, 34, mid, 58, fill=ink)
        a = c.angle if c.busy or now-c.status_at < 600 else None
        if a is not None:
            x = mid+(mid-32)*max(-1350, min(1350, a))/1350
            dial.create_line(mid, 46, x, 46, fill=teal, width=4)
            dial.create_oval(x-6, 40, x+6, 52, fill=teal, outline="")
        dial.create_text(mid, 17, text="Position estimée   " +
                         (f"{a/10:+.1f}°".replace(".", ",") if a is not None else "—"),
                         fill=ink, font=("Segoe UI", 11, "bold"))

    def tick():
        nonlocal last_render
        if not connected:
            return
        incoming.extend(port.read(min(4096, port.in_waiting)))
        while b"\n" in incoming:
            line, _, tail = incoming.partition(b"\n")
            incoming[:] = tail
            line = line.strip()
            if b"ESP-ROM:" in line:
                c.stop(clock_ms(), "Redémarrage de la S3")
            elif line.startswith(b"{"):
                data = json.loads(line.decode("utf-8"))
                if not isinstance(data, dict):
                    raise ValueError("Format série invalide")
                c.receive(data, clock_ms(), keys.focused())
        if len(incoming) > 4096:
            raise ValueError("Ligne trop longue")
        now = clock_ms()
        c.poll(now, keys.focused())
        if now-last_render >= 40:
            render(now)
            last_render = now
        root.after(8, tick)

    tick()


def main():
    parser = argparse.ArgumentParser(description="G29 • Recentrage S3 V5.3 sous Windows")
    parser.add_argument("--port", default="COM6")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("Windows requis pour contrôler le premier plan")
    try:
        import tkinter as tk
        import serial
    except ImportError:
        parser.error("Installer Tk et pyserial dans cet environnement Python")
    root = tk.Tk()
    port = serial.Serial(port=None, baudrate=115200, timeout=0, write_timeout=0.025)
    port.port = args.port
    port.dtr = port.rts = False
    try:
        port.open()
    except OSError:
        parser.error("Fermer Miniterm et vérifier le port série")
    try:
        panel(root, port)
        root.mainloop()
    finally:
        try:
            port.write(b"\nSTOP\n")
        finally:
            port.close()


if __name__ == "__main__":
    main()
