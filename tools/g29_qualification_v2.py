#!/usr/bin/env python3
"""
Script de qualification G29 pour la station V2.
Exploitable sous Windows avec pyserial.
Permet :
- Qualification des pédales
- Capture des boutons
- Comptage des crans de molette
- Vérification de la navigation
- Vérification des paramètres
- Capture des statistiques
- Export des résultats en JSON ou CSV
"""

import argparse
import json
import csv
import sys
import time
import serial
from typing import Dict, List, Any, Optional
from dataclasses import dataclass, asdict
from datetime import datetime


@dataclass
class PedalReading:
    """Lecture d'une pédale."""
    timestamp: float
    accel_raw: int
    brake_raw: int
    clutch_raw: int
    accel_permille: int
    brake_permille: int
    clutch_permille: int


@dataclass
class ButtonEvent:
    """Événement bouton."""
    timestamp: float
    button_name: str
    bit: int
    pressed: bool


@dataclass
class WheelTick:
    """Cran de molette."""
    timestamp: float
    direction: str  # "CW" ou "CCW"


@dataclass
class NavEvent:
    """Événement de navigation."""
    timestamp: float
    action: str  # "page_left", "page_right", "select_up", "select_down", "validate", "cancel", "home"
    source: str  # "dpad", "croix", "enter", "rond", "triangle"


@dataclass
class ParamEdit:
    """Édition de paramètre."""
    timestamp: float
    param_id: int
    param_name: str
    old_value: int
    new_value: int
    validated: bool


@dataclass
class Statistics:
    """Statistiques collectées."""
    timestamp: float
    hid_received: int
    hid_consumed: int
    hid_dropped: int
    hid_max_occ: int
    hid_curr_occ: int
    hid_cw_ticks: int
    hid_ccw_ticks: int
    snapshots_sent: int
    diags_sent: int
    ui_rx: int
    tx_err: int
    rx_err: int
    usb_disc: int
    usb_epochs: int


