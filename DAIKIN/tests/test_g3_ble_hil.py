"""Test the hardware acceptance script's assertions with a fake bench, not RF."""
import asyncio
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    'g3_ble_hil', Path(__file__).resolve().parents[2] / 'tests/device/g3_ble_hil.py')
hil = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hil)


class Bench:
    def __init__(self, rf=True):
        self.enabled = False
        self.starts = self.stops = 0
        self.rf = rf
        self.device = SimpleNamespace(address='fake-device')
        self.ad = SimpleNamespace(service_uuids=[hil.SERVICE], local_name=hil.NAME, rssi=-45)

    def command(self, action):
        return dict(device_id='test-unit', hardware_model='BRY88BBA15G',
                    firmware_version='test-version', ble_lab_supported=True)

    async def get(self):
        return dict(enabled=self.enabled, ready=self.enabled, advertising=self.enabled,
                    lifecycle='running' if self.enabled else 'off', error=0,
                    memory_settled=not self.enabled, starts=self.starts, stops=self.stops,
                    free_heap=25000, largest_block=10000, run_heap=18432, run_block=8192)

    async def enable(self, on):
        if on != self.enabled:
            self.starts += int(on)
            self.stops += int(not on)
        self.enabled = on

    async def discover(self, **kwargs):
        return {'test': (self.device, self.ad)} if self.rf and self.enabled else {}


class Client:
    def __init__(self, device, timeout):
        pass

    async def __aenter__(self):
        return self

    async def __aexit__(self, *args):
        pass

    async def read_gatt_char(self, uuid):
        assert uuid == hil.SAMPLE
        return bytes.fromhex('010f c805 3818 f901 5e')


class HardwareAcceptanceTest(unittest.TestCase):
    def exercise(self, rf, expected_version='test-version'):
        bench = Bench(rf)
        args = SimpleNamespace(ip='192.168.1.2', device_id='test-unit',
                               expected_version=expected_version, cycles=3,
                               stable_seconds=0, scan_seconds=5, ble_address=None)
        report = dict(cycles=[], rf_observed=False)
        with patch.object(hil, 'G3', return_value=bench):
            if expected_version != 'test-version':
                with self.assertRaisesRegex(RuntimeError, 'no change made'):
                    asyncio.run(hil.run(args, report, bench, Client))
                self.assertEqual(bench.starts, 0)
            elif not rf:
                with self.assertRaisesRegex(RuntimeError, 'external scanner'):
                    asyncio.run(hil.run(args, report, bench, Client))
                self.assertFalse(report['rf_observed'])
                self.assertFalse(report['cycles'][0].get('passed', False))
                self.assertTrue(report['restore_requested'])
            else:
                asyncio.run(hil.run(args, report, bench, Client))
                self.assertEqual(len(report['cycles']), 3)
                self.assertTrue(all(c['passed'] for c in report['cycles']))
                self.assertEqual(report['cycles'][0]['gatt_sample']['co2'], 505)
                self.assertTrue(report['restore_requested'])
            self.assertFalse(bench.enabled)

    def test_fake_bench_happy_path(self):
        self.exercise(True)

    def test_status_alone_cannot_pass(self):
        self.exercise(False)

    def test_version_mismatch_cannot_change_device(self):
        self.exercise(True, 'wrong-version')

    def test_invalid_sample(self):
        with self.assertRaisesRegex(RuntimeError, 'Invalid'):
            hil.decode_sample(b'\x01\x0f')
