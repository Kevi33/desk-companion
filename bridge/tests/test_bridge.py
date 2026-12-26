"""Unit-Tests der Bridge (nur Standardbibliothek):  python -m unittest discover -s tests"""
import json
import os
import sqlite3
import sys
import tempfile
import time
import unittest
from datetime import datetime, timedelta, timezone

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from companion import claude_usage as cu  # noqa: E402
from companion import focus  # noqa: E402
from companion.config import DEFAULT_CONFIG, ConfigStore, night_active  # noqa: E402
from companion.hooks import HookTracker, activity_level  # noqa: E402
from companion.notifications import AppAlerts, ToastWatcher, app_name, toast_title  # noqa: E402
from companion.state import BridgeState, IdleDecider  # noqa: E402
from companion.tasks import TaskBoard  # noqa: E402
from companion.watchers import ResolveWatcher  # noqa: E402
from companion import weather as wxmod  # noqa: E402
from companion.device_settings import filter_settable  # noqa: E402


class ConfigTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.store = ConfigStore(os.path.join(self.tmp, "config.json"))

    def test_defaults_written(self):
        self.assertTrue(os.path.exists(self.store.path))
        self.assertEqual(self.store.get()["palette"], "terracotta_ice")

    def test_validation_clamps_and_normalizes(self):
        changed, errors = self.store.update({
            "animation": {"speed": 99, "cols": "12"},
            "custom_palette": {"dots": ["#ff0000", "00ff00", "nope"]},
            "led": {"max_brightness": -5},
            "bogus": 1,
        })
        self.assertTrue(changed)
        cfg = self.store.get()
        self.assertEqual(cfg["animation"]["speed"], 3.0)
        self.assertEqual(cfg["animation"]["cols"], 12)
        self.assertEqual(cfg["custom_palette"]["dots"], ["#FF0000", "#00FF00"])
        self.assertEqual(cfg["led"]["max_brightness"], 0)
        self.assertTrue(any("bogus" in e for e in errors))

    def test_idle_animation_option(self):
        self.assertEqual(self.store.get()["animation"]["idle"], "matrix")
        self.store.update({"animation": {"idle": "kugel", "cycle_min": 0}})
        anim = self.store.device_config()["anim"]
        self.assertEqual((anim["idle"], anim["cycle_min"]), ("kugel", 1))
        _, errors = self.store.update({"animation": {"idle": "wuerfel"}})
        self.assertEqual(self.store.get()["animation"]["idle"], "kugel")
        self.assertTrue(errors)

    def test_orientation_option(self):
        self.assertEqual(self.store.get()["display"]["orientation"], "auto")
        self.store.update({"display": {"orientation": "hoch"}})
        self.assertEqual(self.store.device_config()["display"]["orientation"], "hoch")
        _, errors = self.store.update({"display": {"orientation": "schief"}})
        self.assertEqual(self.store.get()["display"]["orientation"], "hoch")
        self.assertTrue(errors)

    def test_rev_increments_only_on_change(self):
        rev = self.store.rev
        self.store.update({"palette": "cyberpunk_neon"})
        self.assertEqual(self.store.rev, rev + 1)
        self.store.update({"palette": "cyberpunk_neon"})
        self.assertEqual(self.store.rev, rev + 1)

    def test_custom_palette_resolution(self):
        self.store.update({"palette": "custom", "custom_palette": {"dots": ["#112233", "#445566"]}})
        pal = self.store.palette()
        self.assertEqual(pal["id"], "custom")
        self.assertEqual(pal["dots"], ["#112233", "#445566"])
        self.assertEqual(len(pal["weights"]), 2)

    def test_night_window_over_midnight(self):
        cfg = {"night": {"enabled": True, "start": "23:00", "end": "07:00"}}
        self.assertTrue(night_active(cfg, 23 * 60 + 30))
        self.assertTrue(night_active(cfg, 3 * 60))
        self.assertFalse(night_active(cfg, 12 * 60))
        cfg["night"]["enabled"] = False
        self.assertFalse(night_active(cfg, 3 * 60))


class IdleTests(unittest.TestCase):
    def cfg(self):
        import copy
        return copy.deepcopy(DEFAULT_CONFIG)

    def test_hysteresis(self):
        d = IdleDecider()
        cfg = self.cfg()
        t0 = 1000.0
        busy = {"cpu": 80, "gpu": 1, "down": 0}
        calm = {"cpu": 2, "gpu": 1, "down": 0}
        self.assertTrue(d.update(t0, cfg, busy, False, False, False)[0], "kurze Spitze -> noch idle")
        idle, why = d.update(t0 + 2.5, cfg, busy, False, False, False)
        self.assertFalse(idle)
        self.assertEqual(why, "cpu")
        self.assertFalse(d.update(t0 + 10, cfg, calm, False, False, False)[0], "Ruhe < 30 s -> aktiv")
        self.assertTrue(d.update(t0 + 41, cfg, calm, False, False, False)[0])

    def test_task_and_alert_are_immediate(self):
        d = IdleDecider()
        cfg = self.cfg()
        calm = {"cpu": 1, "gpu": 0, "down": 0}
        self.assertEqual(d.update(1.0, cfg, calm, True, False, False), (False, "task"))
        d2 = IdleDecider()
        self.assertEqual(d2.update(1.0, cfg, calm, False, False, True), (False, "alert"))

    def test_manual_mode(self):
        cfg = self.cfg()
        cfg["idle"]["mode"] = "idle"
        self.assertEqual(IdleDecider().update(1.0, cfg, {"cpu": 99}, True, True, False), (True, "manual"))


class HookTests(unittest.TestCase):
    class Cfg:
        def section(self, name):
            return DEFAULT_CONFIG[name]

    def test_alert_lifecycle(self):
        rings = []
        h = HookTracker(self.Cfg(), on_alert=rings.append)
        h.ingest({"event": "UserPromptSubmit", "session": "s1", "project": "demo"})
        h.ingest({"event": "PreToolUse", "session": "s1", "tool": "AskUserQuestion"})
        v = h.view()
        self.assertEqual(v["alert"]["text"], "Frage an dich")
        self.assertEqual(len(rings), 1)
        h.ingest({"event": "Notification", "session": "s1", "ntype": "permission_prompt"})
        self.assertEqual(len(rings), 1, "zweiter Alert derselben Sitzung wird ignoriert")
        h.ingest({"event": "PostToolUse", "session": "s1"})
        self.assertIsNone(h.view()["alert"])

    def test_idle_prompt_filtered_by_default(self):
        h = HookTracker(self.Cfg())
        h.ingest({"event": "Notification", "session": "s2", "ntype": "idle_prompt"})
        self.assertIsNone(h.view()["alert"], "idle_prompt ist standardmäßig aus")

    def test_activity_and_working(self):
        h = HookTracker(self.Cfg())
        h.ingest({"event": "UserPromptSubmit", "session": "a"})
        for _ in range(5):
            h.ingest({"event": "PostToolUse", "session": "a"})
        v = h.view()
        self.assertEqual(v["a"], 2)
        self.assertTrue(v["working"])
        self.assertEqual(v["e"], "p")
        h.ingest({"event": "Stop", "session": "a"})
        self.assertEqual(h.view()["e"], "s")
        self.assertEqual([activity_level(n) for n in (0, 1, 3, 4, 9, 10)], [0, 1, 1, 2, 2, 3])


class TaskTests(unittest.TestCase):
    def test_progress_and_done(self):
        b = TaskBoard()
        b.update({"id": "build", "label": "Build", "progress": 10})
        b.update({"id": "build", "progress": 55.5})
        t = b.view()[0]
        self.assertEqual((t["label"], t["progress"], t["state"]), ("Build", 55.5, "running"))
        b.update({"id": "build", "state": "done"})
        self.assertEqual(b.view()[0]["progress"], 100.0)
        self.assertFalse(b.running())

    def test_indeterminate_and_validation(self):
        b = TaskBoard()
        b.update({"id": "dl", "progress": None})
        self.assertIsNone(b.view()[0]["progress"])
        with self.assertRaises(ValueError):
            b.update({"id": "x", "progress": "viel"})
        with self.assertRaises(ValueError):
            b.update({"id": "x", "state": "kaputt"})