class G29Qualification:
    """Qualification G29 V2."""

    # Mapping boutons G29 (bits du buttons_mask 25 bits)
    BUTTON_MAP = {
        0: "Croix",
        1: "Carre",
        2: "Rond",
        3: "Triangle",
        4: "Palette_Droite",
        5: "Palette_Gauche",
        6: "R2",
        7: "L2",
        8: "SHARE",
        9: "OPTIONS",
        10: "R3",
        11: "L3",
        19: "Plus",
        20: "Moins",
        21: "Molette_Horaire",
        22: "Molette_Antihoraire",
        23: "Centre_Molette_ENTER",
        24: "PS",
    }

    # Paramètres (ParamId)
    PARAM_NAMES = {
        1: "GainPct",
        2: "ProfileId",
        3: "AccelLimitPct",
        4: "BrightnessPct",
        5: "CenterPct",
        6: "DampingPct",
        7: "LateralPct",
        8: "YawPct",
        9: "RoadPct",
        10: "WheelRangeDeg",
        11: "FfbPreference",
        12: "FfbCapPermille",
        13: "SteeringExpoPct",
        14: "AccelProgressPct",
    }

    def __init__(self, port: str, baud: int = 115200, timeout: float = 1.0):
        self.port = port
        self.baud = baud
        self.timeout = timeout
        self.ser: Optional[serial.Serial] = None

        # Données collectées
        self.pedal_readings: List[PedalReading] = []
        self.button_events: List[ButtonEvent] = []
        self.wheel_ticks: List[WheelTick] = []
        self.nav_events: List[NavEvent] = []
        self.param_edits: List[ParamEdit] = []
        self.statistics: List[Statistics] = []

        # État précédent pour détecter les fronts
        self.prev_buttons: int = 0
        self.prev_dpad: int = 0
        self.prev_cw_ticks: int = 0
        self.prev_ccw_ticks: int = 0
        self.prev_edit_param: int = 0
        self.prev_candidate: int = 0
        self.in_edit_mode: bool = False

    def connect(self) -> bool:
        """Ouvre la connexion série."""
        try:
            self.ser = serial.Serial(
                port=self.port,
                baudrate=self.baud,
                timeout=self.timeout,
                write_timeout=1.0,
            )
            time.sleep(0.5)  # Attente stabilisation
            self.ser.reset_input_buffer()
            return True
        except Exception as e:
            print(f"Erreur connexion {self.port}: {e}", file=sys.stderr)
            return False

    def disconnect(self):
        """Ferme la connexion série."""
        if self.ser and self.ser.is_open:
            self.ser.close()

    def send_command(self, cmd: str) -> Optional[str]:
        """Envoie une commande et retourne la réponse JSON."""
        if not self.ser or not self.ser.is_open:
            return None
        try:
            self.ser.write((cmd + "\n").encode())
            self.ser.flush()
            # Lire la réponse (peut être sur plusieurs lignes)
            lines = []
            start = time.time()
            while time.time() - start < self.timeout:
                line = self.ser.readline().decode(errors="ignore").strip()
                if line:
                    lines.append(line)
                    # Si la ligne ressemble à du JSON complet, on s'arrête
                    if line.startswith("{") and line.endswith("}"):
                        try:
                            json.loads(line)
                            break
                        except json.JSONDecodeError:
                            continue
            return "\n".join(lines) if lines else None
        except Exception as e:
            print(f"Erreur envoi commande {cmd}: {e}", file=sys.stderr)
            return None

    def parse_json_response(self, response: str) -> Optional[Dict]:
        """Parse la réponse JSON (peut contenir plusieurs lignes)."""
        for line in response.split("\n"):
            line = line.strip()
            if line.startswith("{") and line.endswith("}"):
                try:
                    return json.loads(line)
                except json.JSONDecodeError:
                    continue
        return None

    def collect_pedals(self, duration: float, interval: float = 0.05) -> List[PedalReading]:
        """Collecte les lectures des pédales pendant une durée."""
        print(f"Collecte pédales pendant {duration}s (intervalle {interval}s)...")
        start = time.time()
        readings = []

        while time.time() - start < duration:
            resp = self.send_command("decoded")
            if resp:
                data = self.parse_json_response(resp)
                if data and data.get("valid"):
                    pedals = data.get("pedals_permille", [0, 0, 0])
                    raw = data.get("pedals_raw", [0, 0, 0])
                    reading = PedalReading(
                        timestamp=time.time(),
                        accel_raw=raw[0],
                        brake_raw=raw[1],
                        clutch_raw=raw[2],
                        accel_permille=pedals[0],
                        brake_permille=pedals[1],
                        clutch_permille=pedals[2],
                    )
                    readings.append(reading)
                    self.pedal_readings.append(reading)
            time.sleep(interval)

        print(f"  {len(readings)} lectures collectées")
        return readings

    def collect_buttons(self, duration: float, interval: float = 0.02) -> List[ButtonEvent]:
        """Collecte les événements boutons pendant une durée."""
        print(f"Collecte boutons pendant {duration}s...")
        start = time.time()
        events = []

        while time.time() - start < duration:
            resp = self.send_command("buttons")
            if resp:
                data = self.parse_json_response(resp)
                if data:
                    held = int(data.get("held", "0"), 16)
                    dpad = data.get("dpad", 0)

                    # Détecter les fronts sur les boutons
                    changed = held ^ self.prev_buttons
                    for bit in range(25):
                        if changed & (1 << bit):
                            pressed = bool(held & (1 << bit))
                            name = self.BUTTON_MAP.get(bit, f"Bit{bit}")
                            event = ButtonEvent(
                                timestamp=time.time(),
                                button_name=name,
                                bit=bit,
                                pressed=pressed,
                            )
                            events.append(event)
                            self.button_events.append(event)

                    self.prev_buttons = held

                    # Détecter D-pad
                    if dpad != self.prev_dpad:
                        # Mapper D-pad vers actions
                        dpad_names = {
                            1: "Haut", 2: "Bas", 4: "Gauche", 8: "Droite",
                            5: "Haut_Gauche", 6: "Bas_Gauche", 9: "Haut_Droite", 10: "Bas_Droite"
                        }
                        if dpad != 0:
                            print(f"  D-pad: {dpad_names.get(dpad, f'0x{dpad:X}')}")
                        self.prev_dpad = dpad

            time.sleep(interval)

        print(f"  {len(events)} événements boutons collectés")
        return events

    def collect_wheel_ticks(self, duration: float, interval: float = 0.02) -> List[WheelTick]:
        """Collecte les crans de molette via stats."""
        print(f"Collecte crans molette pendant {duration}s...")
        start = time.time()
        ticks = []

        while time.time() - start < duration:
            resp = self.send_command("stats")
            if resp:
                data = self.parse_json_response(resp)
                if data:
                    cw = data.get("hid_cw_ticks", 0)
                    ccw = data.get("hid_ccw_ticks", 0)

                    if cw > self.prev_cw_ticks:
                        for _ in range(cw - self.prev_cw_ticks):
                            tick = WheelTick(timestamp=time.time(), direction="CW")
                            ticks.append(tick)
                            self.wheel_ticks.append(tick)
                    if ccw > self.prev_ccw_ticks:
                        for _ in range(ccw - self.prev_ccw_ticks):
                            tick = WheelTick(timestamp=time.time(), direction="CCW")
                            ticks.append(tick)
                            self.wheel_ticks.append(tick)

                    self.prev_cw_ticks = cw
                    self.prev_ccw_ticks = ccw

            time.sleep(interval)

        print(f"  {len(ticks)} crans collectés (CW={self.prev_cw_ticks}, CCW={self.prev_ccw_ticks})")
        return ticks

    def collect_navigation(self, duration: float, interval: float = 0.05) -> List[NavEvent]:
        """Collecte les événements de navigation (D-pad, Croix, Rond, etc.)."""
        print(f"Collecte navigation pendant {duration}s...")
        start = time.time()
        events = []

        while time.time() - start < duration:
            resp = self.send_command("buttons")
            if resp:
                data = self.parse_json_response(resp)
                if data:
                    held = int(data.get("held", "0"), 16)
                    dpad = data.get("dpad", 0)

                    # D-pad navigation
                    if dpad != self.prev_dpad and dpad != 0:
                        dpad_actions = {
                            4: ("page_left", "dpad"),
                            8: ("page_right", "dpad"),
                            1: ("select_up", "dpad"),
                            2: ("select_down", "dpad"),
                        }
                        if dpad in dpad_actions:
                            action, source = dpad_actions[dpad]
                            event = NavEvent(timestamp=time.time(), action=action, source=source)
                            events.append(event)
                            self.nav_events.append(event)
                    self.prev_dpad = dpad

                    # Boutons Croix (0), Rond (2), Triangle (3), Centre molette ENTER (23)
                    for bit, (action, source) in [
                        (0, ("validate", "croix")),
                        (23, ("validate", "enter")),
                        (2, ("cancel", "rond")),
                        (3, ("home", "triangle")),
                    ]:
                        if (held & (1 << bit)) and not (self.prev_buttons & (1 << bit)):
                            event = NavEvent(timestamp=time.time(), action=action, source=source)
                            events.append(event)
                            self.nav_events.append(event)

                    self.prev_buttons = held

            time.sleep(interval)

        print(f"  {len(events)} événements navigation collectés")
        return events

    def collect_parameters(self, duration: float, interval: float = 0.1) -> List[ParamEdit]:
        """Surveille les éditions de paramètres."""
        print(f"Surveillance paramètres pendant {duration}s...")
        start = time.time()
        edits = []

        while time.time() - start < duration:
            resp = self.send_command("cyd")
            if resp:
                data = self.parse_json_response(resp)
                if data:
                    edit_param = data.get("edit_param", 0)
                    candidate = data.get("candidate", 0)
                    selection = data.get("selection", 0)
                    ui_mode = data.get("ui_mode", 0)

                    # Détecter entrée/sortie mode édition
                    if ui_mode == 1 and not self.in_edit_mode:  # Edit mode
                        self.in_edit_mode = True
                        self.prev_edit_param = edit_param
                        self.prev_candidate = candidate
                    elif ui_mode != 1 and self.in_edit_mode:  # Sortie edition
                        self.in_edit_mode = False
                        # L'édition a été validée ou annulée
                        param_name = self.PARAM_NAMES.get(edit_param, f"Param{edit_param}")
                        edit = ParamEdit(
                            timestamp=time.time(),
                            param_id=edit_param,
                            param_name=param_name,
                            old_value=candidate,  # On n'a pas l'ancienne valeur facilement
                            new_value=candidate,
                            validated=True,  # Approximation
                        )
                        edits.append(edit)
                        self.param_edits.append(edit)
                    elif self.in_edit_mode and edit_param != self.prev_edit_param:
                        # Changement de paramètre en cours d'édition
                        param_name = self.PARAM_NAMES.get(edit_param, f"Param{edit_param}")
                        edit = ParamEdit(
                            timestamp=time.time(),
                            param_id=edit_param,
                            param_name=param_name,
                            old_value=self.prev_candidate,
                            new_value=candidate,
                            validated=False,
                        )
                        edits.append(edit)
                        self.param_edits.append(edit)
                        self.prev_edit_param = edit_param
                        self.prev_candidate = candidate

            time.sleep(interval)

        print(f"  {len(edits)} éditions détectées")
        return edits

    def collect_statistics(self, duration: float, interval: float = 1.0) -> List[Statistics]:
        """Collecte les statistiques périodiquement."""
        print(f"Collecte statistiques pendant {duration}s...")
        start = time.time()
        stats_list = []

        while time.time() - start < duration:
            resp = self.send_command("stats")
            if resp:
                data = self.parse_json_response(resp)
                if data:
                    stat = Statistics(
                        timestamp=time.time(),
                        hid_received=data.get("hid_received", 0),
                        hid_consumed=data.get("hid_consumed", 0),
                        hid_dropped=data.get("hid_dropped", 0),
                        hid_max_occ=data.get("hid_max_occ", 0),
                        hid_curr_occ=data.get("hid_curr_occ", 0),
                        hid_cw_ticks=data.get("hid_cw_ticks", 0),
                        hid_ccw_ticks=data.get("hid_ccw_ticks", 0),
                        snapshots_sent=data.get("snapshots", 0),
                        diags_sent=data.get("diags", 0),
                        ui_rx=data.get("ui_rx", 0),
                        tx_err=data.get("tx_err", 0),
                        rx_err=data.get("rx_err", 0),
                        usb_disc=data.get("usb_disc", 0),
                        usb_epochs=data.get("usb_epochs", 0),
                    )
                    stats_list.append(stat)
                    self.statistics.append(stat)
            time.sleep(interval)

        print(f"  {len(stats_list)} échantillons statistiques collectés")
        return stats_list

    def check_mapping(self) -> Dict:
        """Vérifie le mapping actif."""
        resp = self.send_command("mapping")
        if resp:
            data = self.parse_json_response(resp)
            if data:
                return data
        return {}

    def check_validity(self) -> Dict:
        """Vérifie la validité des entrées."""
        resp = self.send_command("validity")
        if resp:
            data = self.parse_json_response(resp)
            if data:
                return data
        return {}

    def check_auto_switch(self) -> Dict:
        """Vérifie l'état de la bascule automatique."""
        resp = self.send_command("auto_switch")
        if resp:
            data = self.parse_json_response(resp)
            if data:
                return data
        return {}

    def run_full_qualification(self, args) -> Dict[str, Any]:
        """Lance une qualification complète."""
        results = {
            "session": {
                "timestamp": datetime.now().isoformat(),
                "port": self.port,
                "baud": self.baud,
                "duration_pedals": args.pedals_duration,
                "duration_buttons": args.buttons_duration,
                "duration_wheel": args.wheel_duration,
                "duration_nav": args.nav_duration,
                "duration_params": args.params_duration,
                "duration_stats": args.stats_duration,
            },
            "initial_state": {},
            "pedals": [],
            "buttons": [],
            "wheel_ticks": [],
            "navigation": [],
            "parameters": [],
            "statistics": [],
            "final_state": {},
        }

        # État initial
        results["initial_state"]["mapping"] = self.check_mapping()
        results["initial_state"]["validity"] = self.check_validity()
        results["initial_state"]["auto_switch"] = self.check_auto_switch()

        # Collecte séquentielle
        if args.pedals_duration > 0:
            self.collect_pedals(args.pedals_duration)
            results["pedals"] = [asdict(r) for r in self.pedal_readings]

        if args.buttons_duration > 0:
            self.collect_buttons(args.buttons_duration)
            results["buttons"] = [asdict(e) for e in self.button_events]

        if args.wheel_duration > 0:
            self.collect_wheel_ticks(args.wheel_duration)
            results["wheel_ticks"] = [asdict(t) for t in self.wheel_ticks]

        if args.nav_duration > 0:
            self.collect_navigation(args.nav_duration)
            results["navigation"] = [asdict(e) for e in self.nav_events]

        if args.params_duration > 0:
            self.collect_parameters(args.params_duration)
            results["parameters"] = [asdict(e) for e in self.param_edits]

        if args.stats_duration > 0:
            self.collect_statistics(args.stats_duration)
            results["statistics"] = [asdict(s) for s in self.statistics]

        # État final
        results["final_state"]["mapping"] = self.check_mapping()
        results["final_state"]["validity"] = self.check_validity()
        results["final_state"]["auto_switch"] = self.check_auto_switch()

        return results


