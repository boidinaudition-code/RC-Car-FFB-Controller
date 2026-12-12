"""Translate frozen JSON oracles to C++ data, without production calculations."""
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[3]
faces = json.loads((Path(__file__).parent / "six_faces.json").read_text())["faces"]
checks = json.loads((root / "tests/fixtures/ffb/imu-gravity-v1.json").read_text())["checks"]
expected = [f"stationary_axis_{axis}_{sign}" for axis in range(3) for sign in (-1, 1)] + [
    "longitudinal_acceleration_not_gravity", "lateral_acceleration_not_gravity",
    "pure_roll_gyro_sign", "nonfinite_rejected", "sample_gap_rejected"]
assert [entry["name"] for entry in checks] == expected
assert len(faces) == 6 and [face["step"] for face in faces] == list(range(2, 8))
assert all(entry["pass"] is True for entry in checks)
rows = ",".join("{" + ",".join(map(repr, face["accel_m_s2"])) + "}" for face in faces)
content = "#pragma once\ninline constexpr Vec directions[]={" + rows + "};\n"
content += "inline constexpr double kOracleStationaryResidual[]={" + ",".join(repr(entry["residual_m_s2"]) for entry in checks[:6]) + "};\n"
content += "inline constexpr double kOracleRollResidual=" + repr(checks[8]["max_residual_m_s2"]) + ";\n"
content += "inline constexpr unsigned kOracleChecks=" + str(len(checks)) + ";\n"
for name, entry in zip(("Longitudinal", "Lateral"), checks[6:8]):
    content += "inline constexpr Vec kOracle" + name + "={" + ",".join(map(repr, entry["residual"])) + "};\n"
Path(sys.argv[1]).write_text(content)
