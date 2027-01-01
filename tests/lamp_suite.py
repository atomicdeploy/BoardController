"""Host-only LampController tests. No network except loopback fixtures."""
from pathlib import Path
import argparse
import os
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
args = argparse.ArgumentParser(description=__doc__)
args.add_argument("--arduino-json", type=Path, help="ArduinoJson 7.4.3 src directory")
options = args.parse_args()
def run(*cmd):
    subprocess.run(cmd, cwd=root, check=True)

with tempfile.TemporaryDirectory() as output:
    for source in ("lamp_accounts","lamp_access","lamp_catalog","lamp_format","lamp_web","lamp_cue","lamp_shell_test"):
        print("Checking",source,flush=True)
        exe=Path(output)/(source+(".exe" if os.name=="nt" else ""))
        run(os.getenv("CXX","g++"),"-std=c++17","-Wall","-Wextra","-Werror",
            "-I",root,"tests/"+source+".cpp","-o",exe)
        run(exe)
for source in ("test_lamp_telnet.py","test_upnp_methods.py"):
    run(sys.executable,"-B","tests/"+source)
if options.arduino_json:
    run(sys.executable,"-B","tests/lamp_mqtt_profiles.py",options.arduino_json.resolve())
else:
    print("MQTT profiles skipped. Supply --arduino-json for the full suite.")
run("node","tools/lamp-web/generate.mjs","--check")
for test in ("tests/lamp_web_test.mjs","tests/lamp_upload_test.mjs","tests/lamp_report_test.mjs","tools/test-lamp-cli.mjs"):
    run("node",test)
