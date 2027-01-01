"""Banc virtuel. Chaque essai démarre avec un D1 et une station à zéro."""
from statistics import mean
from subprocess import check_output
import sys


def run(case, phases):
    for phase in phases:
        result = check_output([sys.argv[1], case, str(phase)], text=True)
        for line in result.splitlines():
            if line.startswith(("drive ", "roll ")):
                yield tuple(map(int, line.split()[3 if case == "lat" else 2:]))


def report(rows, headings, count):
    if len(rows) != count or any(len(row) != len(headings) for row in rows):
        raise ValueError(f"{count} observations de {len(headings)} colonnes attendues")
    for name, data in zip(headings, zip(*rows)):
        samples = sorted(data)
        if not 0 < min(data) <= max(data) < 200_000:
            raise ValueError(f"Délai hors plage pour {name}")
        print(f"{name:<34} {mean(data)/1000:6.2f} {samples[count*95//100-1]/1000:6.2f}")


print("Modèle logiciel, millisecondes       moy.    P95")
report(list(run("lat", range(0, 200, 5))),
       ("Début D6", "Fin D6", "Début D7", "Fin D7"), 8000)
report(list(run("imu_latency", range(100))),
       ("Premier angle reçu", "Première consigne non nulle",
        "Moitié du plafond", "Plafond à 30 %", "Cible à −30°"), 100)
