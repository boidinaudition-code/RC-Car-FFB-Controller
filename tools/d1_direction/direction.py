"""Analyse hors ligne de quatre réponses de SERVO_CAPTURE PASSIVE V1.

L'appelant vérifie sur un seul démarrage l'identité, les statuts, le contact
NC et l'absence de défaut de liaison. Seules les réponses de capture entrent
ici. Aucun pilote série, enregistrement de calibration ni accès au matériel.
"""
import argparse
import json
from pathlib import Path

POSITIONS = ("centre", "gauche", "droite", "retour")
U32_MAX = (1 << 32) - 1
# Filtres de présélection du rapport inspirés du banc D6, sans qualification
# de l'émetteur, du servo ni de ses limites mécaniques.
PERIODE_US = 20_000
TOLERANCE_PERIODE_US = 300
TOLERANCE_LARGEUR_US = 25
FERMETURE_US = 5_000  # capture/include/window.hpp


def _exiger(condition, message):
    if not condition:
        raise ValueError(message)


def _entier(x, mini=0, maxi=U32_MAX):
    return type(x) is int and mini <= x <= maxi


def _objet(d, noms):
    _exiger(isinstance(d, dict) and set(d) == set(noms.split()),
            f"Champs attendus dans la capture « {noms} ».")


def _unique(paires):
    objet = dict(paires)
    _exiger(len(objet) == len(paires), "Champ JSON en double.")
    return objet


def _decoder(reponse):
    if isinstance(reponse, bytes):
        reponse = reponse.decode("ascii")
    if isinstance(reponse, str):
        _exiger(reponse.isascii() and len(reponse) < 512 and reponse.endswith("\n")
                and reponse.count("\n") == 1 and "\r" not in reponse.removesuffix("\r\n"),
                "Une ligne JSON ASCII complète terminée par LF est attendue.")
        reponse = json.loads(reponse, object_pairs_hook=_unique)
    _objet(reponse, "kind req_id status code data")
    return reponse


def _statistiques(s, n, nom):
    _objet(s, "min mean max")
    _exiger(all(_entier(x, 1) for x in s.values()), f"Statistiques {nom} invalides.")
    # La moyenne du D1 est tronquée. Les deux extrêmes ont été observés.
    bas, moy, haut = s["min"], s["mean"], s["max"]
    mini = max(moy * n, bas * (n - 1) + haut)
    maxi = min((moy + 1) * n - 1, haut * (n - 1) + bas)
    _exiger(bas <= moy <= haut and mini <= maxi, f"Statistiques {nom} incompatibles.")
    return mini, maxi


def verifier_observation(reponse, req_id, secondes=2):
    """Accepte un dict décodé ou une ligne JSONL et renvoie ses données vérifiées."""
    r = _decoder(reponse)
    _exiger(_entier(req_id, 1) and _entier(r["req_id"], 1) and r["req_id"] == req_id,
            "Réponse étrangère à la demande de capture.")
    _exiger(_entier(secondes, 1, 10), "La durée demandée doit être comprise entre 1 et 10 s.")
    _exiger(r["kind"] == "response" and r["status"] == r["code"] == "OK",
            "Le firmware n'a pas confirmé la capture.")
    d = r["data"]
    _objet(d, "quality start_us_u32 duration_us elapsed_us samples edges_processed "
              "clipped_start clipped_end rejected stats")
    _exiger(all(_entier(x) for k, x in d.items() if k not in ("quality", "stats")),
            "Un compteur ou un temps de capture est invalide.")
    _exiger(d["quality"] == "OBSERVED" and d["rejected"] == 0,
            "Fenêtre interrompue ou rejetée par le D1.")
    duree = secondes * 1_000_000
    _exiger(d["duration_us"] == duree and duree <= d["elapsed_us"] <= duree + FERMETURE_US,
            "Durée ou fermeture de fenêtre incohérente.")
    n = d["samples"]
    # n triplets partagent leurs fronts montants. La dernière montée peut
    # être suivie d'une descente, sans autre montée avant la fin de fenêtre.
    reste = d["edges_processed"] - 2 * n - d["clipped_start"]
    _exiger(n >= 2 and d["clipped_end"] == 1 and d["clipped_start"] in (0, 1)
            and reste in (1, 2), "Nombre de fronts incompatible avec les triplets observés.")
    _objet(d["stats"], "high_us period_us")
    h, p = d["stats"]["high_us"], d["stats"]["period_us"]
    _statistiques(h, n, "de largeur")
    mini, maxi = _statistiques(p, n, "de période")
    # Chaque bord de fenêtre est borné par le firmware à 1,5 période.
    _exiger(mini < duree <= maxi + 3 * p["max"],
            "Le nombre de périodes ne couvre pas la fenêtre de capture.")
    _exiger(h["max"] < p["min"], "Largeur hors de la période mesurée.")
    return d


def verifier_capture(reponse, req_id, secondes=2):
    """Filtrer pour l'aperçu seulement, une fois les quatre observations sauvegardées."""
    d = verifier_observation(reponse, req_id, secondes)
    h, p = d["stats"]["high_us"], d["stats"]["period_us"]
    _exiger(PERIODE_US - TOLERANCE_PERIODE_US <= p["min"] <= p["max"]
            <= PERIODE_US + TOLERANCE_PERIODE_US,
            f"Période observée de {p['min']} à {p['max']} µs, hors du filtre 50 Hz.")
    _exiger(h["max"] < min(PERIODE_US, p["min"]), "Largeur hors de la période mesurée.")
    _exiger(max(h["mean"] - h["min"], h["max"] - h["mean"]) <= TOLERANCE_LARGEUR_US,
            f"Largeur instable, de {h['min']} à {h['max']} µs.")
    return d


