"""Require a greeting and two heartbeats from a fresh virtual boot."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
with subprocess.Popen([root / "scripts/emulate.sh"], cwd=root,
                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as vm:
    try:
        log, _ = vm.communicate(timeout=6)
    except subprocess.TimeoutExpired:
        vm.terminate()
        log, _ = vm.communicate()
    else:
        print(log.decode(errors="replace"))
        raise SystemExit("QEMU exited early")
output = log.decode(errors="replace")
print(output)
for line in ["GigiRadar | Hello, world! | ESP32-S3",
             "GigiRadar uptime: 1 s", "GigiRadar uptime: 2 s"]:
    if line not in output:
        raise SystemExit("Missing serial output: " + line)
print("ESP32-S3 smoke test passed")
