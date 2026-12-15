#!/usr/bin/env python3
"""Répertoire neuf par exécution, y compris les rejeux CTest."""
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix='car-calibration-', dir=Path(sys.argv[2])) as data:
    subprocess.run([sys.argv[1], data], check=True)
