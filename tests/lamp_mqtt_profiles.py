"""Build the real lamp MQTT logic against deterministic transport doubles."""
import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("json_include", type=Path, help="ArduinoJson 7.4.3 src directory")
args = parser.parse_args()
if not (args.json_include / "ArduinoJson.h").is_file():
    parser.error("Expected the ArduinoJson src directory")
disabled = "TEST_DISABLED"
lan = "BOARD_LAN_ONLY=1"
isolated = "BOARD_INSECURE_MQTT_NO_VERIFY=1"
with TemporaryDirectory() as work:
    exe = Path(work) / ("lamp-mqtt.exe" if os.name == "nt" else "lamp-mqtt")
    compiler = [os.getenv("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
                "-I", root, "-I", root/"tests/lamp_mqtt_stubs", "-I", root/"tests/cloud_service_stubs",
                "-I", args.json_include, root/"tests/lamp_mqtt_test.cpp", "-o", exe]
    for name, flags in [
        ("default off", [disabled]),
        ("LAN only", [disabled, lan]),
        ("verified TLS", []),
        ("isolated loopback configuration", [isolated]),
        ("isolated private NTP server", [isolated, "TEST_PRIVATE_CLOCK"]),
        ("isolated public time server refused", [isolated, "TEST_PUBLIC_CLOCK"]),
        ("public destination refused", [isolated, "TEST_PUBLIC_HOST"]),
    ]:
        subprocess.run(compiler + ["-D"+flag for flag in flags], check=True)
        subprocess.run([exe], check=True)
        print("PASS", name, flush=True)
    for flags, diagnostic in [
        ([lan], "LAN-only firmware cannot include native cloud MQTT"),
        ([disabled, isolated], "An insecure MQTT test requires an explicit broker configuration"),
        (["TEST_MISSING_CA"], "A trust anchor is required for MQTT"),
        (["BOARD_LAN_ONLY=2", disabled], "Expected binary network flags"),
    ]:
        result = subprocess.run(compiler + ["-D"+flag for flag in flags],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if not result.returncode or diagnostic not in result.stdout:
            raise RuntimeError(f"Expected refusal for {flags}\n{result.stdout}")
        print("PASS rejected", flags)
