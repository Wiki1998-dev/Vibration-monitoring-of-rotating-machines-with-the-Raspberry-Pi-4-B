"""Runs the finished service with recordings and a real MQTT broker.

usage: test_service.py /path/to/mcmd
"""

import json
import math
import random
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

MCMD = sys.argv.pop(1)
RATE = 26667.0
SCALE = 0.004785645
WINDOW = 32768
SHAFT = 1480 / 60
OUTER = SHAFT * 9 / 2 * (1 - 7.94 / 39.04)


def recording(path, windows, velocity=0.5, impacts=False, gap_at=None):
    """x: 1x rotation with the given RMS velocity in mm/s, z: also 1 g"""
    rng = random.Random(1)
    count = windows * WINDOW
    omega = 2 * math.pi * SHAFT
    amplitude = velocity * 1e-3 * math.sqrt(2) * omega / SCALE
    ringing = [0.0] * count
    if impacts:
        moment = 0.0
        while moment < count / RATE:
            first = int(moment * RATE) + 1
            for i in range(first, min(first + 100, count)):
                t = i / RATE - moment
                ringing[i] += 6 / SCALE * math.exp(-1500 * t) * math.sin(2 * math.pi * 4500 * t)
            moment += 1.01 / OUTER
    with path.open("wb") as stream:
        shift = 0
        for i in range(count):
            if i == gap_at:
                shift = 10_000_000
            x = amplitude * math.sin(omega * i / RATE) + rng.gauss(0, 40) + ringing[i]
            stream.write(struct.pack("<hhhhq", round(x), round(rng.gauss(0, 40)),
                                     round(2049 + rng.gauss(0, 40)), 0,
                                     int(i / RATE * 1e9) + shift))


def config(path, text="", machine="pump-1"):
    path.write_text(f"[machine]\nname = {machine}\nshaft_rpm = 1480\nconfirm = 3\n"
                    "[bearing]\nballs = 9\nball_diameter = 7.94\npitch_diameter = 39.04\n" + text)
    return path


def messages(output):
    result = []
    for line in output.splitlines():
        name, _, text = line.partition(" ")
        result.append((name, json.loads(text)))
    return result


