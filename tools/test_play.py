"""Pressing Play, up to the moment the game would start: the settings all become something the game can take.
No window opens and no game runs."""
import importlib.machinery
import importlib.util
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tools"))
sys.dont_write_bytecode = True
loader = importlib.machinery.SourceFileLoader("launcher", str(ROOT / "launcher.pyw"))
launcher = importlib.util.module_from_spec(importlib.util.spec_from_loader("launcher", loader))
loader.exec_module(launcher)

PROFILE = 'Runtime = @{\n    RECOMP_RENDER_SCALE = "1"\n}\n'


class PlayTest(unittest.TestCase):
    def setUp(self):
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)
        (self.home / "tools").mkdir()
        (self.home / "tools" / "qpr2_runtime.psd1").write_text(PROFILE)
        fake = SimpleNamespace(missing_pieces=lambda env: "", program=lambda: "game", runtime_profile=dict,
                               library_path=lambda env: None)
        for name, value in (("RECOMP", str(self.home)), ("DATA", str(self.home)), ("SAVED", str(self.home / "launcher.json")),
                            ("PLAY_REQUEST", str(self.home / "asked.json")), ("PREBUILT", True), ("linux", fake),
                            ("game_running", lambda: False), ("controllers", lambda: 1)):
            patch = mock.patch.object(launcher, name, value, create=True)
            patch.start()
            self.addCleanup(patch.stop)

    def environment(self, choices):
        env = launcher.player_environment(choices)
        for name, value in env.items():
            self.assertIsInstance(name, str)
            self.assertIsInstance(value, str, name)
        return env

    def press(self, act):
        """The launcher without its window; what it would have started."""
        started = []
        app = launcher.Launcher.__new__(launcher.Launcher)
        app.choices, app.pick, app.task, app.testing = launcher.load_choices(), {}, None, None
        app.save = lambda: None
        app.window = SimpleNamespace(after=lambda *a: started.append("listening"))
        app.start = lambda what, command, message, env=None, **more: started.append((what, env))
        act(app)
        return started

    def test_play_starts_the_game(self):
        (what, env), = self.press(lambda app: app.play())
        self.assertEqual(what, "play")
        self.assertIn("QPR2_FRAME_RATE", env)

    def test_try_in_game_starts_it_too(self):
        Path(launcher.PLAY_REQUEST).write_text(json.dumps({"vehicle": "Blaze", "show": "trick:Superman"}))
        (what, env), listening = self.press(lambda app: app.watch_requests())
        self.assertEqual((what, env["QPR2_VEHICLE_PICK"], env["QPR2_MOVE_SHOW"]), ("play", "Blaze", "trick:Superman"))
        self.assertEqual(listening, "listening")

    def test_it_goes_on_listening_after_a_failure(self):
        Path(launcher.PLAY_REQUEST).write_text(json.dumps({"vehicle": "Blaze"}))
        heard = []
        app = launcher.Launcher.__new__(launcher.Launcher)
        app.task = app.testing = None
        app.window = SimpleNamespace(after=lambda *a: heard.append(a))
        with mock.patch.object(launcher.Launcher, "play", side_effect=KeyError("env")), self.assertRaises(KeyError):
            app.watch_requests()
        self.assertEqual(len(heard), 1)

    def test_every_choice_of_every_setting(self):
        plain = launcher.load_choices()
        self.environment(plain)
        for s in launcher.SETTINGS:
            values = ([o[1] for o in s["options"]] if s["kind"] == "choice" else [True, False] if s["kind"] == "switch"
                      else [0, 100] if s["kind"] == "slider" else ["none", "65"] if s["kind"] == "key" else [])
            for value in values:
                with self.subTest(setting=s["key"], value=value):
                    self.environment(dict(plain, **{s["key"]: value}))


if __name__ == "__main__":
    unittest.main()
