import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from relay import UnlockRelay


class RelayNotificationTests(unittest.TestCase):
    def setUp(self):
        self.relay = UnlockRelay()

    def tearDown(self):
        self.relay.database.close()

    def add(self, sequence, method, result, boot=1, source="0123456789abcdef"):
        payload = f"{source} {sequence} {boot} {sequence * 2} {1704067200 + sequence} {method} {result}"
        self.assertEqual(self.relay.telemetry("/v1/device/event", payload, 0), (204, ""))

    def alerts(self, cursor):
        status, body = self.relay.telemetry(f"/v1/app/alerts/{cursor}", "", 0)
        self.assertEqual(status, 200)
        return json.loads(body)

    def latest(self):
        status, body = self.relay.telemetry("/v1/app/alerts/latest", "", 0)
        self.assertEqual(status, 200)
        return int(body)

    def test_empty(self):
        self.assertEqual(self.latest(), 0)
        self.assertEqual(self.alerts(0), [])

    def test_filter_and_first_cursor(self):
        for sequence, method in enumerate((0, 1, 2, 3, 4, 7), 1):
            self.add(sequence, method, 1)
        self.add(7, 6, 2)
        self.add(8, 6, 3)
        self.add(9, 8, 2)
        included = self.latest()
        self.assertEqual(included, 9)
        self.add(10, 5, 1)
        self.add(11, 2, 0)
        self.add(12, 8, 1)
        self.add(13, 9, 1)
        self.assertEqual(self.latest(), included)
        events = self.alerts(0)
        self.assertEqual([event["method"] for event in events], [0, 1, 2, 3, 4, 7, 6, 6, 8])
        self.assertEqual(self.alerts(7)[0]["id"], 8)
        self.assertEqual(self.alerts(9), [])

    def test_pagination_and_deduplication(self):
        for sequence in range(1, 41):
            self.add(sequence, 2, 1)
        self.add(1, 2, 1)
        self.assertEqual(self.relay.database.execute("SELECT COUNT(*) FROM events").fetchone()[0], 40)
        first = self.alerts(0)
        self.assertEqual(len(first), 32)
        self.assertEqual([event["seq"] for event in first], list(range(1, 33)))
        second = self.alerts(first[-1]["id"])
        self.assertEqual([event["seq"] for event in second], list(range(33, 41)))
        self.assertEqual(self.alerts(second[-1]["id"]), [])

    def test_same_sequence_from_another_source_is_distinct(self):
        self.add(1, 2, 1)
        self.add(1, 2, 1, source="fedcba9876543210")
        events = self.alerts(0)
        self.assertEqual(len(events), 2)
        self.assertNotEqual(events[0]["source"], events[1]["source"])

    def test_invalid_event_is_rejected(self):
        status, body = self.relay.telemetry(
            "/v1/device/event", "0123456789abcdef 0 1 2 3 2 1", 0)
        self.assertEqual((status, body), (400, "invalid"))
        self.assertEqual(self.latest(), 0)


if __name__ == "__main__":
    unittest.main()
