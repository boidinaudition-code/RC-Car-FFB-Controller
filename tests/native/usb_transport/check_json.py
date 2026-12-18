#!/usr/bin/env python3
"""Valide le JSON effectivement sérialisé à la borne du descripteur."""
import json
import subprocess
import sys

raw = subprocess.check_output([sys.argv[1]], text=True)
lines = [line for line in raw.splitlines() if line]
assert len(lines) == 1
assert len(lines[0].encode()) < 2560
response = json.loads(lines[0])
assert response["kind"] == "response"
assert response["req_id"] == 14
assert response["status"] == "OK"
data = response["data"]
assert data["vid"] == 0x046D and data["pid"] == 0xC29B
assert len(bytes.fromhex(data["report_descriptor_hex"])) == 1024
assert data["interface"] == 3
print("USB passive maximum-descriptor JSONL: OK (synthetic)")
