"""Bounded mutation probes: each must compile, then fail the production tests."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
source = root / "firmware/car/components/imu"
build = root / "build"
build.mkdir(exist_ok=True)
mutants = [
    ("gyro_sign", "imu.cpp", "up[i]-=dt*cross[i]", "up[i]+=dt*cross[i]"),
    ("anti_alias_cutoff", "imu.cpp", "w=2*kPi*12/208", "w=2*kPi*20/208"),
    ("stale_inclusive", "imu.cpp", "now-last_us_>=15000", "now-last_us_>15000"),
    ("gyro_strict", "calibration.cpp", "norm(sub(s.gyro,*bw))<kPi/180", "norm(sub(s.gyro,*bw))<=kPi/180"),
    ("service_timeout_reuses_sample", "service.cpp", "invalidate(fault,now);", "if(fault!=Error::Timeout)invalidate(fault,now);"),
]
with tempfile.TemporaryDirectory(prefix="imu-mutations-", dir=build) as temp:
    work = Path(temp)
    subprocess.run(["python3", str(Path(__file__).with_name("fixture_header.py")), str(work / "fixtures.hpp")], check=True)
    for name, file, before, after in mutants:
        text = (source / file).read_text()
        assert text.count(before) == 1, (name, "mutation target changed")
        path = work / name
        path.mkdir()
        for unit in ("imu.cpp", "calibration.cpp", "service.cpp"):
            (path / unit).write_text(text.replace(before, after) if unit == file else (source / unit).read_text())
        exe = path / "probe"
        subprocess.run([
            shutil.which("c++") or "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic",
            "-I" + str(source / "include"), "-I" + str(root / "components/contracts/include"), "-I" + str(work),
            str(path / "imu.cpp"), str(path / "calibration.cpp"), str(path / "service.cpp"),
            str(Path(__file__).with_name("imu_test.cpp")), "-o", str(exe),
        ], check=True, timeout=60)
        result = subprocess.run([str(exe)], text=True, capture_output=True, timeout=30)
        assert result.returncode != 0, (name, "SURVIVED")
        print(name + ": KILLED; " + result.stderr.strip())
print(f"{len(mutants)}/{len(mutants)} compiling mutations rejected by production tests (synthetic only)")
