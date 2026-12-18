#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Script de qualification physique Logitech G29
==============================================

Ce script guide le propriétaire lors des essais physiques du G29.
Il capture les rapports HID natifs et enregistre les résultats dans des fichiers JSON.

Prérequis :
- Windows 10/11 avec Python 3.10+
- pyserial (pip install pyserial)
- Volant G29 alimenté en 24V (auto-calibration)
- ESP32-S3 flashé avec firmware diag-g29 (interface HID native)
- Banc isolé, voiture hors tension, FFB désactivé

Usage :
    python g29_qualification.py --port COM3 --output g29_qual_2026-12-19.json

Commandes interactives :
    c : capturer un rapport (direction/pedales/boutons)
    n : étape suivante
    q : quitter et sauvegarder
    h : aide
"""

import argparse
import json
import sys
import time
from dataclasses import asdict, dataclass, field
from datetime import datetime
from pathlib import Path
from typing import Any, Optional

try:
    import serial
except ImportError:
    print("ERREUR: pyserial non installé. Exécutez: pip install pyserial", file=sys.stderr)
    sys.exit(1)


@dataclass
class G29Report:
    """Rapport HID natif G29 décodé (12 octets)."""
    timestamp_ms: int
    raw_hex: str
    dpad: int
    dpad_label: str
    buttons_mask: int
    steering_raw: int
    pedals_raw: list[int]
    vendor_raw: list[int]


@dataclass
class CalibrationStep:
    """Résultat d'une étape de qualification."""
    step_id: str
    description: str
    reports: list[G29Report] = field(default_factory=list)
    steering_center: Optional[int] = None
    steering_left: Optional[int] = None
    steering_right: Optional[int] = None
    pedal_assignments: dict[str, int] = field(default_factory=dict)  # "accel" -> index
    notes: str = ""


@dataclass
class QualificationSession:
    """Session complète de qualification."""
    date: str
    firmware_version: str
    port: str
    steps: list[CalibrationStep] = field(default_factory=list)
    final_mapping: dict[str, Any] = field(default_factory=dict)
    validation: dict[str, bool] = field(default_factory=dict)


DPAD_LABELS = {
    0: "NORD (haut)",
    1: "NORD-EST",
    2: "EST (droite)",
    3: "SUD-EST",
    4: "SUD (bas)",
    5: "SUD-OUEST",
    6: "OUEST (gauche)",
    7: "NORD-OUEST",
    8: "NEUTRE (centre)",
}


BUTTON_NAMES = {
    0: "Croix (A)",
    1: "Cercle (B)",
    2: "Triangle (Y)",
    3: "Carré (X)",
    4: "L1",
    5: "R1",
    6: "L2",
    7: "R2",
    8: "Select",
    9: "Start",
    10: "PS (PlayStation)",
    11: "L3",
    12: "R3",
    13: "Palette gauche",
    14: "Palette droite",
    15: "Bouton molette rouge",
    16: "Molette rouge (rotation +)",
    17: "Molette rouge (rotation -)",
    # 18-24: boutons additionnels
}


def decode_native_report(data: bytes) -> Optional[G29Report]:
    """Décode un rapport HID natif G29 (12 octets)."""
    if len(data) != 12:
        return None

    word0 = int.from_bytes(data[0:4], "little")
    dpad = word0 & 0x0F
    buttons_mask = (word0 >> 4) & 0x01FFFFFF
    steering = int.from_bytes(data[4:6], "little")
    pedals = list(data[6:9])
    vendor = list(data[9:12])

    return G29Report(
        timestamp_ms=int(time.time() * 1000),
        raw_hex=data.hex(),
        dpad=dpad,
        dpad_label=DPAD_LABELS.get(dpad, f"INVALIDE ({dpad})"),
        buttons_mask=buttons_mask,
        steering_raw=steering,
        pedals_raw=pedals,
        vendor_raw=vendor,
    )


def format_buttons(mask: int) -> str:
    """Formate le masque de boutons en liste lisible."""
    pressed = []
    for bit, name in BUTTON_NAMES.items():
        if mask & (1 << bit):
            pressed.append(f"  - Bit {bit:2d}: {name}")
    if not pressed:
        return "  (aucun)"
    return "\n".join(pressed)