def export_json(results: Dict, filepath: str):
    """Exporte les résultats en JSON."""
    with open(filepath, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2, ensure_ascii=False)
    print(f"Résultats exportés en JSON: {filepath}")


def export_csv(results: Dict, base_path: str):
    """Exporte les résultats en CSV (un fichier par type)."""
    for key in ["pedals", "buttons", "wheel_ticks", "navigation", "parameters", "statistics"]:
        data = results.get(key, [])
        if not data:
            continue
        filepath = f"{base_path}_{key}.csv"
        with open(filepath, "w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(f, fieldnames=data[0].keys())
            writer.writeheader()
            writer.writerows(data)
        print(f"  {key} -> {filepath}")


def print_summary(results: Dict):
    """Affiche un résumé de la qualification."""
    print("\n=== RÉSUMÉ QUALIFICATION G29 V2 ===")
    print(f"Session: {results['session']['timestamp']}")
    print(f"Port: {results['session']['port']}")

    print(f"\nPédales: {len(results['pedals'])} lectures")
    if results["pedals"]:
        accel_min = min(r["accel_permille"] for r in results["pedals"])
        accel_max = max(r["accel_permille"] for r in results["pedals"])
        brake_min = min(r["brake_permille"] for r in results["pedals"])
        brake_max = max(r["brake_permille"] for r in results["pedals"])
        print(f"  Accélérateur: {accel_min}-{accel_max}‰ (attendu 0-1000)")
        print(f"  Frein: {brake_min}-{brake_max}‰ (attendu 0-1000)")

    print(f"\nBoutons: {len(results['buttons'])} événements")
    button_counts = {}
    for e in results["buttons"]:
        button_counts[e["button_name"]] = button_counts.get(e["button_name"], 0) + 1
    for name, count in sorted(button_counts.items()):
        print(f"  {name}: {count}")

    print(f"\nMolette: {len(results['wheel_ticks'])} crans")
    cw = sum(1 for t in results["wheel_ticks"] if t["direction"] == "CW")
    ccw = sum(1 for t in results["wheel_ticks"] if t["direction"] == "CCW")
    print(f"  Horaire: {cw}, Antihoraire: {ccw}")

    print(f"\nNavigation: {len(results['navigation'])} événements")
    nav_counts = {}
    for e in results["navigation"]:
        nav_counts[e["action"]] = nav_counts.get(e["action"], 0) + 1
    for action, count in sorted(nav_counts.items()):
        print(f"  {action}: {count}")

    print(f"\nParamètres: {len(results['parameters'])} éditions")
    for e in results["parameters"]:
        status = "validée" if e["validated"] else "annulée/en cours"
        print(f"  {e['param_name']} (ID {e['param_id']}): {e['old_value']} -> {e['new_value']} ({status})")

    if results["statistics"]:
        last_stat = results["statistics"][-1]
        print(f"\nStatistiques finales:")
        print(f"  HID reçus: {last_stat['hid_received']}, consommés: {last_stat['hid_consumed']}, perdus: {last_stat['hid_dropped']}")
        print(f"  Occupation max: {last_stat['hid_max_occ']}, actuelle: {last_stat['hid_curr_occ']}")
        print(f"  Snapshots: {last_stat['snapshots_sent']}, Diags: {last_stat['diags_sent']}")
        print(f"  UART RX: {last_stat['ui_rx']}, TX err: {last_stat['tx_err']}, RX err: {last_stat['rx_err']}")
        print(f"  USB déconnexions: {last_stat['usb_disc']}, Epoch changes: {last_stat['usb_epochs']}")

    print("\nÉtat final:")
    print(f"  Mapping: {results['final_state']['mapping']}")
    print(f"  Validité: {results['final_state']['validity']}")
    print(f"  Auto-switch: {results['final_state']['auto_switch']}")


def main():
    parser = argparse.ArgumentParser(
        description="Qualification G29 V2 - Station intégrée",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Exemples:
  python g29_qualification_v2.py COM6 --all
  python g29_qualification_v2.py COM6 --pedals 10 --buttons 30 --wheel 30 --nav 30 --params 30 --stats 30
  python g29_qualification_v2.py COM6 --all -o results.json
  python g29_qualification_v2.py COM6 --all --csv results
        """,
    )
    parser.add_argument("port", help="Port série (ex: COM6, /dev/ttyUSB0)")
    parser.add_argument("--baud", type=int, default=115200, help="Baud rate (défaut: 115200)")

    # Durées de collecte (0 = désactivé)
    parser.add_argument("--pedals", dest="pedals_duration", type=float, default=0,
                        help="Durée collecte pédales (s)")
    parser.add_argument("--buttons", dest="buttons_duration", type=float, default=0,
                        help="Durée collecte boutons (s)")
    parser.add_argument("--wheel", dest="wheel_duration", type=float, default=0,
                        help="Durée collecte crans molette (s)")
    parser.add_argument("--nav", dest="nav_duration", type=float, default=0,
                        help="Durée collecte navigation (s)")
    parser.add_argument("--params", dest="params_duration", type=float, default=0,
                        help="Durée surveillance paramètres (s)")
    parser.add_argument("--stats", dest="stats_duration", type=float, default=0,
                        help="Durée collecte statistiques (s)")

    # Raccourci pour tout activer
    parser.add_argument("--all", action="store_true",
                        help="Active toutes les collectes (30s chacune)")

    # Export
    parser.add_argument("-o", "--output", help="Fichier de sortie JSON")
    parser.add_argument("--csv", help="Base de nom pour export CSV (sans extension)")

    args = parser.parse_args()

    if args.all:
        args.pedals_duration = 30
        args.buttons_duration = 30
        args.wheel_duration = 30
        args.nav_duration = 30
        args.params_duration = 30
        args.stats_duration = 30

    if not any([args.pedals_duration, args.buttons_duration, args.wheel_duration,
                args.nav_duration, args.params_duration, args.stats_duration]):
        parser.error("Aucune collecte activée. Utilisez --all ou spécifiez au moins une durée.")

    qual = G29Qualification(args.port, args.baud)
    if not qual.connect():
        sys.exit(1)

    try:
        results = qual.run_full_qualification(args)
        print_summary(results)

        if args.output:
            export_json(results, args.output)
        if args.csv:
            export_csv(results, args.csv)

    finally:
        qual.disconnect()


if __name__ == "__main__":
    main()