class Service(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.folder)
        self.conf = self.folder / "mcmd.conf"
        self.data = self.folder / "data.bin"

    def run_service(self):
        done = subprocess.run([MCMD, "-c", self.conf, "-r", self.data], capture_output=True,
                              text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stderr, "")
        return messages(done.stdout)

    def test_good_machine(self):
        config(self.conf)
        recording(self.data, 4)
        found = self.run_service()
        self.assertEqual([m["state"] for n, m in found if n == "status"],
                         ["running", "no_data", "stopped"])
        results = [m for n, m in found if n == "condition"]
        self.assertEqual(len(results), 4)
        self.assertFalse([m for n, m in found if n == "event"])
        self.assertEqual(results[0]["zone"], "A")
        self.assertAlmostEqual(results[0]["velocity_rms_mm_s"][0], 0.5, delta=0.02)
        self.assertAlmostEqual(results[0]["rate_hz"], RATE, delta=1)

    def test_unbalance(self):
        config(self.conf)
        recording(self.data, 4, velocity=6.0)
        events = [m for n, m in self.run_service() if n == "event"]
        self.assertEqual(len(events), 1)
        self.assertEqual((events[0]["kind"], events[0]["from"], events[0]["to"]),
                         ("severity", "A", "D"))
        self.assertAlmostEqual(events[0]["value"], 6.0, delta=0.1)

    def test_damaged_bearing(self):
        config(self.conf)
        recording(self.data, 4, impacts=True)
        found = self.run_service()
        events = [m for n, m in found if n == "event"]
        self.assertEqual([(e["kind"], e["subject"], e["to"]) for e in events],
                         [("bearing", "outer_race", "alarm")])
        self.assertEqual([m["zone"] for n, m in found if n == "condition"], ["A"] * 4)

    def test_gap_discards_the_window(self):
        config(self.conf)
        recording(self.data, 3, gap_at=WINDOW + 1000)
        results = [m for n, m in self.run_service() if n == "condition"]
        self.assertEqual([m["gaps"] for m in results], [0, 1])

    def test_wrong_configuration_is_explained(self):
        cases = {
            "[machine]\nspeed = 1\n": ":2: unknown setting",
            "[machine]\nshaft_rpm = fast\n": ":2: a number is missing",
            "[machine]\nvelocity_limits = 1, 2\n": ":2: more numbers",
            "[machine]\nvelocity_limits = 3, 2, 1\n": "must increase",
            "[machine]\nconfirm = 2.5\n": ":2: an integer",
            "[machine]\nname = a/b\n": "contains / + #",
            '[machine]\nname = a"b\n': ":2: quotes",
            "[machine\n": ":1: invalid section",
            "nonsense\n": ":1: 'name = value'",
            "[bearing]\nballs = 9\nball_diameter = 50\npitch_diameter = 39\n": "must be smaller",
            "[mqtt]\nusername = me\n": "needs ca_file",
        }
        for text, reason in cases.items():
            self.conf.write_text(text)
            done = subprocess.run([MCMD, "-c", self.conf], capture_output=True, text=True,
                                  timeout=10)
            self.assertEqual(done.returncode, 1, text)
            self.assertIn(reason, done.stderr)

    def test_waits_for_a_missing_sensor(self):
        config(self.conf)
        service = subprocess.Popen([MCMD, "-c", self.conf], stdout=subprocess.PIPE, text=True)
        time.sleep(2.5)
        service.send_signal(signal.SIGTERM)
        output, _ = service.communicate(timeout=5)
        self.assertEqual(service.returncode, 0)
        self.assertEqual([m["state"] for _, m in messages(output)], ["no_data", "stopped"])

    def test_shipped_configuration_is_valid(self):
        shutil.copy(Path(__file__).parents[1] / "config" / "mcmd.conf", self.conf)
        recording(self.data, 1)
        self.run_service()


@unittest.skipUnless(shutil.which("mosquitto") and shutil.which("mosquitto_sub"), "no broker")
class Mqtt(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.folder)
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]

    def start_broker(self):
        conf = self.folder / "mosquitto.conf"
        conf.write_text(f"listener {self.port} 127.0.0.1\nallow_anonymous true\n")
        broker = subprocess.Popen(["mosquitto", "-c", conf], stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
        self.addCleanup(broker.wait)
        self.addCleanup(broker.kill)
        time.sleep(0.5)
        return broker

    def retained(self):
        """Messages that a new subscriber gets"""
        done = subprocess.run(["mosquitto_sub", "-p", str(self.port), "-t", "plant/#", "-v",
                               "-W", "1"], capture_output=True, text=True)
        return dict(line.split(" ", 1) for line in done.stdout.splitlines())

    def test_messages_survive_a_late_broker(self):
        conf = config(self.folder / "c", f"[mqtt]\nhost = 127.0.0.1\nport = {self.port}\n"
                                         "topic = plant\n")
        service = subprocess.Popen([MCMD, "-c", conf], stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, text=True)
        self.addCleanup(service.communicate)
        self.addCleanup(service.kill)
        time.sleep(1)
        broker = self.start_broker()
        found = {}
        for _ in range(20):
            found = self.retained()
            if len(found) == 2:
                break
        self.assertEqual(found.get("plant/pump-1/online"), "true")
        self.assertEqual(json.loads(found["plant/pump-1/status"])["state"], "no_data")

        broker.kill()  # and one that restarts
        broker.wait()
        self.start_broker()
        for _ in range(20):
            found = self.retained()
            if found:
                break
        self.assertEqual(found.get("plant/pump-1/online"), "true")

        service.kill()  # the broker must notice
        time.sleep(0.5)
        self.assertEqual(self.retained().get("plant/pump-1/online"), "false")


if __name__ == "__main__":
    unittest.main()