def print_report(r: G29Report) -> None:
    """Affiche un rapport décodé."""
    print(f"\n--- Rapport @ {r.timestamp_ms} ms ---")
    print(f"Hex brut     : {r.raw_hex}")
    print(f"D-pad        : {r.dpad} ({r.dpad_label})")
    print(f"Boutons (25) : {bin(r.buttons_mask)}")
    print(format_buttons(r.buttons_mask))
    print(f"Direction    : 0x{r.steering_raw:04X} ({r.steering_raw})")
    print(f"Pédales      : {r.pedals_raw}  (255=repos, 0=enfoncé)")
    print(f"Vendor       : {r.vendor_raw}")


def capture_reports(ser: serial.Serial, duration_s: float = 5.0, label: str = "") -> list[G29Report]:
    """Capture des rapports pendant une durée donnée."""
    print(f"\n>>> Capture: {label} ({duration_s}s) - Bougez le volant/pédales/boutons <<<")
    reports = []
    start = time.time()
    while time.time() - start < duration_s:
        if ser.in_waiting >= 12:
            data = ser.read(12)
            if len(data) == 12:
                r = decode_native_report(data)
                if r:
                    reports.append(r)
                    print_report(r)
        time.sleep(0.01)
    print(f">>> {len(reports)} rapports capturés <<<")
    return reports


def detect_steering_range(reports: list[G29Report]) -> tuple[Optional[int], Optional[int], Optional[int]]:
    """Détecte centre, gauche, droite à partir des rapports."""
    if not reports:
        return None, None, None
    values = [r.steering_raw for r in reports]
    center = sum(values) // len(values)
    left = min(values)
    right = max(values)
    return center, left, right


def detect_pedal_assignments(reports: list[G29Report]) -> dict[str, int]:
    """Identifie quelle pédale correspond à quel index (0,1,2)."""
    # On cherche les variations sur chaque index
    assignments = {}
    if not reports:
        return assignments

    # Pour chaque index de pédale, on regarde la variation
    ranges = []
    for i in range(3):
        vals = [r.pedals_raw[i] for r in reports]
        r_min, r_max = min(vals), max(vals)
        ranges.append((i, r_min, r_max, r_max - r_min))

    # La pédale avec la plus grande variation est probablement l'accélérateur ou le frein
    ranges.sort(key=lambda x: x[3], reverse=True)
    if len(ranges) >= 1 and ranges[0][3] > 50:
        assignments["accel_or_brake"] = ranges[0][0]
    if len(ranges) >= 2 and ranges[1][3] > 50:
        assignments["brake_or_accel"] = ranges[1][0]
    if len(ranges) >= 3 and ranges[2][3] > 10:
        assignments["clutch"] = ranges[2][0]

    return assignments