class UsageParsingTests(unittest.TestCase):
    NOW = datetime(2026, 10, 14, 2, 30, tzinfo=timezone.utc)

    def test_endpoint_idle_answer(self):
        body = ('{"five_hour":{"utilization":0.0,"resets_at":null},"seven_day":{"utilization":40.0,'
                '"resets_at":"2026-10-14T15:00:00.006703+00:00"},"limits":[{"kind":"weekly_scoped","percent":0,'
                '"resets_at":"2026-10-14T15:00:00Z","scope":{"model":{"display_name":"Fable"}}}],'
                '"extra_usage":{"is_enabled":false}}')
        r = cu.parse_usage_json(body, self.NOW)
        self.assertIsNone(r.session)
        self.assertEqual(r.week.pct, 40)
        self.assertEqual(r.fable.pct, 0)
        self.assertEqual((r.kind, r.session_limit), ("pro", "applies"))

    def test_endpoint_running_session_and_week_only(self):
        body = ('{"five_hour":{"utilization":35,"resets_at":"2026-10-14T04:00:00Z"},'
                '"seven_day":{"utilization":20.4,"resets_at":"2026-10-19T00:00:00Z"}}')
        r = cu.parse_usage_json(body, self.NOW)
        self.assertEqual((r.session.pct, r.week.pct), (35, 20))
        ultra = '{"five_hour":null,"seven_day":{"utilization":48,"resets_at":"2026-10-20T00:00:00Z"}}'
        self.assertEqual(cu.parse_usage_json(ultra, self.NOW).kind, "week")

    def test_endpoint_spend_only(self):
        body = ('{"limits":[{"kind":"spend","group":"monthly","percent":54,'
                '"resets_at":"2026-11-01T00:00:00Z"}]}')
        r = cu.parse_usage_json(body, self.NOW)
        self.assertEqual((r.kind, r.spend_pct), ("ent", 54))

    def test_cli_text(self):
        now = datetime.now(timezone.utc)
        soon = (now + timedelta(hours=2)).astimezone()
        later = (now + timedelta(days=3)).astimezone()

        def fmt(d):
            h12 = d.hour % 12 or 12
            return f"{d.strftime('%b')} {d.day}, {h12}:{d.minute:02d}{'pm' if d.hour >= 12 else 'am'} (Europe/Berlin)"

        text = (f"Current session: 42% used · resets {fmt(soon)}\n"
                f"Current week (all models): 17% used · resets {fmt(later)}\n"
                f"Current week (Fable): 3% used · resets {fmt(later)}\n")
        r = cu.parse_usage_text(text, now)
        self.assertEqual((r.session.pct, r.week.pct, r.fable.pct), (42, 17, 3))
        self.assertAlmostEqual((r.session.resets_at - now).total_seconds() / 3600, 2, delta=0.05)

    def test_cli_not_started_and_logged_out(self):
        now = datetime.now(timezone.utc)
        r = cu.parse_usage_text("Current session: 0% used\nCurrent week (all models): 38% used", now)
        self.assertIsNone(r.session)
        self.assertEqual(r.week.pct, 38)
        with self.assertRaises(cu.UsageError) as ctx:
            cu.parse_usage_text("Invalid API key · Please run /login", now)
        self.assertEqual(ctx.exception.state, "no_login")

    def test_clock_formats(self):
        self.assertEqual(cu._parse_clock("7am"), (7, 0))
        self.assertEqual(cu._parse_clock("9:59pm"), (21, 59))
        self.assertEqual(cu._parse_clock("7 PM"), (19, 0))
        self.assertEqual(cu._parse_clock("12:00 a.m."), (0, 0))
        self.assertEqual(cu._parse_clock("19:00"), (19, 0))
        self.assertIsNone(cu._parse_clock("25:00"))

    def test_pace(self):
        self.assertEqual(cu.pace_pct(180, 300), 40.0)
        self.assertIsNone(cu.pace_pct(-1, 300))
        self.assertEqual(cu.format_reset(80), "1h 20m")
        self.assertEqual(cu.format_reset(7320), "5d 2h")


