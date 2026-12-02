#!/usr/bin/env python3
"""Verifica invariantes reais nos CSVs de uma execução --compare de 120 s."""
import csv
import argparse
import json
import math
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('results', type=Path)
parser.add_argument('--require-stationary', action='store_true',
                    help='Exigir relays de velocidade zero em atualizações distintas pelo mesmo carro')
args = parser.parse_args()
folder = args.results
summary = json.loads((folder / 'comparison.json').read_text())
base, blocked, relay = [summary[k] for k in ('sem-predio', 'predio-sem-relay', 'predio-com-relay')]
assert base['shadow_opportunities'] == blocked['shadow_opportunities'] == relay['shadow_opportunities'] > 0
assert base['shadow_received'] > blocked['shadow_received'], 'Prédio não reduziu recepção'
assert relay['shadow_received'] > blocked['shadow_received'], 'Retransmissão não recuperou recepção'
assert base['relay_tx'] == blocked['relay_tx'] == 0
assert relay['relay_tx'] > 0 and relay['relay_tx'] <= relay['candidates']

manifest = json.loads((folder / 'run.json').read_text())
activity_arg = next(a for a in manifest['commands'][-1] if a.startswith('--activityFile='))
activity = Path(activity_arg.split('=', 1)[1]).read_text()
windows = {}
for time, node, state in re.findall(r'at ([\d.]+) "\$g\((\d+)\) (start|stop)', activity):
    windows.setdefault(int(node), {})[state] = float(time)
rows = list(csv.DictReader((folder / 'predio-com-relay-events.csv').open()))
sent = set()
source = set()
received = set()
candidates = set()
relay_senders = set()
suppressed = set()
for row in rows:
    event, node, ref = row['event'], int(row['node']), int(row['reference_ms'])
    key = (node, ref)
    time = float(row['time'])
    if event == 'source_tx':
        assert ref not in source
        source.add(ref)
        continue
    assert ref in source, 'Evento sem DENM originada'
    if event == 'cancel_departure':
        continue  # cancelamento exatamente no limite de saída
    assert windows[node]['start'] <= time < windows[node]['stop'], 'Veículo inativo'
    assert -1e-6 <= time - ref/1000 <= .900001, 'Mensagem expirada'
    if event == 'rx_direct':
        assert row['hop'] == '0' and row['sender'] == '100000'
        received.add(key)
    if event == 'rx_relay':
        assert row['hop'] == '1'
        assert (int(row['sender']), ref) in sent, 'Recepção sem retransmissor'
    if event == 'candidate':
        assert key in received, 'Candidato sem recepção direta'
        candidates.add(key)
    if event == 'suppressed':
        assert key in candidates and key not in sent
        suppressed.add(key)
    if event in ('candidate', 'relay_tx'):
        assert row['shadow'] == '0', 'Seleção depois de entrar na sombra'
        assert abs(float(row['y'])) <= 4
        vx, vy = float(row['vx']), float(row['vy'])
        if math.hypot(vx, vy) < .5:
            # Independent geometric oracle: project building corners onto the
            # vehicle's horizontal line from the RSU at (78, -42).
            x, y = float(row['x']), float(row['y'])
            edges = [78 + (cx - 78) * (y + 42) / (cy + 42)
                     for cx in (65, 90) for cy in (-28, -7)]
            distance = min(abs(x - min(edges)), abs(x - max(edges)))
            assert distance <= float(row['entry_distance']) + 1e-5
            assert float(row['entry_distance']) <= distance + .25001
        else:
            assert abs(vx) >= .5
            assert abs(vy) <= .25 * abs(vx)
            assert float(row['entry_distance']) <= math.hypot(vx, vy) * manifest['arguments']['horizon'] + 1e-5
        assert 0 < float(row['entry_distance']) <= manifest['arguments']['near'] + 1e-5
    if event == 'relay_tx':
        assert key not in suppressed, 'Tentativa transmitiu depois de ser suprimida'
        assert key in received and key in candidates
        assert key not in sent, 'Retransmissão duplicada pelo mesmo veículo'
        assert row['hop'] == '1' and int(row['sender']) == node
        sent.add(key)
        relay_senders.add(node)
assert len(sent) == relay['relay_tx']
assert len(candidates) == relay['candidates']
assert len(suppressed) == relay['suppressed']
assert len(relay_senders) < len(windows), 'Todos os veículos retransmitiram'
stationary = [r for r in rows if r['event'] == 'relay_tx'
              and float(r['vx']) == 0 and float(r['vy']) == 0]
if args.require_stationary:
    references = {}
    for row in stationary:
        references.setdefault(row['node'], set()).add(row['reference_ms'])
    assert any(len(refs) >= 2 for refs in references.values()), 'Nenhum carro parado retransmitiu atualizações distintas'
for name, expected in summary.items():
    delivery = list(csv.DictReader((folder / f'{name}-delivery.csv').open()))
    keys = [(r['reference_ms'], r['node']) for r in delivery]
    assert len(keys) == len(set(keys)), 'Denominador com duplicatas'
    shadow = [r for r in delivery if r['shadow'] == '1']
    assert len(shadow) == expected['shadow_opportunities']
    assert sum(int(r['received']) for r in shadow) == expected['shadow_received']
    for row in delivery:
        assert int(row['received']) == (row['direct'] == '1' or row['relay'] == '1')
        if row['received'] == '1':
            assert 0 <= float(row['first_delay_s']) <= .9

# Mesmo desenho no SUMO e no modelo de obstrução ns-3.
scenario = Path(__file__).resolve().parents[1] / 'sumo/cruzamento'
xml = ET.parse(scenario / 'predio-rsu.add.xml').getroot()
poly, poi = xml.find('poly'), xml.find('poi')
assert poly.attrib['shape'] == '65,-28 90,-28 90,-7 65,-7 65,-28'
assert (poi.attrib['x'], poi.attrib['y']) == ('78', '-42')
assert ET.parse(scenario / 'cruzamento.net.xml').find('location').attrib['netOffset'] == '0.00,0.00'
print(f'OK: comparação causal, atividade, frescor, direção, supressão de duplicatas e métricas; '
      f'{len(sent)} retransmissões por {len(relay_senders)}/{len(windows)} veículos.')
print(f'Retransmissões com velocidade exatamente zero: {len(stationary)}.')
