#!/usr/bin/env python3
"""Explicit-device hardware BLE acceptance: no flash, no pairing, no GATT writes.

Run on a machine on the G3 LAN with a working Bluetooth adapter. This program
never claims physical success from the device status alone. It tests the
project's experimental service, not Mi Home cloud binding.
"""
import argparse
import asyncio
import base64
import ipaddress
import json
import os
import pathlib
import time
import urllib.request
import uuid

import msgpack

SERVICE = 'ce9d3001-782a-4599-b86e-7c178cf35502'
SAMPLE = 'ce9d3002-782a-4599-b86e-7c178cf35502'
NAME = 'G3 Sensor Lab'
FIELDS = ('enabled', 'ready', 'advertising', 'error', 'lifecycle',
          'free_heap', 'largest_block', 'min_heap', 'starts', 'stops',
          'start_heap', 'run_heap', 'run_block', 'admission_reason',
          'memory_settled', 'heap_before_start', 'heap_after_start',
          'heap_before_stop', 'heap_after_stop', 'host_stack_free')


class G3:
    def __init__(self, ip, password):
        addr = ipaddress.ip_address(ip)
        if not isinstance(addr, ipaddress.IPv4Address) or not addr.is_private:
            raise ValueError('Use an explicit private IPv4 address for the test unit.')
        self.url = 'http://' + str(addr) + '/api/v1/command'
        self.headers = {'Content-Type': 'application/msgpack'}
        if password:
            self.headers['Authorization'] = 'Basic ' + base64.b64encode(
                ('admin:' + password).encode()).decode()
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def command(self, action, params=None):
        # Never expose the general command interface from this test.
        if action not in ('capabilities.get', 'status.get', 'ble_lab.get', 'ble_lab.set'):
            raise ValueError('Unexpected acceptance-test action')
        payload = {'action': action, 'params': params or {}, 'request_id': uuid.uuid4().hex}
        req = urllib.request.Request(self.url, data=msgpack.packb(payload, use_bin_type=True),
                                     headers=self.headers)
        with self.opener.open(req, timeout=12) as response:
            reply = msgpack.unpackb(response.read(), raw=False)
        if reply.get('code') not in ('ok', 'accepted'):
            raise RuntimeError(f'{action}: {reply.get("code")}')
        return reply['data']

    async def get(self):
        return await asyncio.to_thread(self.command, 'ble_lab.get')

    async def enable(self, on):
        return await asyncio.to_thread(self.command, 'ble_lab.set', {'enabled': on})


def slim(status):
    return {key: status[key] for key in FIELDS if key in status}


async def wait_state(g3, predicate, seconds=60):
    end = time.monotonic() + seconds
    last = None
    while time.monotonic() < end:
        last = await g3.get()
        if last.get('error') or last.get('lifecycle') == 'failed':
            raise RuntimeError(f'BLE lifecycle failure: {slim(last)}')
        if predicate(last):
            return last
        await asyncio.sleep(1)
    raise RuntimeError(f'BLE state timeout: {slim(last or {})}')


def is_off(status):
    return (not status.get('enabled') and status.get('lifecycle') == 'off' and
            status.get('memory_settled') is True and not status.get('advertising'))


def is_advertising(status):
    return (status.get('enabled') is True and status.get('ready') is True and
            status.get('advertising') is True and status.get('lifecycle') == 'running')


async def scan(scanner, timeout, address=None):
    discovered = await scanner.discover(timeout=timeout, return_adv=True)
    # Match primary service UUID, not just a possibly cached friendly name.
    matches = [(device, adv) for device, adv in discovered.values()
               if SERVICE in [s.lower() for s in adv.service_uuids]
               and (address is None or device.address.lower() == address.lower())]
    if len(matches) > 1:
        raise RuntimeError('More than one matching G3 broadcaster; isolate the test unit or specify its BLE address.')
    return matches[0] if matches else None


def decode_sample(raw):
    if len(raw) != 9 or raw[0] != 1 or raw[1] & 0xf0:
        raise RuntimeError('Invalid experimental GATT sample')
    valid = raw[1]
    return {'valid_mask': valid,
            'temperature': int.from_bytes(raw[2:4], 'little', signed=True) / 100 if valid & 1 else None,
            'humidity': int.from_bytes(raw[4:6], 'little') / 100 if valid & 2 else None,
            'co2': int.from_bytes(raw[6:8], 'little') if valid & 4 else None,
            'battery': raw[8] if valid & 8 else None}