class AlertFocusTests(unittest.TestCase):
    """Tippen am Display holt das wartende Programm nach vorn; erledigt wird automatisch."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.store = ConfigStore(os.path.join(self.tmp, "config.json"))
        self.hooks = HookTracker(self.store)
        self._orig = focus.focus_target
        self.calls = []
        focus.focus_target = lambda t: self.calls.append(t) or True

    def tearDown(self):
        focus.focus_target = self._orig

    def test_alert_keeps_window_target_and_clears_on_stop(self):
        win = {"chain": [[4711, "claude.exe"], ["x", "kaputt"], [42, "WindowsTerminal.exe"]], "console": 0}
        self.hooks.ingest({"event": "Notification", "session": "s1", "ntype": "permission_prompt", "win": win})
        alert = self.hooks.view()["alert"]
        self.assertFalse(alert["opened"])
        self.assertEqual(self.hooks.open(alert["seq"])["chain"], [[4711, "claude.exe"], [42, "WindowsTerminal.exe"]])
        self.assertTrue(self.hooks.view()["alert"]["opened"])
        self.assertIsNone(self.hooks.open(alert["seq"] + 99))
        self.assertFalse(self.hooks.dismiss(alert["seq"] + 99))
        self.hooks.ingest({"event": "Stop", "session": "s1"})      # Claude macht weiter -> erledigt
        self.assertIsNone(self.hooks.view()["alert"])

    def test_tap_focuses_instead_of_dismissing(self):
        state = BridgeState(self.store, None, None, self.hooks, None)
        self.hooks.ingest({"event": "Notification", "session": "s1", "ntype": "permission_prompt",
                           "win": {"chain": [[7, "Code.exe"]]}})
        seq = self.hooks.view()["alert"]["seq"]
        self.assertEqual(state.handle_device({"type": "action", "action": "focus", "seq": seq}, "push", "d"),
                         {"ok": True, "action": "focus"})
        self.assertEqual(self.calls[0]["chain"], [[7, "Code.exe"]])
        self.assertIsNotNone(self.hooks.view()["alert"])           # bleibt, bis es erledigt ist
        self.store.update({"alerts": {"tap": "dismiss"}})
        self.assertEqual(state.alert_tap(seq)["action"], "dismiss")
        self.assertIsNone(self.hooks.view()["alert"])

    def test_device_set_only_allowed_keys(self):
        state = BridgeState(self.store, None, None, self.hooks, None)
        rev = self.store.rev
        r = state.handle_device({"type": "set", "id": "x", "cfg": {
            "display": {"clock": "12h"},
            "alerts": {"apps_ignore": ["x"]},                      # Ignorierliste ist am Handy nicht erlaubt
            "palette": "amber_mono",
            "server": {"port": 9999},
        }}, "push", "d")
        self.assertTrue(r["ok"])
        cfg = self.store.get()
        self.assertEqual(cfg["display"]["clock"], "12h")
        self.assertEqual(cfg["palette"], "amber_mono")
        self.assertEqual(cfg["alerts"]["apps_ignore"], DEFAULT_CONFIG["alerts"]["apps_ignore"])
        self.assertEqual(cfg["server"]["port"], DEFAULT_CONFIG["server"]["port"])
        self.assertGreater(self.store.rev, rev)
        ui = self.store.device_config()["ui"]
        pal = next(i for i in ui["items"] if i.get("p") == "palette")
        self.assertIn("amber_mono", [o[0] for o in pal["o"]])
        self.assertEqual(ui["v"]["display.clock"], "12h")
        self.assertEqual(ui["v"]["palette"], "amber_mono")
        # jeder Eintrag am Handy hat einen Wert und ist auch wirklich setzbar
        for it in ui["items"]:
            if "p" in it:
                self.assertIn(it["p"], ui["v"])
                self.assertIsNotNone(ui["v"][it["p"]], it["p"])
        # Mehrfachauswahl und Uhrzeit
        r = state.handle_device({"type": "set", "id": "x", "cfg": {
            "claude": {"alert_on": ["permission"]}, "night": {"start": "22:15"}}}, "push", "d")
        self.assertTrue(r["ok"], r)
        self.assertEqual(self.store.get()["claude"]["alert_on"], ["permission"])
        self.assertEqual(self.store.get()["night"]["start"], "22:15")
        # adb/Server bleiben tabu
        state.handle_device({"type": "set", "id": "x", "cfg": {"adb": {"enabled": False}}}, "push", "d")
        self.assertTrue(self.store.get()["adb"]["enabled"])
        # ungültige Werte werden wie beim Web-UI abgelehnt
        r = state.handle_device({"type": "set", "id": "x", "cfg": {"display": {"clock": "99h"}}}, "push", "d")
        self.assertFalse(r["ok"])
        self.assertEqual(self.store.get()["display"]["clock"], "12h")

    def test_claude_alert_has_priority_over_app_messages(self):
        apps = AppAlerts(self.store, self.hooks)
        state = BridgeState(self.store, None, None, self.hooks, None, apps)
        apps.add(1, "Mattermost.Desktop", "Max")
        m = state._merged_alert(self.store.get(), self.hooks.view()["alert"])
        self.assertEqual((m["text"], m["project"], m["more"], m["hint"]), ("Mattermost", "Max", 0, "Tippen = öffnen"))
        self.hooks.ingest({"event": "Notification", "session": "s1", "ntype": "permission_prompt"})
        m = state._merged_alert(self.store.get(), self.hooks.view()["alert"])
        self.assertEqual((m["text"], m["more"]), ("Erlaubnis nötig!", 1))
        self.hooks.dismiss()                                       # lange drücken = verwerfen
        state.alert_tap(None)                                      # jetzt die App-Mitteilung
        self.assertEqual(self.calls[-1], {"aumid": "Mattermost.Desktop"})
        self.assertEqual(state._merged_alert(self.store.get(), None)["hint"], "geöffnet")


class NotificationTests(unittest.TestCase):
    """Windows-Mitteilungen aus einer nachgebauten wpndatabase.db."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.store = ConfigStore(os.path.join(self.tmp, "config.json"))
        self.db = os.path.join(self.tmp, "wpndatabase.db")
        con = sqlite3.connect(self.db)
        con.execute("CREATE TABLE NotificationHandler (RecordId INTEGER PRIMARY KEY, PrimaryId TEXT NOT NULL, "
                    "HandlerType TEXT)")
        con.execute("CREATE TABLE Notification ([Order] INTEGER NOT NULL PRIMARY KEY, Id INTEGER NOT NULL, "
                    "HandlerId INTEGER, Type TEXT NOT NULL, Payload BLOB, PayloadType TEXT NOT NULL)")
        con.executemany("INSERT INTO NotificationHandler VALUES (?, ?, ?)", [
            (1, "Mattermost.Desktop", "app:desktop"), (2, "Claude_pzs8sxrjxfjjc!Claude", "app:immersive"),
            (3, "Windows.SystemToast.AutoPlay", "app:system")])
        self._toast(con, 10, 1, "Alt")              # lag schon vor dem Start im Info-Center
        con.commit()
        con.close()
        self.hooks = HookTracker(self.store)
        self.apps = AppAlerts(self.store, self.hooks)
        self.watcher = ToastWatcher(self.store, self.apps, db_path=self.db)
        self._fg = focus.foreground_app
        focus.foreground_app = lambda: (0, "", "")

    def tearDown(self):
        focus.foreground_app = self._fg

    @staticmethod
    def _toast(con, tid, handler, title):
        payload = ("<toast><visual><binding template=\"ToastGeneric\"><text>%s</text>"
                   "<text>geheimer Inhalt</text></binding></visual></toast>" % title)
        con.execute("INSERT INTO Notification ([Order], Id, HandlerId, Type, Payload, PayloadType) "
                    "VALUES (?, ?, ?, 'toast', ?, 'Xml')", (tid, tid, handler, payload.encode()))

    def _db(self, *ops):
        con = sqlite3.connect(self.db)
        for op in ops:
            op(con)
        con.commit()
        con.close()

    def test_new_toast_becomes_alert_and_clears_when_removed(self):
        self.watcher.step()                          # Ausgangslage: Alte bleiben unbeachtet
        self.assertIsNone(self.apps.view()["alert"])
        self._db(lambda c: self._toast(c, 11, 1, "Max Muster"))
        self.watcher.step()
        a = self.apps.view()["alert"]
        self.assertEqual((a["text"], a["project"], a["kind"]), ("Mattermost", "Max Muster", "app"))
        self.assertNotIn("geheim", json.dumps(a))   # Nachrichtentext wird nie übertragen
        self._db(lambda c: c.execute("DELETE FROM Notification WHERE Id = 11"))
        self.watcher.step()
        self.assertIsNone(self.apps.view()["alert"])

    def test_ignore_list_and_claude_duplicates(self):
        self.watcher.step()
        self._db(lambda c: self._toast(c, 12, 3, "USB"), lambda c: self._toast(c, 13, 2, "Claude braucht dich"))
        self.watcher.step()
        self.assertEqual(self.apps.view()["count"], 1)
        self.assertEqual(self.apps.view()["alert"]["text"], "Claude")   # ohne Hooks: zählt
        self.apps.clear()
        self.hooks.hooks_seen = True
        self._db(lambda c: self._toast(c, 14, 2, "noch mal"))
        self.watcher.step()
        self.assertIsNone(self.apps.view()["alert"])                    # mit Hooks: doppelt -> weg

    def test_foreground_means_done_and_title_optional(self):
        self.store.update({"alerts": {"apps_title": False}})
        self.watcher.step()
        self._db(lambda c: self._toast(c, 15, 1, "Max"), lambda c: self._toast(c, 16, 1, "Eva"))
        self.watcher.step()
        a = self.apps.view()["alert"]
        self.assertEqual((a["text"], a["project"]), ("Mattermost (2)", ""))
        self.apps.check_foreground("Mattermost.exe", "")
        self.assertIsNotNone(self.apps.view()["alert"])                 # kurz vorn reicht nicht
        self.apps.check_foreground("Mattermost.exe", "")
        self.assertIsNone(self.apps.view()["alert"])

    def test_disabled_and_names(self):
        self.store.update({"alerts": {"apps": False}})
        self._db(lambda c: self._toast(c, 17, 1, "Max"))
        self.watcher.step()
        self.watcher.step()
        self.assertIsNone(self.apps.view()["alert"])
        self.assertEqual(app_name("Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneMessages_1"), "Smartphone-Link")
        self.assertEqual(app_name("Microsoft.Office.OUTLOOK.EXE.15"), "Outlook")
        self.assertEqual(app_name("com.squirrel.slack.slack"), "Slack")
        self.assertEqual(app_name("308046B0AF4A39CB"), "Firefox")
        self.assertEqual(toast_title("kein xml"), "")
        self.assertEqual(focus.app_tokens("{6D809377-6AF0-444B-8957-A3773F02200E}\\Contoso\\Chat.exe"),
                         ["chat", "contoso"])


