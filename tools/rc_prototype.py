"""Helper for the two paired S3s and the CYD. Never starts an actuator test."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

if __package__:
    from . import rc_pair as pair
else:
    import rc_pair as pair

TARGETS = {"cyd": ("dashboard-cyd", "esp32"), "station": ("station-s3", "esp32s3"),
           "car": ("car", "esp32s3")}


def idf_command():
    sdk = Path(os.environ.get("IDF_PATH", "")) / "tools" / "idf.py"
    if not sdk.is_file():
        raise ValueError("Ouvrir PowerShell ESP-IDF v5.4.2")
    cmd = [sys.executable, str(sdk)]
    proc = subprocess.run(cmd + ["--version"], text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, errors="replace", timeout=30, check=False)
    if proc.returncode or not re.search(r"(?m)^ESP-IDF v5\.4\.2(?:\s|$)", proc.stdout):
        raise ValueError("L’environnement ESP-IDF v5.4.2 est requis")
    return cmd


def parameters():
    p = argparse.ArgumentParser(allow_abbrev=False, description="Provisionnement local et compilation du prototype G29. "
                                "L’accès série redémarre la carte correspondante.")
    p.add_argument("--out", type=Path, default=pair.DEFAULT_DIR, help="Dossier privé hors du dépôt")
    p.add_argument("--station-port", default="COM6")
    p.add_argument("--cyd-port", default="COM5")
    p.add_argument("--car-port", help="Port série de la voiture")
    p.add_argument("--only", choices=tuple(TARGETS), help="Ne traiter qu'une carte déjà appairée ou le CYD")
    p.add_argument("--channel", type=int, choices=range(1, 12),
                   help="Canal fixe d’une nouvelle paire, 6 proposé par défaut, à vérifier au banc")
    p.add_argument("--bench-isolated", action="store_true",
                   help="Confirme que traction, servo et 24 V sont débranchés. "
                        "Autorise la lecture série et la préparation de la paire locale.")
    p.add_argument("--build", action="store_true", help="Compiler les cartes sélectionnées")
    p.add_argument("--flash", action="store_true", help="Flasher après compilation et vérification des cartes")
    p.add_argument("--unpaired", action="store_true", help="Compilation seule, sans matériel ni clés")
    p.add_argument("--ffb-qualified", action="store_true",
                   help="Station uniquement. Atteste que la qualification physique FFB a été obtenue")
    p.add_argument("--controls-qualified", action="store_true",
                   help="Station uniquement. Atteste les étalonnages G29 et la vérification "
                        "physique de PS 24, Share 8, Options 9 et Carré 1")
    return p


def check_ports(ports):
    if not all(ports.values()):
        raise ValueError("Préciser le port série de la voiture avec --car-port")
    if len(set(p.casefold() for p in ports.values())) != len(ports):
        raise ValueError("Les ports des cartes sélectionnées doivent être distincts")


def verify(role, port, known):
    mac = pair.read_mac(port, TARGETS[role][1])
    if role != "cyd" and mac != getattr(known, role):
        raise ValueError(f"{role} sur {port} ne correspond pas à la paire locale")


def vehicle_profile(out):
    profile = out / "rc_car_local.hpp"
    if profile.is_symlink():
        raise ValueError("Le profil voiture doit être un fichier local")
    return profile.read_bytes() if profile.exists() else None


def configuration(out, role, unpaired, qualified, controls):
    project, chip = TARGETS[role]
    profile = role
    if role != "cyd":
        profile += "-unpaired" if unpaired else "-paired"
        if role == "station" and qualified:
            profile += "-ffb"
        if role == "station" and controls:
            profile += "-controls"
        # Include discovery changes with an optional vehicle config. Never
        # reuse a binary compiled with that header when it is absent.
        if role == "car" and not unpaired and (out / "rc_car_local.hpp").is_file():
            profile += "-local"
    build = pair.external(out / "build" / profile)
    if out not in build.parents:
        raise ValueError("Répertoire de compilation hors du dossier privé")
    build.mkdir(parents=True, mode=0o700, exist_ok=True)
    flags = ["-C", str(pair.ROOT / "firmware" / project), "-B", str(build),
             "-D", f"IDF_TARGET={chip}", "-D", "SDKCONFIG=" + (build / "sdkconfig").as_posix()]
    if role != "cyd":
        flags += ["-D", "RC_PROTOTYPE=ON", "-D",
                  "RC_PAIRING_DIR=" + ("" if unpaired else out.as_posix())]
    if role == "station":
        flags += ["-D", "RC_FFB_QUALIFIED=" + ("ON" if qualified else "OFF"),
                  "-D", "RC_CONTROLS_QUALIFIED=" + ("ON" if controls else "OFF")]
    return flags


def run(args):
    targets = [args.only] if args.only else list(TARGETS)
    if not args.build and not args.bench_isolated:
        raise ValueError("Indiquer --build ou --bench-isolated")
    if args.flash and not (args.bench_isolated and args.build):
        raise ValueError("Le flash nécessite --build et --bench-isolated")
    qualified = args.ffb_qualified or args.controls_qualified
    if args.unpaired and (not args.build or args.bench_isolated or qualified):
        raise ValueError("--unpaired permet uniquement une compilation sans matériel")
    if qualified and ("station" not in targets or not args.build):
        raise ValueError("Les qualifications ne concernent que la compilation de la station")
    if args.only == "cyd" and not args.build:
        raise ValueError("Aucun appairage sur le CYD")
    out = pair.external(args.out)
    ports = {role: getattr(args, role + "_port") for role in targets}
    radio_roles = [role for role in targets if role != "cyd"]
    if args.bench_isolated:
        check_ports(ports if args.flash else {k: ports[k] for k in radio_roles})
    idf = idf_command() if args.build else None
    known = None
    if radio_roles and not args.unpaired:
        if (out / pair.HEADER).exists():
            known = pair.load(out)
            if args.channel is not None and known.channel != args.channel:
                raise ValueError("Le canal demandé diffère de la paire enregistrée")
            if args.bench_isolated:
                for role in radio_roles:
                    verify(role, ports[role], known)
        else:
            if not args.bench_isolated or args.only:
                raise ValueError("Appairer d’abord les deux S3 isolées avec --bench-isolated et --car-port")
            known = pair.provision(out, pair.read_mac(ports["station"]), pair.read_mac(ports["car"]),
                                   args.channel if args.channel is not None else 6, args.bench_isolated)
        print(f"Paire locale vérifiée, canal {known.channel}.", flush=True)
    if not args.build:
        return
    if args.flash and "cyd" in targets:
        verify("cyd", ports["cyd"], known)
    vehicle = vehicle_profile(out) if "car" in targets and not args.unpaired else None
    commands = {role: idf + configuration(out, role, args.unpaired, args.ffb_qualified, args.controls_qualified)
                for role in targets}
    for role, cmd in commands.items():
        print(f"Compilation de {role}", flush=True)
        subprocess.run(cmd + ["build"], check=True)
    if not args.flash:
        print("Compilation terminée, aucune carte flashée.")
        return
    # Compile everything first. Check again immediately before each flash.
    for role, cmd in commands.items():
        if known and pair.load(out) != known:
            raise ValueError("Appairage modifié pendant la compilation")
        if "car" in targets and vehicle_profile(out) != vehicle:
            raise ValueError("Profil voiture modifié pendant la compilation")
        verify(role, ports[role], known)
        print(f"Flash de {role} sur {ports[role]}", flush=True)
        subprocess.run(cmd + ["-p", ports[role], "flash"], check=True)
    print("Flash terminé. Vérifier les états de démarrage avant de poursuivre.")


def main():
    parser = parameters()
    try:
        run(parser.parse_args())
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    except subprocess.SubprocessError:
        parser.error("Échec de la commande ESP-IDF. Les opérations suivantes sont annulées.")


if __name__ == "__main__":
    main()
