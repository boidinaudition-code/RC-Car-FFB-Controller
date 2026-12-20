"""Interactive passive bench. No commands are sent automatically."""
import sys
import threading
import time


class Timing:
    def __init__(self):
        self.start = None
        self.rom = None
        self.armed = False

    def observe(self, line, now):
        if self.armed and '"queued":false' in line:
            self.armed = False
        if self.armed and '"queued":true' in line and '"output_enabled":false' in line:
            self.start, self.rom, self.armed = now, None, False
            return "PC +0 ms (queued)"
        if self.start is None:
            return
        if "ESP-ROM:" in line:
            self.rom = now
            return f"PC queued -> ROM {now-self.start:.1f} ms"
        if self.rom is None:
            if "watchdog got triggered" in line or "Guru Meditation" in line:
                return f"PC queued -> panic {now-self.start:.1f} ms"
            return
        if "SV3_APP" in line:
            return f"PC ROM -> app_main {now-self.rom:.1f} ms"
        if "SV3_STOP " in line:
            result = (f"PC ROM -> STOP {now-self.rom:.1f} ms, "
                      f"queued -> STOP {now-self.start:.1f} ms")
            self.start = None
            return result


def main():
    import serial
    clock = Timing()
    with serial.Serial(sys.argv[1] if len(sys.argv)>1 else "COM6", 115200, timeout=0.1) as port:
        done = threading.Event()

        def read():
            buf = bytearray()
            while not done.is_set():
                chunk = port.read(port.in_waiting or 1)
                if not chunk:
                    continue
                buf.extend(chunk)
                while b'\n' in buf:
                    raw, _, buf = buf.partition(b'\n')
                    line = raw.decode(errors="replace").rstrip()
                    mark = clock.observe(line, time.monotonic_ns()/1e6)
                    print(line, flush=True)
                    if mark:
                        print(mark, flush=True)

        worker = threading.Thread(target=read, daemon=True)
        worker.start()
        print("Banc G29, 24 V débranché. Saisir une commande par ligne. Quitter avec exit.")
        try:
            while worker.is_alive():
                cmd = input().strip()
                if cmd == "exit":
                    break
                if cmd.startswith("sv_run "):
                    clock.armed = cmd.split()[1] not in ("led","off")
                port.write((cmd+'\n').encode("ascii"))
        except (KeyboardInterrupt, EOFError):
            pass
        finally:
            done.set()
            worker.join(1)


if __name__ == "__main__":
    main()