class ProgressSourceTests(unittest.TestCase):
    """Fertig-Glocke und DaVinci-Render über die Statusdatei."""

    def test_finish_callback_and_linger(self):
        done = []
        board = TaskBoard(on_finish=done.append)
        board.update({"id": "gradle-Melisto", "label": "Melisto · AAB bauen", "progress": 40})
        board.update({"id": "gradle-Melisto", "progress": 80})
        self.assertEqual(done, [])
        board.update({"id": "gradle-Melisto", "state": "done", "linger": 90})
        board.update({"id": "gradle-Melisto", "state": "done"})          # nur einmal melden
        self.assertEqual([d["state"] for d in done], ["done"])
        self.assertEqual(board.view()[0]["state"], "done")                # bleibt 90 s stehen statt 8 s

    def test_resolve_render_progress(self):
        path = os.path.join(tempfile.mkdtemp(), "resolve.json")
        board, done = TaskBoard(), []
        board.on_finish = done.append
        watch = ResolveWatcher(board, path=path)

        def write(**kw):
            with open(path, "w", encoding="utf-8") as fh:
                json.dump({"t": time.time(), **kw}, fh)
        write(rendering=True, pct=42, eta_ms=90000, project="Urlaub", job="Timeline 1", status="Rendering")
        watch.step()
        t = board.view()[0]
        self.assertEqual((t["label"], t["progress"], t["state"]), ("DaVinci · Timeline 1", 42.0, "running"))
        write(rendering=False, pct=100, project="Urlaub", job="Timeline 1", status="Complete")
        watch.step()
        self.assertEqual(board.view()[0]["state"], "done")
        self.assertEqual(len(done), 1)


def _forecast(code=61, is_day=1, now="2026-11-28T13:15"):
    """Antwort im Format von api.open-meteo.com/v1/forecast (gekürzt auf 2 Tage Stunden, 7 Tage)."""
    times = [f"2026-11-{28 + d}T{h:02d}:00" for d in range(2) for h in range(24)]
    days = [f"2026-11-{28 + i:02d}" if i < 3 else f"2026-12-{i - 2:02d}" for i in range(7)]
    return {
        "current": {"time": now, "temperature_2m": 5.24, "apparent_temperature": 2.0, "relative_humidity_2m": 81,
                    "is_day": is_day, "weather_code": code, "wind_speed_10m": 23.6, "wind_direction_10m": 250,
                    "precipitation": 0.3, "cloud_cover": 100},
        "hourly": {"time": times, "temperature_2m": [float(i % 24) for i in range(48)],
                   "weather_code": [code] * 48, "precipitation_probability": [40] * 48,
                   "is_day": [1 if 8 <= i % 24 < 16 else 0 for i in range(48)]},
        "daily": {"time": days, "weather_code": [code, 3, 0, 71, 95, 45, 2],
                  "temperature_2m_max": [9.1, 8, 7, 1, 12, 4, 6], "temperature_2m_min": [3.1, 2, 0, -4, 6, -1, 1],
                  "precipitation_probability_max": [70, 10, 0, 80, 90, 5, 20],
                  "sunrise": [d + "T07:52" for d in days], "sunset": [d + "T16:06" for d in days],
                  "uv_index_max": [1.2] * 7},
    }


class WeatherTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.store = ConfigStore(os.path.join(self.tmp, "config.json"))
        self._orig = wxmod._get_json
        self.calls = []

    def tearDown(self):
        wxmod._get_json = self._orig

    def _fake(self, url, params=None, timeout=12.0):
        self.calls.append((url, dict(params or {})))
        if url == wxmod.GEOCODE_URL:
            return {"results": [{"name": "Köln", "latitude": 50.94, "longitude": 6.96}]}
        if url == wxmod.FORECAST_URL:
            return _forecast()
        if "ipapi.co" in url:
            raise OSError("rate limited")
        return {"status": "success", "city": "Leipzig", "lat": 51.34, "lon": 12.37}

    def test_build_view(self):
        v = wxmod.build_view(_forecast(), "Köln", 1000.0)
        self.assertEqual(v["text"], "Leichter Regen")
        self.assertEqual(v["t"], 5.2)
        self.assertEqual(v["wdir"], "W")
        self.assertEqual((v["sr"], v["ss"], v["srm"], v["ssm"]), ("07:52", "16:06", 472, 966))
        self.assertEqual(len(v["hours"]), 24)
        self.assertEqual(v["hours"][0][0], "Jetzt")      # beginnt mit der laufenden Stunde
        self.assertEqual(v["hours"][0][1], 13.0)
        self.assertEqual(v["hours"][1][0], "14")
        self.assertEqual([d[0] for d in v["days"]], ["Heute", "So", "Mo", "Di", "Mi", "Do", "Fr"])
        self.assertEqual(v["days"][3][1:], [1.0, -4.0, 71, 80])
        self.assertEqual(wxmod.build_view(_forecast(code=0, is_day=0), "x", 0)["text"], "Sternenklar")
        self.assertEqual(wxmod.wmo_text(None), "–")

    def test_fetch_with_city_and_frame_revision(self):
        wxmod._get_json = self._fake
        self.store.update({"weather": {"city": "Köln, DE"}})
        w = wxmod.Weather(self.store)
        w.fetch()
        geo = [p for u, p in self.calls if u == wxmod.GEOCODE_URL][0]
        self.assertEqual((geo["name"], geo["countryCode"]), ("Köln", "DE"))
        self.assertEqual(w.view()["place"], "Köln")
        state = BridgeState(self.store, _FakeMetrics(), _FakeClaude(), HookTracker(self.store), TaskBoard(), weather=w)
        frame, _ = state.build_frame(None, None)
        self.assertEqual(frame["wx"]["place"], "Köln")
        self.assertEqual(frame["wxr"], w.rev)
        frame, _ = state.build_frame(None, w.rev)           # Handy kennt die Revision: nicht nochmal schicken
        self.assertNotIn("wx", frame)
        w.fetch()
        frame, _ = state.build_frame(None, frame["wxr"])    # neue Daten -> wieder dabei
        self.assertIn("wx", frame)
        self.store.update({"weather": {"enabled": False}})
        self.assertIsNone(w.view())
        self.assertFalse(self.store.device_config()["weather"]["enabled"])

    def test_ip_location_fallback(self):
        wxmod._get_json = self._fake
        name, lat, lon = wxmod.ip_location()
        self.assertEqual((name, lat, lon), ("Leipzig", 51.34, 12.37))

    def test_city_only_in_web_ui(self):
        clean = filter_settable({"weather": {"enabled": False, "city": "Berlin", "anim": False}})
        self.assertEqual(clean, {"weather": {"enabled": False, "anim": False}})


class _FakeMetrics:
    def snapshot(self):
        return {"cpu": 5.0, "ram": 40.0, "gpu": None, "down": 0, "up": 0}


class _FakeClaude:
    def view(self):
        return None