async def run(args, report, scanner, ble_client):
    g3 = G3(args.ip, os.environ.get('G3_HIL_PASSWORD', ''))
    caps = await asyncio.to_thread(g3.command, 'capabilities.get')
    if (caps.get('device_id', '').lower() != args.device_id.lower() or
            caps.get('hardware_model', '').upper() != 'BRY88BBA15G' or
            caps.get('firmware_version') != args.expected_version or
            caps.get('ble_lab_supported') is not True):
        raise RuntimeError('Selected device/model/firmware does not match the explicit expectation; no change made.')
    report['firmware_version'] = caps['firmware_version']
    original = await g3.get()
    report['original'] = slim(original)
    if original.get('mi_home_pairing'):
        raise RuntimeError('Authorized SDK mode is not the experimental GATT lab; no change made.')
    try:
        for i in range(args.cycles):
            row = {'cycle': i + 1}
            report['cycles'].append(row)
            await g3.enable(False)
            off = await wait_state(g3, is_off)
            row['off'] = slim(off)
            if await scan(scanner, args.scan_seconds, args.ble_address):
                raise RuntimeError('Matching broadcaster while selected G3 is off; cannot attribute RF evidence.')
            await g3.enable(True)
            active = await wait_state(g3, is_advertising)
            row['first_advertising'] = slim(active)
            if active['starts'] != off['starts'] + 1 or active['stops'] != off['stops']:
                raise RuntimeError('BLE restarted during initial admission')
            hit = await scan(scanner, args.scan_seconds, args.ble_address)
            if not hit:
                raise RuntimeError('Firmware says advertising, but external scanner received no matching service UUID')
            device, adv = hit
            report['rf_observed'] = True
            row['rssi'] = adv.rssi
            if adv.local_name != NAME:
                raise RuntimeError('Missing or mismatched scan-response name; active scan required')
            async with ble_client(device, timeout=15) as client:
                row['gatt_sample'] = decode_sample(bytes(await client.read_gatt_char(SAMPLE)))
            # Verify advertising again after a real external GATT disconnect.
            await wait_state(g3, is_advertising, 15)
            if not await scan(scanner, args.scan_seconds, device.address):
                raise RuntimeError('No independent RF evidence after disconnect')
            start = time.monotonic()
            while time.monotonic() - start < args.stable_seconds:
                state = await g3.get()
                if (not is_advertising(state) or state.get('error') or
                        state['starts'] != active['starts'] or state['stops'] != active['stops'] or
                        state['free_heap'] < state['run_heap'] or
                        state['largest_block'] < state['run_block']):
                    raise RuntimeError(f'BLE not stable: {slim(state)}')
                row.setdefault('samples', []).append(slim(state))
                status = await asyncio.to_thread(g3.command, 'status.get')
                if status.get('device_id', '').lower() != args.device_id.lower():
                    raise RuntimeError('Local HTTP status unavailable or wrong device')
                await asyncio.sleep(2)
            await g3.enable(False)
            row['final_off'] = slim(await wait_state(g3, is_off))
            if await scan(scanner, args.scan_seconds, device.address):
                raise RuntimeError('RF advertising persists after disable')
            row['passed'] = True
    finally:
        # Restore initial requested state. No OTA/flash or permanent config change.
        try:
            await g3.enable(bool(original.get('enabled')))
            report['restore_requested'] = True
        except Exception as restore_error:
            report['restore_error'] = str(restore_error)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ip', required=True)
    parser.add_argument('--device-id', required=True)
    parser.add_argument('--expected-version', required=True)
    parser.add_argument('--ble-address')
    parser.add_argument('--cycles', type=int, default=3)
    parser.add_argument('--stable-seconds', type=int, default=60)
    parser.add_argument('--scan-seconds', type=int, default=8)
    parser.add_argument('--output', type=pathlib.Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.cycles <= 20 or not 30 <= args.stable_seconds <= 600 or not 5 <= args.scan_seconds <= 30:
        parser.error('Use 1–20 cycles, 30–600 s stability, 5–30 s scan intervals')
    report = {'passed': False, 'mode': 'hardware-required', 'rf_observed': False, 'cycles': []}
    try:
        from bleak import BleakClient, BleakScanner
        asyncio.run(run(args, report, BleakScanner, BleakClient))
        report['passed'] = True
    except Exception as error:
        report['error'] = str(error)
    finally:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({'passed': report['passed'], 'completed_cycles': sum(bool(c.get('passed')) for c in report['cycles']),
                      'error': report.get('error')}))
    raise SystemExit(0 if report['passed'] else 1)


if __name__ == '__main__':
    main()
