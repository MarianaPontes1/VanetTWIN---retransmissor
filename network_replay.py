"""Modelo de replay passivo: posições ns-3 + eventos de entrega da aplicação."""
from bisect import bisect_left, bisect_right
import csv
import json
from pathlib import Path

RSU = 100000


class Replay:
    def __init__(self, prefix):
        self.prefix = Path(prefix)
        self.scene = json.loads(Path(f'{prefix}-scene.json').read_text())
        self.duration = self.scene['duration']
        self.windows = {v['id']: (v['start'], v['stop']) for v in self.scene['vehicles']}
        self.tracks = {}
        with Path(f'{prefix}-mobility.csv').open() as stream:
            for row in csv.DictReader(stream):
                self.tracks.setdefault(int(row['node']), []).append(
                    tuple(float(row[k]) for k in ('time', 'x', 'y')))
        self.track_times = {n: [p[0] for p in points] for n, points in self.tracks.items()}
        with Path(f'{prefix}-events.csv').open() as stream:
            self.events = []
            for row in csv.DictReader(stream):
                for k in ('time', 'x', 'y', 'vx', 'vy', 'entry_distance'):
                    row[k] = float(row[k])
                for k in ('node', 'reference_ms', 'sender', 'hop', 'shadow'):
                    row[k] = int(row[k])
                self.events.append(row)
        self.events.sort(key=lambda e: e['time'])
        self.times = [e['time'] for e in self.events]
        self.transmissions = {}
        self.relay_times = []
        self.type_times = {}
        for e in self.events:
            self.type_times.setdefault(e['event'], []).append(e['time'])
            if e['event'] in ('source_tx', 'relay_tx'):
                key = (e['node'], e['reference_ms'], e['hop'])
                if key in self.transmissions:
                    raise ValueError(f'Transmissão duplicada: {key}')
                self.transmissions[key] = e
            if e['event'] == 'relay_tx':
                self.relay_times.append(e['time'])
        for e in self.events:
            if e['event'] in ('rx_direct', 'rx_relay'):
                key = (e['sender'], e['reference_ms'], e['hop'])
                tx = self.transmissions.get(key)
                if tx is None or tx['time'] > e['time']:
                    raise ValueError(f'Recepção sem envio anterior: {key}')
        self.summary = json.loads(Path(f'{prefix}-summary.json').read_text())

    def first_useful_reception(self):
        """Primeira entrega por relay na sombra da via horizontal, quando existir."""
        relayed = [e for e in self.events if e['event'] == 'rx_relay']
        return next((e for e in relayed if e['shadow'] and abs(e['y']) <= 4), relayed[0] if relayed else None)

    def active(self, node, time):
        start, stop = self.windows[node]
        return start <= time < stop and time < self.duration

    def position(self, node, time):
        if node == RSU:
            return self.scene['rsu']['x'], self.scene['rsu']['y']
        track = self.tracks[node]
        i = max(0, bisect_right(self.track_times[node], time) - 1)
        t0, x0, y0 = track[i]
        if i + 1 == len(track) or time <= t0:
            return x0, y0
        t1, x1, y1 = track[i+1]
        alpha = (time-t0)/(t1-t0)
        return x0 + alpha*(x1-x0), y0 + alpha*(y1-y0)

    def recent(self, time, trail=.35, reference=0):
        start, end = bisect_left(self.times, time-trail), bisect_right(self.times, time)
        return [e for e in self.events[start:end]
                if not reference or e['reference_ms'] == reference]

    def links(self, time, trail=.35, reference=0, direct=True, relay=True):
        result = []
        for e in self.recent(time, trail, reference):
            if (e['event'] == 'rx_direct' and direct) or (e['event'] == 'rx_relay' and relay):
                tx = self.transmissions[(e['sender'], e['reference_ms'], e['hop'])]
                result.append((tx, e))
        return result

    def count(self, kind, time):
        return bisect_right(self.type_times.get(kind, []), time)

    def next_relay(self, time):
        i = bisect_right(self.relay_times, time + 1e-6)
        return self.relay_times[i] if i < len(self.relay_times) else None

    def in_shadow(self, x, y):
        b = self.scene['building']
        if not b['enabled']:
            return False
        rx, ry = self.position(RSU, 0)
        lo, hi = 0., 1.
        for p, q, mn, mx in [(rx, x, b['xmin'], b['xmax']), (ry, y, b['ymin'], b['ymax'])]:
            d = q-p
            if abs(d) < 1e-12:
                if not mn <= p <= mx:
                    return False
            else:
                a, c = sorted(((mn-p)/d, (mx-p)/d))
                lo, hi = max(lo, a), min(hi, c)
                if lo > hi:
                    return False
        return True


def resolve_prefix(folder, mode=None):
    folder = Path(folder).resolve()
    if mode:
        return folder / mode
    for name in ('predio-com-relay', 'denm'):
        if (folder / f'{name}-scene.json').exists():
            return folder / name
    raise FileNotFoundError('Sem trace visual. Gere uma execução com run.py --visual-trace.')