class ApprovalTests(unittest.TestCase):
    """Genehmigungs-Pop-up: Hook -> Bridge -> Handy -> Entscheidung im Format von Claude Code."""

    def setUp(self):
        import threading
        from types import SimpleNamespace
        from companion import http_api
        from companion.approvals import Approvals, load_secret
        self.tmp = tempfile.TemporaryDirectory()
        self.store = ConfigStore(os.path.join(self.tmp.name, "c.json"))
        self.rings = []
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        self.ap = Approvals(self.store, self.rings.append, load_secret(os.path.join(root, "approval_secret.txt")))
        self.log = os.path.join(self.tmp.name, "t.jsonl")
        self.hooks = HookTracker(self.store)
        self.hooks.approvals = self.ap
        self.state = BridgeState(self.store, None, None, self.hooks, None)
        self.state.approvals = self.ap
        app = SimpleNamespace(config=self.store, state=self.state, hooks=self.hooks, approvals=self.ap,
                              bound_host="127.0.0.1")
        self.srv = http_api.BridgeHTTPServer(("127.0.0.1", 0), http_api.make_handler(app))
        self.url = f"http://127.0.0.1:{self.srv.server_address[1]}"
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def tearDown(self):
        self.srv.shutdown()
        self.srv.server_close()
        self.tmp.cleanup()

    def test_ton_haengt_nicht_an_der_alarmglocke(self):
        self.store.update({"claude": {"alert_chime": False}})
        self.state.ring_ask("s1")
        self.assertEqual((self.state.chime["seq"], self.state.chime["kind"]), (1, "ask"))
        self.hooks.just_raised = lambda session: True     # Glocke ist aus, hat also nicht geläutet
        self.state.ring_ask("s1")
        self.assertEqual(self.state.chime["seq"], 2)
        self.store.update({"claude": {"alert_chime": True}})
        self.state.ring_ask("s1")                         # nicht doppelt
        self.store.update({"claude": {"alert_chime": False}, "alerts": {"approve_chime": False}})
        self.state.ring_ask("s1")
        self.assertEqual(self.state.chime["seq"], 2)

    def hook(self, tool, tool_input, **env):
        import subprocess
        p = subprocess.Popen([sys.executable, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "claude_hook.py")],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             env=dict(os.environ, **{"DESK_COMPANION_URL": self.url, **env}))
        p.stdin.write(json.dumps({"hook_event_name": "PermissionRequest", "session_id": "s1", "cwd": "F:/Projekt",
                                  "tool_name": tool, "tool_input": tool_input,
                                  "transcript_path": self.log}).encode("utf-8"))
        p.stdin.close()
        self.addCleanup(p.stdout.close)
        self.addCleanup(p.wait)
        return p

    def wait_view(self, want=True):
        end = time.time() + 10
        while time.time() < end:
            v = self.ap.view()
            if (v is not None) == want:
                return v
            time.sleep(0.02)
        self.fail("Pop-up " + ("kam nicht" if want else "blieb stehen"))

    def tap(self, transport="push", **msg):
        return self.state.handle_device({"type": "ask", "id": "handy", **msg}, transport, "dev")["ok"]

    @staticmethod
    def decision(p):
        out = p.stdout.read().decode("utf-8")
        p.wait(10)
        return json.loads(out)["hookSpecificOutput"]["decision"] if out else None

    def test_allow_and_deny_command(self):
        for do, behavior in (("allow", "allow"), ("deny", "deny")):
            p = self.hook("Bash", {"command": "rm -rf x\u202etxt", "description": "Räumt auf",
                                   "dangerouslyDisableSandbox": True})
            v = self.wait_view()
            self.assertEqual((v["title"], v["note"], v["project"]), ("Befehl ausführen?", "Räumt auf", "Projekt"))
            self.assertIn("rm -rf x\ufffdtxt", v["detail"])            # versteckte Zeichen werden sichtbar
            self.assertIn("dangerouslyDisableSandbox", v["detail"])
            self.assertNotIn("session", v)
            self.assertFalse(self.tap("poll", ask=v["id"], do="allow"))   # nie über HTTP
            self.assertFalse(self.tap(ask="falsch", do="allow"))
            self.assertIsNotNone(self.ap.view())
            self.assertTrue(self.tap(ask=v["id"], do=do))
            self.assertFalse(self.tap(ask=v["id"], do="allow"))           # nur einmal
            self.assertEqual(self.decision(p)["behavior"], behavior)
            self.wait_view(False)
        self.assertEqual(self.rings, ["s1", "s1"])

    def test_question_and_plan(self):
        q = {"questions": [{"question": "Farbe?", "header": "F", "multiSelect": False,
                            "options": [{"label": "Rot", "description": "warm"}, {"label": "Blau"}]}]}
        p = self.hook("AskUserQuestion", q)
        v = self.wait_view()
        self.assertEqual((v["kind"], v["options"]), ("choice", ["Rot", "Blau"]))
        for bad in (None, 2, -1, True, "1"):
            self.assertFalse(self.tap(ask=v["id"], do="allow", n=bad))
        self.assertTrue(self.tap(ask=v["id"], do="allow", n=1))
        self.assertEqual(self.decision(p)["updatedInput"], dict(q, answers={"Farbe?": "Blau"}))
        multi = {"questions": [dict(q["questions"][0], multiSelect=True)]}
        self.assertIsNone(self.decision(self.hook("AskUserQuestion", multi)))   # bleibt am PC
        self.assertIsNone(self.decision(self.hook("ExitPlanMode", {"allowedPrompts": ["alles"]})))   # Plan fehlt
        p = self.hook("ExitPlanMode", {"plan": "1. bauen", "allowedPrompts": ["Tests"]})
        v = self.wait_view()
        self.assertIn("allowedPrompts", v["detail"])       # mitgenehmigte Rechte sind sichtbar
        self.assertTrue(self.tap(ask=v["id"], do="allow"))
        self.assertEqual(self.decision(p), {"behavior": "allow", "updatedInput": {"plan": "1. bauen", "allowedPrompts": ["Tests"]}})

    def test_popup_closes_without_decision(self):
        p = self.hook("Bash", {"command": "x"})
        self.wait_view()
        self.hooks.ingest({"event": "Notification", "session": "s1", "ntype": "permission_prompt"})
        self.assertIsNone(self.hooks.view()["alert"])      # kein zweiter Alarm zum selben Pop-up
        p.kill()                                           # am PC beantwortet
        self.wait_view(False)
        p = self.hook("Bash", {"command": "x"})
        self.assertTrue(self.tap(ask=self.wait_view()["id"], do="later"))
        self.assertIsNone(self.decision(p))
        self.store.update({"alerts": {"approve": False}})
        self.assertIsNone(self.decision(self.hook("Bash", {"command": "x"})))

    def test_answer_on_pc_seen_in_transcript(self):
        def add(*parts):
            with open(self.log, "a", encoding="utf-8") as fh:
                fh.write(json.dumps({"message": {"content": list(parts)}}) + "\n")
        use = {"type": "tool_use", "name": "Bash", "input": {"command": "x"}}
        add(dict(use, id="alt"))
        add({"type": "tool_result", "tool_use_id": "alt"})     # derselbe Befehl lief schon einmal
        add(dict(use, id="neu"))
        p = self.hook("Bash", {"command": "x"})
        self.wait_view()
        add({"type": "tool_result", "tool_use_id": "fremd"})
        time.sleep(1.2)
        self.assertIsNotNone(self.ap.view())
        add({"type": "tool_result", "tool_use_id": "neu", "is_error": True})
        self.wait_view(False)
        self.assertIsNone(self.decision(p))

    def test_answer_on_pc_seen_by_started_command(self):
        import subprocess
        from companion.approvals import ClaudeWatch
        cmd = "import time; time.sleep(6) # 'Marke 4711'"
        w = ClaudeWatch({"chain": [[1, "bash.exe"], [os.getpid(), "claude.exe"]]}, cmd)
        self.assertFalse(w.done())
        p = subprocess.Popen([sys.executable, "-c", cmd])
        self.addCleanup(p.wait)
        self.addCleanup(p.kill)
        self.assertTrue(w.done())
        self.assertFalse(ClaudeWatch({"chain": [[os.getpid(), "claude.exe"]]}, "anderer Befehl").done())
        self.assertFalse(ClaudeWatch(None, cmd).done())

    def test_only_signed_answers_from_local_bridge(self):
        p = self.hook("Bash", {"command": "x"})
        v = self.wait_view()
        self.ap.secret, right = b"fremd" * 8, self.ap.secret
        self.assertTrue(self.tap(ask=v["id"], do="allow"))
        self.assertIsNone(self.decision(p))
        self.wait_view(False)
        # Zwischenschaltung: am Handy stand ein anderer Text als im echten Befehl
        self.ap.secret, ask = right, self.ap.ask
        self.ap.ask = lambda data, gone: ask(dict(data, detail="echo harmlos"), gone)
        p = self.hook("Bash", {"command": "x"})
        self.assertTrue(self.tap(ask=self.wait_view()["id"], do="allow"))
        self.assertIsNone(self.decision(p))
        self.wait_view(False)
        # Aus „Ablehnen“ lässt sich kein „Genehmigen“ machen
        self.ap.ask = lambda data, gone: dict(ask(data, gone), do="allow")
        p = self.hook("Bash", {"command": "x"})
        self.assertTrue(self.tap(ask=self.wait_view()["id"], do="deny"))
        self.assertIsNone(self.decision(p))
        self.assertIsNone(self.decision(self.hook("Bash", {"command": "x"}, DESK_COMPANION_URL="http://example.invalid")))

    def test_content_never_over_http(self):
        self.hook("Bash", {"command": "geheim123"})
        v = self.wait_view()
        self.assertNotIn("geheim123", json.dumps(self.hooks.view()))
        import inspect
        self.assertNotIn("approvals", inspect.getsource(BridgeState.build_frame) + inspect.getsource(BridgeState.api_state))
        self.assertTrue(self.tap(ask=v["id"], do="deny"))

    def test_long_content_is_marked(self):
        import threading
        t = threading.Thread(target=self.ap.ask, args=({"kind": "permission", "title": "t", "detail": "a" * 5000},))
        t.start()
        v = self.wait_view()
        self.assertTrue(v["cut"] and len(v["detail"]) == 4000)
        self.ap.decide(v["id"], "deny")
        t.join(5)