def interpoler(candidat_us, x):
    """Direction normalisée, gauche positive. Même troncature que car::interpolate."""
    _exiger(_entier(x, -1000, 1000), "Direction hors de la plage de -1000 à +1000.")
    _objet(candidat_us, "centre gauche droite")
    c, g, d = (candidat_us[k] for k in POSITIONS[:3])
    _exiger(all(_entier(v, 1, PERIODE_US - 1) for v in (c, g, d))
            and min(g, d) < c < max(g, d), "La position centrale doit séparer les deux côtés.")
    delta = (g if x >= 0 else d) - c
    amplitude = abs(delta) * abs(x) // 1000
    return c + (amplitude if delta >= 0 else -amplitude)


def analyser(reponses, ids, secondes=2):
    """Renvoie un aperçu JSON à partir de quatre positions successives sur le même D1."""
    _exiger(isinstance(reponses, (list, tuple)) and isinstance(ids, (list, tuple))
            and len(reponses) == len(ids) == len(POSITIONS),
            "Il faut quatre réponses et quatre identifiants dans l'ordre des positions.")
    _exiger(all(_entier(i, 1) for i in ids) and all(a < b for a, b in zip(ids, ids[1:])),
            "Les quatre identifiants attendus doivent être distincts et croissants.")
    mesures = {}
    precedent = None
    for position, reponse, identifiant in zip(POSITIONS, reponses, ids):
        try:
            d = verifier_capture(reponse, identifiant, secondes)
        except ValueError as exc:
            raise ValueError(f"Capture {position} refusée. {exc}") from exc
        if precedent is not None:
            ecart = (d["start_us_u32"] - precedent["start_us_u32"]) & U32_MAX
            _exiger(precedent["elapsed_us"] <= ecart < 1 << 31,
                    "Fenêtres superposées, horloge réinitialisée ou ordre incertain.")
        mesures[position] = {"req_id": identifiant, **d}
        precedent = d

    h = {k: m["stats"]["high_us"] for k, m in mesures.items()}
    candidat = {k: h[k]["mean"] for k in POSITIONS[:3]}
    retour = h["retour"]["mean"] - candidat["centre"]
    _exiger(abs(retour) <= TOLERANCE_LARGEUR_US,
            f"Retour au centre décalé de {retour:+d} µs.")
    bas, haut = sorted((h["gauche"], h["droite"]), key=lambda w: w["mean"])
    _exiger(all(bas["max"] < h[k]["min"] and h[k]["max"] < haut["min"]
                for k in ("centre", "retour")),
            "Les deux positions centrales doivent se distinguer des deux côtés et les séparer.")
    return {
        "type": "rustler.d1.direction.apercu.v1",
        "actionnement_autorise": False,
        "limites": "Aperçu de la consigne d'origine. Ne valide ni butées, ni servo, ni tension.",
        "mesures": mesures, "candidat_us": candidat, "ecart_retour_us": retour,
        "filtre_us": {"periode_cible": PERIODE_US, "ecart_periode": TOLERANCE_PERIODE_US,
                      "ecart_largeur_moyenne": TOLERANCE_LARGEUR_US,
                      "ecart_retour_centre": TOLERANCE_LARGEUR_US},
        "apercu": [{"direction": x, "largeur_us": interpoler(candidat, x)}
                   for x in range(1000, -1001, -250)],
    }


def apercu(rapport):
    lignes = ["Aperçu théorique de direction. Aucun signal émis.",
              "Position          Largeur moyenne   Période moyenne   Triplets"]
    for k, v in rapport["mesures"].items():
        s = v["stats"]
        lignes.append(f"{k:<13} {s['high_us']['mean']:>12} µs {s['period_us']['mean']:>14} µs {v['samples']:>9}")
    lignes += [f"Écart du retour au centre {rapport['ecart_retour_us']:+d} µs.",
               "Direction normalisée (+1000 gauche, -1000 droite)  /  Largeur calculée"]
    lignes.extend(f"{p['direction']:+6}   {p['largeur_us']:>6} µs" for p in rapport["apercu"])
    return "\n".join(lignes + [rapport["limites"]])


def enregistrer(rapport, chemin):
    texte = json.dumps(rapport, ensure_ascii=False, indent=2, allow_nan=False)
    with Path(chemin).open("x", encoding="utf-8", newline="\n") as f:
        f.write(texte + "\n")


def main():
    parser = argparse.ArgumentParser(description="Analyse hors ligne des quatre réponses de capture du D1.")
    parser.add_argument("jsonl", type=Path, help="Quatre lignes de capture, centre, gauche, droite, retour.")
    parser.add_argument("--ids", nargs=4, type=int, required=True, help="Identifiants des quatre requêtes envoyées.")
    parser.add_argument("--secondes", type=int, default=2, help="Durée par capture en secondes.")
    parser.add_argument("--rapport", type=Path, required=True, help="Nouveau fichier JSON de destination.")
    args = parser.parse_args()
    try:
        with args.jsonl.open("rb") as f:
            lignes = [f.readline(512) for _ in range(4)]
            _exiger(not f.read(1), "Quatre lignes complètes uniquement.")
        rapport = analyser(lignes, args.ids, args.secondes)
        enregistrer(rapport, args.rapport)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(apercu(rapport))


if __name__ == "__main__":
    main()
