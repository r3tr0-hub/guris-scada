"""Offline scenario tests against the native server. Never use a production DB."""
from contextlib import closing
import http.client
import json
from pathlib import Path
import secrets
import selectors
import shutil
import sqlite3
import subprocess
import tempfile
import time
import unittest

HOST = Path(__file__).resolve().parents[1] / "scada-test-host"
API = "/api/cdek"
SYNC_LOG = API + "/sync-log"
STARTS = dict(a1=0, a2=100000, a3=100000, a4=0, a5=999900000)


class CdekWorkflow(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="cdek-offline-")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.home = self.root / "local" / "cdek"
        self.pin = f"{secrets.randbelow(10**6):06d}"
        self.proc = None
        self.addCleanup(self.stop)
        self.start()

    def start(self):
        self.cookie = ""
        self.proc = subprocess.Popen(
            [str(HOST), "--offline"], cwd=self.root, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )
        with selectors.DefaultSelector() as selector:
            selector.register(self.proc.stdout, selectors.EVENT_READ)
            self.assertTrue(selector.select(10), "No READY from offline backend")
        line = self.proc.stdout.readline().split()
        self.assertEqual(line[:1], ["READY"], line)
        self.port, self.token = int(line[1]), line[2]
        return self.wait()["data"]

    def stop(self, crash=False):
        if not self.proc:
            return
        proc, self.proc = self.proc, None
        if proc.poll() is None:
            if crash:
                proc.kill()
            else:
                proc.terminate()
        try:
            _, err = proc.communicate(timeout=8)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.communicate()
            raise
        if not crash:
            self.assertEqual(proc.returncode, 0, err)

    def call(self, endpoint=API, payload=None, status=200, token=True):
        headers = {"Content-Type": "application/json"}
        if token:
            headers["X-SCADA-Token"] = self.token
        if self.cookie:
            headers["Cookie"] = self.cookie
        body = payload if payload is None or isinstance(payload, bytes) else json.dumps(
            payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=8)
        try:
            conn.request("GET" if body is None else "POST", endpoint, body, headers)
            reply = conn.getresponse()
            raw = reply.read()
            self.assertEqual(reply.status, status, (endpoint, raw[:400]))
            if reply.getheader("Set-Cookie"):
                self.cookie = reply.getheader("Set-Cookie").split(";")[0]
            return json.loads(raw)
        finally:
            conn.close()

    def wait(self, revision=None):
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            state = self.call()
            if state["data"] and not state["busy"]:
                if revision is None or revision == state["rev"]:
                    self.assertIsNotNone(state["data"].get("ledger"), state["data"])
                    return state
            time.sleep(0.02)
        self.fail(f"CDEK worker did not publish revision {revision}: {state}")

    def command(self, action, success=True, **args):
        rev = self.wait()["rev"]
        self.call(payload=dict(action=action, rev=rev, **args), status=202)
        data = self.wait(rev + 1)["data"]
        self.assertIs(data["ok"], success, (action, data["message"]))
        if not success:
            self.assertTrue(data["message"])
        return data

    @staticmethod
    def profile(state):
        return dict(state["profiles"][1], ip="192.0.2.1", job="TEST_CODE128",
                    maker="Предприятие, адрес", title="Тест А2", sku="001234",
                    lot="Тест 5", date="22.12.2026", inspector="Проверка",
                    packer="Упаковка", shift="2А", printer="TE200 TEST")

    def initialize(self):
        self.call("/api/auth/setup", {"password": self.pin})
        return self.command("setup", **STARTS)

    def legacy_job(self, fmt=2, first=100000, status="ok"):
        """Seed one old KP4 job while the disposable host is offline.

        The AUTO commissioning API cannot issue production jobs. Recreate
        their pre-upgrade state including both high-water guards. The original
        check_pool and advance_counter triggers stay enabled throughout.
        """
        self.assertIn(status, ("ok", "writing"))
        self.stop()
        with closing(sqlite3.connect(self.home / "ledger.sqlite3")) as db, db:
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("ATTACH DATABASE ? AS guard", (str(self.home / "guard.sqlite3"),))
            db.execute("BEGIN IMMEDIATE")
            self.assertEqual(db.execute("SELECT initialized,review FROM meta").fetchone(), (1, 0))
            db.execute("""
                INSERT INTO jobs(id,line,format,operator_id,operator_name,first,last,
                                 opened,status,attempt,exported,sha256)
                SELECT high+1,4,?,id,name,?,?,'2026-12-24T11:00:00Z',?,1,?,?
                FROM guard.job_seq CROSS JOIN operators WHERE id=1
            """, (fmt, first, first + 99999, status, "2026-12-24T11:00:03Z" if status == "ok" else "",
                  "a" * 64 if status == "ok" else ""))
            db.execute("UPDATE meta SET revision=revision+1")
            db.execute("UPDATE guard.job_seq SET high=(SELECT max(id) FROM main.jobs)")
            db.execute("""UPDATE guard.floors SET revision=(SELECT revision FROM main.meta),
                          floor=(SELECT next FROM main.formats WHERE format=slot)""")
        restored = self.start()["ledger"]
        self.assertFalse(restored["review"])
        self.assertEqual(restored["next"][fmt - 1], first + 100000)
        self.assertEqual(restored["active"]["first"], first)
        self.call("/api/auth/login", {"password": self.pin})
        return restored["active"]

    def test_passive_sync_export_without_setup_or_workflow_changes(self):
        self.call("/api/auth/setup", {"password": self.pin})
        before = self.wait()
        self.assertIs(before["data"]["syncLog"], True)
        self.assertFalse(before["data"]["ledger"]["initialized"])
        report = dict(kind="cdek-sync", schemaVersion=1, format=2, source="USB",
                      samples=[{"cut": i, "value": "000100050", "note": "КП4"} for i in range(4000)])
        content = json.dumps(report, ensure_ascii=False, separators=(",", ":")).encode()
        self.assertGreater(len(content), 131072)
        result = self.call(SYNC_LOG, report)
        self.assertTrue(result["message"])
        path = Path(result["path"])
        self.assertTrue(path.is_absolute())
        self.assertEqual(path.parent, self.home)
        self.assertRegex(path.name, r"^Sync_[0-9]+_[a-f0-9]+\.json$")
        self.assertEqual(path.read_bytes(), content)
        self.assertEqual(self.wait(), before)

        self.command("setup", **STARTS)
        self.legacy_job()
        active = self.wait()
        again = Path(self.call(SYNC_LOG, report)["path"])
        self.assertNotEqual(path, again)
        self.assertEqual(path.read_bytes(), again.read_bytes())
        self.assertEqual(set(self.home.glob("Sync_*")), {path, again})
        self.assertEqual(self.wait(), active)

    def test_sync_export_requires_engineer_and_valid_document(self):
        report = dict(kind="cdek-sync", schemaVersion=1, format=2)
        self.call(SYNC_LOG, report, status=403)
        self.call("/api/auth/setup", {"password": self.pin})
        self.call(SYNC_LOG, report, status=403, token=False)
        for bad in ({}, [], dict(report, kind="other"), dict(report, schemaVersion=True),
                    dict(report, format="2"), dict(report, format=0), dict(report, format=6),
                    dict(report, file="a"), dict(report, Path="../../a"), dict(report, filename="a"),
                    b'{"kind":"cdek-sync","schemaVersion":1,"format":2,"format":3}',
                    b'{"kind":"cdek-sync","schemaVersion":1,"format":2,"s":"\xff"}',
                    b'{"kind":'):
            self.call(SYNC_LOG, bad, status=422)
        self.call(SYNC_LOG, b'{}\x00', status=400)
        self.call("/api/auth/operator", {})
        self.call(SYNC_LOG, report, status=403)
        self.assertFalse(list(self.home.glob("Sync_*")))

    def test_auth_revision_and_format_settings(self):
        self.call(token=False, status=403)
        self.call(payload={"action": "pause", "rev": 0}, token=False, status=403)
        self.call(payload={}, status=400)
        self.call(payload={"action": "open"}, status=409)
        self.command("setup", False, **STARTS)
        state = self.initialize()
        self.assertTrue(state["ledger"]["initialized"])
        self.assertEqual([x["qty"] for x in state["profiles"]], [220, 250, 500, 500, 2000])
        self.assertEqual([x["lag"] for x in state["profiles"]], [0]*5)
        self.command("setup", False, **STARTS)
        self.command("review", False, **STARTS)
        profile = self.profile(state)
        self.command("save", **profile)
        self.call("/api/auth/operator", {})
        for forbidden in ("backup", "operator", "import"):
            self.command(forbidden, False)
        for changes in ({"ip": "192.0.2.55"}, {"job": "other"}, {"lag": -1},
                        {"lag": 21}, {"lag": 2.5}, {"qty": 0}, {"qty": 100001}):
            data = self.command("save", False, **dict(profile, **changes))
            self.assertEqual(data["profiles"][1], profile)
        for lag in (20, 0, 7):
            profile.update(lag=lag, qty=327)
            data = self.command("save", **profile)
            self.assertEqual(data["profiles"][1], profile)
            self.assertEqual(data["profiles"][2], state["profiles"][2])
        self.stop()
        self.assertEqual(self.start()["profiles"][1], profile)

    def test_legacy_reservation_replay_history_and_lookup(self):
        self.initialize()
        self.command("operator", id=1, name="Смена А", active=1)
        self.call("/api/auth/operator", {})
        rev = self.wait()["rev"]
        create = dict(action="open", rev=rev, format=2, first="000100000", operatorId=1)
        self.call(payload=create, status=202)
        self.call(payload=create, status=409)
        rejected = self.wait(rev+1)["data"]
        self.assertFalse(rejected["ok"])
        self.assertIsNone(rejected["ledger"]["active"])
        self.assertEqual(rejected["ledger"]["next"][1], 100000)
        self.call(payload=create, status=409)
        job = self.legacy_job()
        ledger = self.wait()["data"]["ledger"]
        self.assertEqual((job["line"], job["first"], job["last"]), (4, 100000, 199999))
        self.assertEqual(ledger["next"], [0, 200000, 100000, 0, 999900000])
        self.command("open", False, format=3, first=100000, operatorId=1)
        after = self.command("close", id=job["id"])["ledger"]
        self.assertIsNone(after["active"])
        self.assertTrue(after["history"][0]["closed"])
        self.assertEqual(after["next"], ledger["next"])
        self.command("close", False, id=job["id"])
        self.command("open", False, format=2, first=100000, operatorId=1)
        self.command("operator", id=1, name="Смена Б", active=1)
        another = self.legacy_job(3)
        self.assertEqual(another["first"], 100000)
        for code in ("[P12]16000100000", "[P12]16000199999"):
            hits = self.command("find", search=code, offset=0)["ledger"]["history"]
            self.assertEqual([(h["id"], h["operator"]) for h in hits], [(job["id"], "Смена А")])
        self.command("find", False, search="[P12]99000100000", offset=0)
        hits = self.command("find", search="000100000", offset=0)["ledger"]["history"]
        self.assertEqual([h["format"] for h in hits], [3, 2])
        self.command("close", id=another["id"])
        blocked = self.command("open", False, format=2, first=200000, operatorId=1)
        self.assertIsNone(blocked["ledger"]["active"])
        self.assertEqual(blocked["ledger"]["next"][1], 200000)

    def test_auto_only_blocks_production_actions_even_with_valid_legacy_job(self):
        state = self.initialize()
        for name in ("image", "label"):
            self.call(API + "/" + name, status=404)
        self.command("save", **self.profile(state))
        job = self.legacy_job()
        self.assertEqual(job["status"], "ok")
        before = self.wait()["data"]
        args = dict(format=2, id=job["id"], confirmed=1, serial="[P12]16000100000",
                    end="000100249", actual=250, box=1, letter="E",
                    volume="00000000-0000-0000-0000-000000000001",
                    prior="empty", attempt=job["attempt"])
        for action in ("open", "drives", "export", "upload", "select", "arm", "manual",
                       "reprint", "label", "sample", "status", "preview"):
            with self.subTest(action=action):
                rejected = self.command(action, False, **args)
                # Rejection must occur in the scenario, not by failing a call
                # to a missing Windows worker in the Linux test environment.
                self.assertNotIn("Windows", rejected["message"])
                for key in ("ledger", "test", "boxes", "profiles", "video", "bmp", "labelbmp"):
                    self.assertEqual(rejected[key], before[key], key)
                self.assertFalse(rejected["armed"])
        self.assertFalse((self.home / "label.bin").exists())
        self.call(API + "/label", status=404)
        self.command("teststatus", False, format=2, testId=0, ip="192.0.2.1")
        self.assertEqual(self.wait()["data"]["ledger"], before["ledger"])
        self.command("pause")
        self.command("close", id=job["id"])
        self.assertEqual(self.wait()["data"]["ledger"]["next"][1], 200000)

    def test_interrupted_legacy_export_survives_reboot_without_retry(self):
        self.initialize()
        failed = self.legacy_job(status="writing")
        self.assertEqual((failed["attempt"], failed["status"]), (1, "failed"))
        self.assertTrue(failed["error"])
        self.stop(crash=True)
        restart = self.start()
        self.assertFalse(restart["armed"])
        self.assertEqual(restart["ledger"]["active"], failed)
        self.call("/api/auth/login", {"password": self.pin})
        args = dict(format=2, id=failed["id"], letter="E",
                    volume="00000000-0000-0000-0000-000000000001", prior="empty")
        for attempt in (0, 1):
            rejected = self.command("export", False, attempt=attempt, **args)
            self.assertEqual(rejected["ledger"]["active"], failed)
            self.assertEqual(rejected["ledger"]["next"][1], 200000)
            self.assertEqual(len(rejected["ledger"]["history"]), 1)
        self.command("close", id=failed["id"])
        closed = self.command("export", False, attempt=1, **args)
        self.assertIsNone(closed["ledger"]["active"])
        self.assertFalse(closed["armed"])
        self.assertFalse(closed["boxes"])
        self.assertEqual(closed["ledger"]["next"][1], 200000)

    def test_teststatus_cannot_select_an_uploaded_trial(self):
        # Use the exact state from which testselect would be allowed. Even
        # with confirmation flags a status request may only attempt a read.
        self.call("/api/auth/setup", {"password": self.pin})
        self.assertFalse(self.command("queues", False)["queues"])
        self.stop()
        with closing(sqlite3.connect(self.home / "ledger.sqlite3")) as db, db:
            db.execute("""
                INSERT INTO wf_trials(format,ip,opened,state,start_serial)
                VALUES(2,'192.0.2.1','2026-12-24T11:00:00Z','uploaded',12345)
            """)
        before = self.start()
        self.call("/api/auth/login", {"password": self.pin})
        trial = before["test"]
        self.assertEqual(trial["state"], "uploaded")
        self.assertEqual(trial["selectedAt"], "")
        args = dict(testId=trial["id"], ip=trial["ip"], format=trial["format"],
                    confirmed=1, verified=1, job=trial["job"])
        result = self.command("teststatus", False, **args)
        self.assertIn("Windows", result["message"])
        self.assertIsNone(result["video"])
        self.assertEqual(result["test"], trial)
        self.assertEqual(result["ledger"], before["ledger"])
        self.assertEqual(result["boxes"], [])
        self.assertFalse(result["armed"])
        self.stop()
        self.assertEqual(self.start()["test"], trial)

    def test_te200_rejection_and_failed_preflight_leave_no_print_intent(self):
        # A standalone test label must be possible before production setup.
        # On the offline Linux host the worker cannot perform its preflight.
        initial = self.wait()["data"]
        self.assertFalse(initial["ledger"]["initialized"])
        self.assertEqual(initial["te"]["history"], [])
        args = dict(format=2, testId=0, lag=7, printer="TSC TE200 (test)")
        payload = self.home / "label.bin"
        for action in ("tepreview", "techeck", "teprint", "teauto"):
            self.command(action, False, confirmed=1, verified=1, **args)
        self.call("/api/auth/setup", {"password": self.pin})
        self.command("teprint", False, **args)
        self.command("teprint", False, confirmed=1, **dict(args, lag=21))
        self.command("teprint", False, confirmed=1, **dict(args, testId=321))
        self.command("teauto", False, confirmed=1, verified=1, **args)
        self.assertFalse(payload.exists())
        for action in ("techeck", "teprint"):
            result = self.command(action, False, confirmed=1, **args)
            self.assertIn("Windows", result["message"])
            self.assertEqual(result["te"]["history"], [])
            self.assertFalse(result["armed"])
            self.assertEqual(result["test"], initial["test"])
            self.assertEqual(result["ledger"], initial["ledger"])
            self.assertEqual(result["boxes"], [])
        self.stop()
        self.assertEqual(self.start()["te"]["history"], [])

    def test_legacy_import_keeps_line_history_and_requires_counter_review(self):
        # A standalone v3 snapshot may be older than the companion control file.
        snapshot = self.home / "import.sqlite3"
        with closing(sqlite3.connect(snapshot)) as db:
            db.executescript("""
                PRAGMA user_version=3;
                CREATE TABLE meta(singleton,station,revision,initialized,review);
                INSERT INTO meta VALUES(1,'fixture',9,1,1);
                CREATE TABLE formats(format,next);
                INSERT INTO formats VALUES(1,0),(2,200000),(3,0),(4,0),(5,0);
                CREATE TABLE operators(id,name,active);
                INSERT INTO operators VALUES(1,'Новый оператор',1),(2,'Скрытый',0);
                CREATE TABLE checks(id,checked_at,kind,start_numbers);
                CREATE TABLE jobs(id,line,format,operator_id,operator_name,first,last,
                    opened,closed,status,attempt,error,exported,sha256);
                INSERT INTO jobs VALUES
                    (8,3,2,2,'Ранее',0,99999,'2026-01-03','2026-01-04','ok',1,'',
                        '2026-01-03',lower(hex(zeroblob(32)))),
                    (9,4,2,1,'Смена',100000,199999,'2026-01-04',NULL,'writing',1,'','','');
            """)
        before = snapshot.read_bytes()
        control = {"Station": "fixture", "Revision": 10, "Next": [0, 300000, 0, 0, 0]}
        (self.home / "control.json").write_text(json.dumps(control), encoding="utf-8")
        self.call("/api/auth/setup", {"password": self.pin})
        self.command("setup", False, **STARTS)
        legacy = self.command("import")["ledger"]
        self.assertTrue(legacy["review"])
        self.assertIsNone(legacy["active"])
        self.assertEqual(legacy["next"], control["Next"])
        self.assertEqual(snapshot.read_bytes(), before)
        self.stop()
        self.assertTrue(self.start()["ledger"]["review"])
        self.command("open", False, format=2, first=300000, operatorId=1)
        self.call("/api/auth/login", {"password": self.pin})
        self.command("review", False, a1=0, a2=200000, a3=0, a4=0, a5=0)
        ledger = self.command("review", a1=0, a2=300000, a3=0, a4=0, a5=0)["ledger"]
        self.assertEqual(ledger["history"][0]["status"], "failed")
        self.assertTrue(ledger["history"][0]["closed"])
        self.assertFalse(ledger["operators"][1]["active"])
        self.command("import", False)
        self.assertEqual(self.legacy_job(first=300000)["id"], 10)
        hit = self.command("find", search="[P12]16000000000", offset=0)["ledger"]["history"]
        self.assertEqual([(h["line"], h["operator"]) for h in hit], [(3, "Ранее")])

    def test_backup_restore_review_and_last_pool(self):
        self.initialize()
        issued = self.legacy_job()
        backup = self.command("backup")["ledger"]
        self.assertFalse(backup["review"])
        path = self.root / backup["lastBackup"]
        self.assertEqual(path.parent, self.home)
        with closing(sqlite3.connect(path.as_uri()+"?mode=ro", uri=True)) as db:
            self.assertEqual(db.execute("PRAGMA quick_check").fetchone(), ("ok",))
            self.assertEqual(db.execute("SELECT review FROM meta").fetchone(), (1,))
        self.command("close", id=issued["id"])
        newer = self.legacy_job(first=200000)
        self.stop()
        shutil.copyfile(path, self.home / "ledger.sqlite3")
        recovered = self.start()["ledger"]
        self.assertTrue(recovered["review"])
        self.assertIsNone(recovered["active"])
        self.assertEqual(recovered["next"][1], 300000)
        self.command("open", False, format=2, first=300000, operatorId=1)
        self.call("/api/auth/login", {"password": self.pin})
        self.command("review", False, **dict(STARTS, a2=200000))
        reviewed = self.command("review", **dict(STARTS, a2=300000))["ledger"]
        self.assertFalse(reviewed["review"])
        self.assertTrue(reviewed["history"][0]["closed"])
        last = self.legacy_job(5, 999900000)
        self.assertGreater(last["id"], newer["id"])
        self.assertEqual(last["last"], 999999999)
        self.command("close", id=last["id"])
        blocked = self.command("open", False, format=5, first=1000000000, operatorId=1)
        self.assertEqual(blocked["ledger"]["next"][4], 1000000000)


if __name__ == "__main__":
    unittest.main()