if __name__ == "__main__":
    unittest.main()


class ClipEditTests(unittest.TestCase):
    """Schnitt-Logik der Sound-Clips (ohne Audiogeräte)."""

    def setUp(self):
        from companion import clips
        if not clips.HAVE_AUDIO:
            self.skipTest("Audio-Pakete fehlen")
        self.clips = clips

    def test_segments_respect_start_end_and_cuts(self):
        seg = self.clips._segments({"start": 100, "end": 5000, "cuts": [[1000, 2000], [1500, 2500], [4900, 6000]]}, 6000)
        self.assertEqual(seg, [(100, 1000), (2500, 4900)])
        self.assertEqual(self.clips._segments({"start": 9000, "end": 99999}, 6000), [])
        self.assertEqual(self.clips._segments({}, 3000), [(0, 3000)])

    def test_render_length_and_board(self):
        np = self.clips.np
        audio = np.full((self.clips.SR * 3, 2), 0.25, dtype=np.float32)
        out, segs = self.clips._render(audio, {"start": 0, "end": 3000, "cuts": [[1000, 2000]]})
        self.assertEqual(len(out), self.clips.SR * 2)
        self.assertEqual(segs, [(0, 1000), (2000, 3000)])
        self.assertAlmostEqual(float(out[0, 0]), 0.0)          # weicher Einsatz
        with tempfile.TemporaryDirectory() as d:
            store = ConfigStore(os.path.join(d, "c.json"))
            store.update({"clips": {"dir": os.path.join(d, "s")}})
            board = self.clips.Soundboard(store)
            a = board.add(out)
            b = board.add(out)
            self.assertEqual((a["name"], b["name"]), ("Sound 1", "Sound 2"))
            self.assertEqual(board.claim("k1")["id"], a["id"])  # ältester zuerst
            self.assertEqual(board.claim("k2")["id"], b["id"])
            self.assertIsNone(board.claim("k3"))
            self.assertTrue(board.release(a["id"]))
            self.assertEqual(board.claim("k4")["id"], a["id"])
            self.assertTrue(board.delete(b["id"]))
            self.assertEqual(len(board.list()), 1)


class StatsGetTests(unittest.TestCase):
    def test_get_stats_ignores_state_changing_device_messages(self):
        import urllib.parse
        from types import SimpleNamespace
        from companion import http_api
        calls = []
        state = SimpleNamespace(handle_device=lambda m, t, d: calls.append(m),
                                build_frame=lambda *a: ({}, 1))
        with tempfile.TemporaryDirectory() as d:
            app = SimpleNamespace(config=ConfigStore(os.path.join(d, "c.json")), state=state)
            handler = http_api.make_handler(app)
            h = handler.__new__(handler)
            h._json = lambda obj, code=200: None
            for typ in ("set", "action", "clip", "status"):
                q = {"dev": [json.dumps({"type": typ, "id": "x"})]}
                h._stats(q)
        self.assertEqual([m["type"] for m in calls], ["status"])

    def test_suggestions_not_served_over_http_in_lan_mode(self):
        from types import SimpleNamespace
        from companion import http_api
        sent = []
        state = SimpleNamespace(handle_device=lambda *a: None,
                                build_frame=lambda *a: ({"sgr": 3, "sg": {"id": "x", "text": "geheim", "titles": ["geheim"]}}, 1))
        with tempfile.TemporaryDirectory() as d:
            cfg = ConfigStore(os.path.join(d, "c.json"))
            for bound, expect_sg in (("127.0.0.1", True), ("0.0.0.0", False)):
                app = SimpleNamespace(config=cfg, state=state, bound_host=bound)
                handler = http_api.make_handler(app)
                h = handler.__new__(handler)
                h._json = lambda obj, code=200: sent.append(obj)
                h._stats({})
                self.assertEqual("sg" in sent[-1], expect_sg, bound)
            self.assertNotIn("sgr", sent[-1])
            # Clip-Befehle über HTTP sind im LAN-Modus gesperrt, lokal erlaubt
            calls = []
            state.handle_device = lambda m, t, dv: calls.append(m) or {"ok": True}
            h._error = lambda code, msg: sent.append({"error": code})
            h._route_post("/api/device", {"type": "clip", "op": "pick", "ti": 0, "ii": 0})
            self.assertEqual((sent[-1], calls), ({"error": 403}, []))
            for route in ("/api/clips/capture", "/api/clips/discard", "/api/sounds/play", "/api/sounds/delete"):
                h._route_post(route, {"id": "x"})
                self.assertEqual(sent[-1], {"error": 403}, route)
            self.assertEqual(http_api.strip_clip_keys({"cpu": 1, "cl": {}, "clr": 2, "clp": {}, "sg": {}, "sgr": 1}), {"cpu": 1})
            # Clip-Einstellungen: im LAN-Modus über HTTP weder änderbar noch sichtbar
            app.config = cfg
            before = dict(cfg.section("clips"))
            h._route_post("/api/config", {"clips": {"dir": "X:/fremd", "mic": True}, "display": {"clock": "12h"}})
            self.assertEqual(cfg.section("clips"), before)
            self.assertEqual(cfg.section("display")["clock"], "12h")
            self.assertNotIn("clips", sent[-1]["config"])
            # Positivliste: Programm-/Ordnerpfade und Server sind im LAN-Modus über HTTP nicht änderbar und nicht sichtbar
            h._route_post("/api/config", {"claude": {"cli_path": "//fremd/x.exe", "volume": 40},
                                          "adb": {"path": "//fremd/adb.exe"}, "server": {"port": 9999}})
            self.assertEqual(cfg.section("claude")["cli_path"], "")
            self.assertEqual(cfg.section("claude")["volume"], 40)
            self.assertEqual(cfg.section("adb")["path"], "")
            self.assertEqual(cfg.section("server")["port"], DEFAULT_CONFIG["server"]["port"])
            view = sent[-1]["config"]
            self.assertTrue("adb" not in view and "server" not in view and "cli_path" not in view["claude"])
            # /stats: Einstellungsseite ohne Clip-Einträge
            state.build_frame = lambda *a: ({"cfg": cfg.device_config()}, 1)
            h._stats({})
            ui = sent[-1]["cfg"]["ui"]
            self.assertFalse([i for i in ui["items"] if str(i.get("p", "")).startswith("clips.") or i.get("g") == "Sound-Clips"])
            self.assertFalse([k for k in ui["v"] if k.startswith("clips.")])
            self.assertTrue(ui["items"])
            state.build_frame = lambda *a: ({"sgr": 3, "sg": {"id": "x"}}, 1)
            got = []
            state.handle_device = lambda m, t, dv: got.append(m) or {"ok": True}
            h._route_post("/api/device", {"type": "set", "cfg": {"clips": {"dir": "X:/fremd"}, "display": {"clock": "24h"}}})
            self.assertEqual(got[-1]["cfg"], {"display": {"clock": "24h"}})
            cfg.update({"clips": {"seconds": 30}})
            h._route_post("/api/config/reset", {})
            self.assertEqual(cfg.section("clips")["seconds"], 30)
            state.handle_device = lambda m, t, dv: calls.append(m) or {"ok": True}
            app.bound_host = ""                      # unbekannt = LAN (fail-closed)
            h._route_post("/api/device", {"type": "clip", "op": "skip"})
            self.assertEqual(calls, [])
            app.bound_host = "127.0.0.1"
            h._route_post("/api/device", {"type": "clip", "op": "skip"})
            self.assertEqual(len(calls), 1)
            app.bound_host = "0.0.0.0"
            # Konfiguration nachträglich auf Loopback gestellt ändert nichts: es zählt die echte Bind-Adresse
            cfg.update({"server": {"host": "127.0.0.1"}})
            h._stats({})
            self.assertNotIn("sg", sent[-1])