def main():
    parser = argparse.ArgumentParser(description="Qualification physique Logitech G29")
    parser.add_argument("--port", required=True, help="Port série (ex: COM3)")
    parser.add_argument("--baud", type=int, default=115200, help="Baudrate (défaut: 115200)")
    parser.add_argument("--output", help="Fichier JSON de sortie")
    args = parser.parse_args()

    if not args.output:
        args.output = f"g29_qual_{datetime.now().strftime('%Y-%m-%d_%H%M%S')}.json"

    print("=" * 60)
    print("  QUALIFICATION PHYSIQUE LOGITECH G29")
    print("=" * 60)
    print(f"Port: {args.port} @ {args.baud} bauds")
    print(f"Sortie: {args.output}")
    print()
    print("PRÉREQUIS VÉRIFIÉS :")
    print("  [ ] Volant G29 alimenté en 24V (auto-calibration faite)")
    print("  [ ] ESP32-S3 flashé avec firmware diag-g29")
    print("  [ ] Banc isolé, voiture HORS TENSION, FFB DÉSACTIVÉ")
    print("  [ ] Protections mécaniques en place")
    print()
    input("Appuyez sur Entrée quand prêt...")

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.1)
    except serial.SerialException as e:
        print(f"ERREUR ouverture port: {e}", file=sys.stderr)
        sys.exit(1)

    session = QualificationSession(
        date=datetime.now().isoformat(),
        firmware_version="diag-g29 (à compléter)",
        port=args.port,
    )

    STEPS = [
        ("auto_calib", "Auto-calibration 24V (attendre fin calibration)"),
        ("steering_center", "Volant au CENTRE (ne pas toucher)"),
        ("steering_left", "Volant à GAUCHE (butée)"),
        ("steering_right", "Volant à DROITE (butée)"),
        ("pedal_accel", "Pédale ACCÉLÉRATEUR (enfoncer/relâcher plusieurs fois)"),
        ("pedal_brake", "Pédale FREIN (enfoncer/relâcher plusieurs fois)"),
        ("pedal_clutch", "Pédale EMBRAYAGE (enfoncer/relâcher plusieurs fois)"),
        ("buttons_face", "Boutons FACE (Croix, Cercle, Triangle, Carré)"),
        ("buttons_shoulders", "Épaules L1, R1, L2, R2"),
        ("buttons_paddles", "Palettes GAUCHE / DROITE"),
        ("buttons_dpad", "D-PAD (toutes directions)"),
        ("buttons_red_dial", "Molette ROUGE (rotation + bouton central)"),
        ("buttons_ps_select_start", "PS, Select, Start, L3, R3"),
        ("combos", "Combinaisons : direction + pédales + boutons"),
        ("link_loss", "Test pertes liaison (débrancher/rebrancher USB)"),
    ]

    for step_id, desc in STEPS:
        print(f"\n{'='*60}")
        print(f"ÉTAPE: {desc}")
        print(f"{'='*60}")

        step = CalibrationStep(step_id=step_id, description=desc)

        if step_id == "auto_calib":
            print("Attendez que le volant fasse son auto-calibration (va de butée à butée).")
            input("Appuyez sur Entrée quand terminé...")
            # Capture rapide pour vérifier qu'on reçoit des rapports
            step.reports = capture_reports(ser, 3.0, "Vérification post-calibration")
            continue

        print("Commandes: [c] capturer 5s  [n] étape suivante  [q] quitter  [h] aide")
        while True:
            cmd = input("> ").strip().lower()
            if cmd == "c":
                step.reports.extend(capture_reports(ser, 5.0, desc))
            elif cmd == "n":
                break
            elif cmd == "q":
                ser.close()
                save_session(session, args.output)
                print(f"\nSession sauvegardée dans {args.output}")
                return
            elif cmd == "h":
                print("  c : capture 5s de rapports")
                print("  n : valider et passer à l'étape suivante")
                print("  q : quitter et sauvegarder")
                print("  h : cette aide")
            else:
                print("Commande inconnue. 'h' pour l'aide.")

        # Analyse automatique selon l'étape
        if step_id.startswith("steering"):
            center, left, right = detect_steering_range(step.reports)
            step.steering_center = center
            step.steering_left = left
            step.steering_right = right
            print(f"  -> Centre: {center}, Gauche: {left}, Droite: {right}")

        if step_id.startswith("pedal"):
            assigns = detect_pedal_assignments(step.reports)
            step.pedal_assignments = assigns
            print(f"  -> Affectations détectées: {assigns}")

        session.steps.append(step)

    # Résumé final
    print("\n" + "=" * 60)
    print("RÉSUMÉ DE QUALIFICATION")
    print("=" * 60)

    # Direction
    centers = [s.steering_center for s in session.steps if s.steering_center is not None]
    lefts = [s.steering_left for s in session.steps if s.steering_left is not None]
    rights = [s.steering_right for s in session.steps if s.steering_right is not None]
    if centers:
        session.final_mapping["steering_center"] = centers[0]
        session.final_mapping["steering_left"] = lefts[0] if lefts else None
        session.final_mapping["steering_right"] = rights[0] if rights else None
        print(f"Direction: centre={centers[0]}, gauche={lefts[0] if lefts else '?'}, droite={rights[0] if rights else '?'}")

    # Pédales
    all_assigns = {}
    for s in session.steps:
        if s.pedal_assignments:
            all_assigns.update(s.pedal_assignments)
    session.final_mapping["pedal_assignments"] = all_assigns
    print(f"Pédales: {all_assigns}")

    # Validation
    session.validation = {
        "steering_qualified": len(centers) > 0 and centers[0] is not None,
        "pedals_qualified": len(all_assigns) >= 2,
        "buttons_qualified": any(s.step_id.startswith("button") and s.reports for s in session.steps),
        "link_loss_tested": any(s.step_id == "link_loss" for s in session.steps),
    }
    print(f"Validation: {session.validation}")

    ser.close()
    save_session(session, args.output)
    print(f"\nSession sauvegardée dans {args.output}")


def save_session(session: QualificationSession, path: str) -> None:
    """Sauvegarde la session en JSON."""
    data = asdict(session)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)


if __name__ == "__main__":
    main()
