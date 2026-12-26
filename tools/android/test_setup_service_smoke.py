import json
from pathlib import Path
import shlex
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

import setup_service_smoke as smoke


class Continued(Exception):
    """The run got past "Continue after cooling"; the later checks need no fake."""


class FakeDevice:
    """The setup service as the smoke sees it: host.json written once a second, kept when the process dies."""

    def __init__(self, dies_after=.2, restarts_after=3.):
        self.now, self.pid, self.resumes = 1000., 0, []
        self.dies_after, self.restarts_after = dies_after, restarts_after
        self.dies = self.starts = None
        self.host = self.result = None
        self.manual, self.heat_wait, self.hot, self.cool_since = True, False, False, None
        self.status, self.temperature, self.level = 0, 250, 100

    # SetupService/SetupPolicy, reduced to the manual, heat and battery pauses
    def start(self):
        self.pid += 100
        self.starts, self.next_tick = None, self.now + 1  # pidof finds the process before its service runs
        self.hot, self.cool_since = self.heat_wait, None

    def tick(self):
        if self.status >= 3 and self.temperature >= 400: self.hot, self.cool_since = True, None
        elif self.hot and self.status <= 1:
            if self.cool_since is None: self.cool_since = self.now
            if self.now - self.cool_since >= 5: self.hot = False
        if self.hot: self.heat_wait = True
        reason = "manual" if self.manual else "heat" if self.heat_wait else "battery" if self.level <= 20 else None
        self.host = {"state": "paused", "updated": int(self.now * 1000), "reason": reason}
        if reason == "heat": self.host["cooled"] = not self.hot
        self.next_tick = self.now + 1

    def alive(self): return self.pid and self.starts is None

    def advance(self, seconds):
        end = self.now + seconds
        while self.now < end:
            self.now = min(end, self.now + .05)
            if self.dies is not None and self.now >= self.dies:
                self.tick()  # its last record, just before the kill arrives
                self.dies, self.starts = None, self.now + self.restarts_after
            if self.starts is not None and self.now >= self.starts: self.start()
            if self.alive() and self.now >= self.next_tick: self.tick()

    def activity(self, mode, pid):
        self.result = {"passed": True}
        if mode == "create":
            self.result["job"] = "0" * 32
            self.start()
        elif mode == "kill-worker":
            self.result["terminated"] = pid
            self.dies = self.now + self.dies_after
        elif mode == "resume":
            if self.starts is not None: self.start()  # a start request brings the process back at once
            self.manual = False
            self.resumes.append(dict(self.host, hot=self.hot))
            if self.heat_wait and not self.hot: self.heat_wait = False
            self.tick()

    def run(self, command, **_):
        self.advance(.05)
        words = shlex.split(command[command.index("shell") + 1]) if "shell" in command else command[3:]
        text, code = "", 0
        if words[:2] == ["am", "start"]:
            mode = words[words.index("mode") + 1]
            self.activity(mode, int(words[-1]) if mode == "kill-worker" else None)
        elif words[0] == "pidof":
            text, code = (str(self.pid), 0) if self.alive() else ("", 1)
        elif words[0] == "run-as":
            value = self.host if words[-1].endswith("/host.json") else self.result
            if words[2] == "test" or "cat" in words and value is None: code = 1
            elif "cat" in words: text = json.dumps(value)
            elif words[2] == "ls": text = "heat-pause.json" if self.heat_wait else ""
        elif words[:3] == ["cmd", "thermalservice", "override-status"]: self.status = int(words[3])
        elif words[:3] == ["cmd", "battery", "set"]:
            if words[-2] == "temp":
                if words[-1] == "400" and len(self.resumes) == 2: raise Continued
                self.temperature = int(words[-1])
            elif words[-2] == "level": self.level = int(words[-1])
        elif words[0] == "getprop": text = "1"
        elif words == ["dumpsys", "thermalservice"]: text = "IsStatusOverride: false\nThermal Status: 0"
        elif words[:3] == ["dumpsys", "activity", "services"]: text = "isForeground=true"
        elif words[:3] == ["dumpsys", "activity", "top"]: text = ".SetupActivity"
        if code and _.get("check"): raise subprocess.CalledProcessError(code, command)
        return subprocess.CompletedProcess(command, code, text.encode(), b"")


class SetupServiceSmokeTest(unittest.TestCase):
    def reach_continue(self, device):
        clock = SimpleNamespace(monotonic=lambda: device.now, sleep=device.advance)
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(smoke, "time", clock), \
                mock.patch.object(smoke.adb_util, "run", device.run), \
                mock.patch.object(smoke.adb_util, "wait_until_ready"), mock.patch("builtins.print"), \
                mock.patch("sys.argv", ["smoke", "--serial", "fake", "--output", str(Path(folder) / "result.json")]):
            with self.assertRaises(Continued): smoke.main()

    def test_continue_waits_for_the_restarted_service_to_cool_down(self):
        # The killed process leaves a record newer than any read before the kill, still saying "cooled".
        # Continue sent on that record reaches a service that has to cool down first, and is not taken.
        for dies_after, restarts_after in ((.0, .3), (.2, 3.), (1.5, 8.)):
            with self.subTest(dies_after=dies_after, restarts_after=restarts_after):
                device = FakeDevice(dies_after, restarts_after)
                self.reach_continue(device)
                self.assertFalse(device.resumes[-1]["hot"])

    def test_a_service_that_does_not_come_back_fails(self):
        with self.assertRaisesRegex(AssertionError, "sticky process recovery timed out"):
            self.reach_continue(FakeDevice(restarts_after=1e9))


if __name__ == "__main__": unittest.main()