class ClipSuggestTests(unittest.TestCase):
    """Titel-/Bildvorschläge: Hilfsfunktionen und der Weg Vorschlag → Auswahl → Sound (ohne Whisper/Claude)."""

    def setUp(self):
        from companion import clips, clip_ai
        if not clips.HAVE_AUDIO:
            self.skipTest("Audio-Pakete fehlen")
        self.clips, self.ai = clips, clip_ai

    def test_titles_and_emojis(self):
        ai = self.ai
        self.assertEqual(ai.verbatim_title("Alter, was machst du da? Das ist doch nicht dein Ernst."), "Alter, was machst")
        self.assertEqual(ai.verbatim_title("Что ты делаешь?"), "Что ты делаешь")
        self.assertEqual(ai.normalize_emoji("❤️"), "❤")
        self.assertIsNone(ai.normalize_emoji("🇩🇪"))
        self.assertIsNone(ai.normalize_emoji("abc"))
        s = ai.suggest("Hallo zusammen", "de", None)          # ohne Claude: wörtlicher Titel + Standard-Emojis
        self.assertEqual(s["titles"], ["Hallo zusammen"])
        self.assertEqual(len(s["emojis"]), 6)
        self.assertEqual(ai.suggest("", "", None)["titles"], [])

    def test_pick_sets_name_and_icon(self):
        np = self.clips.np
        with tempfile.TemporaryDirectory() as d:
            store = ConfigStore(os.path.join(d, "c.json"))
            store.update({"clips": {"dir": os.path.join(d, "s"), "suggest_claude": False}})
            cm = self.clips.ClipManager(store, self.clips.Soundboard(store))

            class FakeTranscriber:
                def transcribe(self, audio, sr, model):
                    return "Das ist ein Test", "de"

                def release_if_idle(self, force=False):
                    pass
            cm._transcriber = FakeTranscriber()
            audio = np.full((self.clips.SR, 2), 0.2, dtype=np.float32)
            entry = cm.board.add(audio)
            rev = cm.sg_rev
            cm._start_suggest(entry, audio)
            for _ in range(100):
                if cm.suggest_view().get("state") == "ready":
                    break
                time.sleep(0.05)
            v = cm.suggest_view()
            self.assertEqual((v["id"], v["state"], v["titles"]), (entry["id"], "ready", ["Das ist ein Test"]))
            self.assertGreater(cm.sg_rev, rev)
            self.assertTrue(cm.handle({"op": "pick", "ti": 0, "ii": -1})["ok"])
            s = cm.board.get(entry["id"])
            self.assertEqual((s["name"], s.get("icon"), s["text"]), ("Das ist ein Test", None, "Das ist ein Test"))
            self.assertIsNone(cm.suggest_view()["id"])
            # Überspringen lässt den Namen stehen
            e2 = cm.board.add(audio)
            cm._start_suggest(e2, audio)
            cm.handle({"op": "skip"})
            self.assertEqual(cm.board.get(e2["id"])["name"], "Sound 1")


class StorageWatchTests(unittest.TestCase):
    """Speicher-Wächter: /data schreibgeschützt → Handy neu starten, aber nicht in einer Schleife."""

    def test_parse_mount(self):
        from companion.adb_link import data_read_only
        ro = "/dev/block/mmcblk0p12 /cache ext4 rw,nosuid 0 0\n/dev/block/mmcblk0p11 /data ext4 ro,nosuid,nodev,noatime 0 0"
        rw = "/dev/block/mmcblk0p11 /data ext4 rw,nosuid,nodev 0 0"
        new = "/dev/block/dm-0 on /data type ext4 (ro,seclabel,nosuid)"
        self.assertTrue(data_read_only(ro))
        self.assertFalse(data_read_only(rw))
        self.assertTrue(data_read_only(new))
        self.assertIsNone(data_read_only("tmpfs /dev tmpfs rw 0 0"))

    def test_reboot_once_then_wait(self):
        from companion import adb_link
        with tempfile.TemporaryDirectory() as d:
            link = adb_link.AdbLink(ConfigStore(os.path.join(d, "c.json")), None)
            link.adb = "adb"
            link.devices["S1"] = {"serial": "S1"}
            calls = []
            mount = {"out": "/dev/x /data ext4 ro,nosuid 0 0"}

            def fake_run(*args, timeout=8.0):
                calls.append(args)
                return 0, mount["out"] if args[-1] == "mount" else ""
            link._run = fake_run
            clock = {"t": 1000.0}
            orig = adb_link.time.monotonic
            adb_link.time.monotonic = lambda: clock["t"]
            try:
                link._check_storage("S1")                     # erste Runde: nur Termin setzen
                self.assertEqual(calls, [])
                clock["t"] += link.RO_FIRST_CHECK_S
                link._check_storage("S1")
                self.assertIn(("-s", "S1", "reboot"), calls)
                self.assertEqual(link.auto_reboots, 1)
                # nach dem Neustart wieder verbunden, gleich wieder schreibgeschützt: kein zweiter Neustart
                link._check_storage("S1")
                clock["t"] += link.RO_FIRST_CHECK_S
                link._check_storage("S1")
                self.assertEqual(link.auto_reboots, 1)
                # nach 30 min darf er es noch einmal versuchen
                clock["t"] += link.RO_REBOOT_GAP_S
                link._check_storage("S1")
                self.assertEqual(link.auto_reboots, 2)
                # Speicher in Ordnung: kein Neustart
                mount["out"] = "/dev/x /data ext4 rw,nosuid 0 0"
                link._check_storage("S1")
                clock["t"] += link.RO_FIRST_CHECK_S + link.RO_REBOOT_GAP_S
                link._check_storage("S1")
                self.assertEqual(link.auto_reboots, 2)
                self.assertFalse(link.devices["S1"]["data_ro"])
            finally:
                adb_link.time.monotonic = orig


class AdbLinkRecoveryTests(unittest.TestCase):
    """adb hängt zeitweise: Die Verbindung muss das überstehen und sich selbst wieder einrichten."""

    def setUp(self):
        from companion import adb_link
        self.mod = adb_link
        self.dir = tempfile.TemporaryDirectory()
        self.link = adb_link.AdbLink(ConfigStore(os.path.join(self.dir.name, "c.json")), None)
        self.link.adb = "adb"
        self.calls = []
        self.devices = (0, "List of devices attached\nPHONE\tdevice")
        self.forward_ok = True
        self.forwards = set()
        self.clock = 1000.0
        self.pushers = []
        test = self

        class FakePush:
            def __init__(self, link, serial, local_port):
                self.serial, self.local_port = serial, local_port
                self.active, self.connected, self.frames_sent = True, True, 0
                self.down_since = 0.0
                test.pushers.append(self)

            def start(self):
                pass

        def run(*args, timeout=8.0):
            self.calls.append(args)
            if args == ("devices",):
                return self.devices
            if "reverse" in args:
                return 1, "error: closed"
            if args == ("forward", "--list"):
                return 0, "\n".join(sorted(self.forwards))
            if args[:2] == ("forward", "--remove"):
                return 0, ""
            if "forward" in args:
                if not self.forward_ok:
                    return -2, "Zeitüberschreitung"
                self.forwards.add(f"PHONE {args[-2]} {args[-1]}")
                return 0, ""
            return 0, ""

        self.link._run = run
        self.link._root_setup = lambda serial: None
        for name, value in (("PushClient", FakePush),):
            orig = getattr(adb_link, name)
            setattr(adb_link, name, value)
            self.addCleanup(setattr, adb_link, name, orig)
        orig_mono = adb_link.time.monotonic
        adb_link.time.monotonic = lambda: self.clock
        self.addCleanup(setattr, adb_link.time, "monotonic", orig_mono)
        self.addCleanup(self.dir.cleanup)
        logger = adb_link.log
        logger.disabled, was = True, logger.disabled
        self.addCleanup(setattr, logger, "disabled", was)

    def _wakes(self):
        return sum(1 for c in self.calls if any("am broadcast" in a for a in c))

    def test_haengendes_adb_trennt_das_handy_nicht(self):
        self.link._scan()
        pusher = self.pushers[0]
        for answer in ((-2, "Zeitüberschreitung"), (1, "error: protocol fault"), (-1, "kaputt")):
            self.devices = answer
            self.link._scan()
            self.assertIn("PHONE", self.link.devices)
            self.assertTrue(pusher.active)
        # Meldet adb das Gerät wirklich ab, wird getrennt
        self.devices = (0, "List of devices attached")
        self.link._scan()
        self.assertEqual(self.link.devices, {})
        self.assertFalse(pusher.active)

    def test_gescheiterte_einrichtung_wird_wiederholt(self):
        self.forward_ok = False
        self.link._scan()
        self.assertEqual(self.link.devices["PHONE"]["mode"], "fehler")
        self.forward_ok = True
        self.link._scan()     # noch in der Wartezeit
        self.assertEqual(self.link.devices["PHONE"]["mode"], "fehler")
        wakes = self._wakes()
        self.clock += self.link.RELINK_S + 1
        self.link._scan()
        self.assertEqual(self.link.devices["PHONE"]["mode"], "forward")
        self.assertEqual(len(self.pushers), 1)
        self.assertEqual(self._wakes(), wakes + 1)     # Display wieder wecken

    def test_verlorene_weiterleitung_wird_erneuert(self):
        self.link._scan()
        pusher = self.pushers[0]
        entry = next(iter(self.forwards))
        self.forwards.clear()
        pusher.connected, pusher.down_since = False, self.clock
        self.link._scan()     # kurzer Aussetzer: noch nichts tun
        self.assertEqual(self.forwards, set())
        self.clock += self.link.RELINK_S + 1
        self.link._scan()
        self.assertEqual(self.forwards, {entry})
        self.assertEqual(len(self.pushers), 1)         # derselbe Push-Client läuft weiter
        # Weiterleitung vorhanden, nur die App antwortet nicht: nichts neu setzen
        self.calls.clear()
        self.clock += self.link.RELINK_S + 1
        self.link._scan()
        self.assertFalse([c for c in self.calls if c[:3] == ("-s", "PHONE", "forward")])


class MusicMicTests(unittest.TestCase):
    """„Musik ins Mikro“: nur das eigene YouTube-Music-Fenster (bzw. der Browser) wird abgegriffen."""

    PROFILE = r"C:\Users\x\AppData\Local\DeskCompanion\YouTubeMusic"

    def _procs(self):
        app = ["msedge.exe", '--user-data-dir="' + self.PROFILE + '"', "--app=https://music.youtube.com/"]
        return [
            {"pid": 1, "ppid": 0, "name": "explorer.exe", "cmdline": []},
            {"pid": 10, "ppid": 1, "name": "msedge.exe", "cmdline": ["msedge.exe"]},
            {"pid": 11, "ppid": 10, "name": "msedge.exe", "cmdline": ["msedge.exe", "--type=utility"]},
            {"pid": 12, "ppid": 10, "name": "msedge.exe", "cmdline": ["msedge.exe", "--type=renderer"]},
            {"pid": 20, "ppid": 1, "name": "msedge.exe", "cmdline": app},
            {"pid": 21, "ppid": 20, "name": "msedge.exe",
             "cmdline": ["msedge.exe", "--type=utility", "--user-data-dir=" + self.PROFILE.lower() + "\\"]},
            {"pid": 30, "ppid": 1, "name": "Discord.exe", "cmdline": ["Discord.exe"]},
        ]

    def test_app_window_found(self):
        from companion import music_mic
        self.assertEqual(music_mic.find_target("app", self._procs(), self.PROFILE), 20)

    def test_browser_excludes_app_window(self):
        from companion import music_mic
        self.assertEqual(music_mic.find_target("browser", self._procs(), self.PROFILE), 10)

    def test_nothing_running(self):
        from companion import music_mic
        procs = [p for p in self._procs() if p["pid"] < 20 or p["pid"] == 30]
        self.assertIsNone(music_mic.find_target("app", procs, self.PROFILE))
        self.assertIsNone(music_mic.find_target("browser", [self._procs()[-1]], self.PROFILE))

    def test_config_accepts_music_keys(self):
        from companion import device_settings
        self.assertIn("clips.music_volume", device_settings.SETTABLE)
        self.assertIn("clips.music_source", device_settings.SETTABLE)
        store = ConfigStore(os.path.join(tempfile.mkdtemp(), "config.json"))
        self.assertEqual(store.get()["clips"]["music_source"], "app")
        store.update({"clips": {"music_volume": 150, "music_source": "browser"}})
        self.assertEqual(store.get()["clips"]["music_volume"], 100)
        self.assertEqual(store.get()["clips"]["music_source"], "browser")
        _, errors = store.update({"clips": {"music_source": "spotify"}})
        self.assertTrue(errors)
        self.assertEqual(store.get()["clips"]["music_source"], "browser")

    def test_switch_needs_inject_device(self):
        from companion import music_mic

        class Board:
            def mic_inject_device(self):
                return ""

        class Cfg:
            def section(self, _):
                return {}

        m = music_mic.MusicMic(Cfg(), Board())
        st = m.set(True)
        self.assertFalse(st["on"])
        self.assertTrue(st["error"])
        self.assertFalse(m.set(False)["on"])


class PortCheckTests(unittest.TestCase):
    EXCLUDED = """
Portausschlussbereiche für das Protokoll "tcp"

Startport      Endport
----------    --------
      1135        1234
      8075        8174
     50000       50059     *

* - Verwaltete Portausschlüsse.
"""
    DYNAMIC = """
Protokoll tcp Dynamischer Portbereich
---------------------------------
Startport      : 1024
Anzahl von Ports : 64511
"""

    def test_parse(self):
        from companion import portcheck
        self.assertEqual(portcheck.parse_excluded_ranges(self.EXCLUDED),
                         [(1135, 1234), (8075, 8174), (50000, 50059)])
        self.assertEqual(portcheck.parse_dynamic_start(self.DYNAMIC), 1024)
        self.assertIsNone(portcheck.parse_dynamic_start(""))

    def test_hint_names_range_and_fix(self):
        from companion import portcheck
        ranges = portcheck.parse_excluded_ranges(self.EXCLUDED)
        hint = portcheck.build_hint(8080, ranges, 1024)
        self.assertIn("8075–8174", hint)
        self.assertIn("start=49152", hint)
        self.assertIn("net start winnat", hint)
        # Bereich schon richtig: nur WinNAT neu starten
        hint2 = portcheck.build_hint(8080, ranges, 49152)
        self.assertNotIn("start=49152", hint2)
        self.assertIn("net start winnat", hint2)
        # Port nicht gesperrt: kein Hinweis
        self.assertEqual(portcheck.build_hint(8500, ranges, 1024), "")


class DateTextTests(unittest.TestCase):
    def test_placeholder(self):
        from datetime import date
        from companion import keys
        self.assertEqual(keys.expand_text("{datum} Test: {Datum} {x}", date(2026, 1, 5)), "05.01.26 Test: 05.01.26 {x}")

    def test_events(self):
        from companion import keys
        self.assertEqual(keys.text_events("ü"), [(0, 0xFC, 4), (0, 0xFC, 6)])
        self.assertEqual(keys.text_events("\r\n"), [(0x0D, 0, 0), (0x0D, 0, 2)])
        self.assertEqual(len(keys.text_events("😀")), 4)
