#!/usr/bin/env python3
"""Valida replay/exportação contra eventos ns-3 e a execução sem amostragem."""
import argparse
from pathlib import Path
import sys
import xml.etree.ElementTree as ET
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from network_replay import Replay,RSU,resolve_prefix
from visualizar import draw_network
from replay_svg import SvgCanvas

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('results',type=Path)
parser.add_argument('--baseline',type=Path)
args=parser.parse_args()
r=Replay(resolve_prefix(args.results))
assert r.relay_times, 'Execução precisa conter retransmissões'
assert r.count('relay_tx',r.duration)==r.summary['relay_tx']
assert r.count('source_tx',r.duration)==r.summary['source_tx']
for node,(start,stop) in r.windows.items():
    assert not r.active(node, start-.001)
    assert r.active(node,start)
    assert not r.active(node,stop)
    track=r.tracks[node]
    for i in range(len(track)-1):
        t,x,y=track[i]; t1,x1,y1=track[i+1]
        px,py=r.position(node,(t+t1)/2)
        assert abs(px-(x+x1)/2)<1e-7 and abs(py-(y+y1)/2)<1e-7
assert r.in_shadow(75,-1.6) and not r.in_shadow(20,-1.6)
first=next(e for e in r.events if e['event']=='rx_relay')
t=first['time']+.01
links=r.links(t)
assert any(rx['event']=='rx_relay' for tx,rx in links)
for tx,rx in links:
    assert tx['node']==rx['sender'] and tx['reference_ms']==rx['reference_ms']
    assert tx['time']<=rx['time']<=t
assert not r.links(0)
assert all(rx['hop']==1 for tx,rx in r.links(t,direct=False))
assert all(rx['reference_ms']==first['reference_ms'] for tx,rx in r.links(t,reference=first['reference_ms']))
assert not r.links(t,reference=999999)

xml=ET.parse(f'{r.prefix}-netanim.xml').getroot()
assert xml.attrib==dict(ver='netanim-3.108',filetype='animation')
nodes={int(n.attrib['id']) for n in xml.findall('node')}
assert len(nodes)==len(r.tracks)+1
packets={int(p.attrib['uId']):p for p in xml.findall('pr')}
assert len(packets)==r.summary['source_tx']+r.summary['relay_tx']
receipts=xml.findall('wpr')
assert len(receipts)==sum(e['event'] in ('rx_direct','rx_relay') for e in r.events)
for rx in receipts:
    tx=packets[int(rx.attrib['uId'])]
    assert int(tx.attrib['fId']) in nodes and int(rx.attrib['tId']) in nodes
    assert float(tx.attrib['fbTx'])<=float(rx.attrib['fbRx'])
assert Path(xml.find('bg').attrib['f']).is_file()
canvas=SvgCanvas(1100,760)
draw_network(canvas,r,t,1100,760,labels=True)
preview=args.results/'replay-preview.svg'; canvas.save(preview)
assert ET.parse(preview).getroot().tag.endswith('svg')
if args.baseline:
    for mode in ('sem-predio','predio-sem-relay','predio-com-relay'):
        for suffix in ('events.csv','delivery.csv','summary.json'):
            assert (args.results/f'{mode}-{suffix}').read_bytes()==(args.baseline/f'{mode}-{suffix}').read_bytes(), (mode,suffix)
print(f'OK: movimento, atividade, relógio, filtros, setas reais, {len(packets)} envios e {len(receipts)} recepções no XML.')
if args.baseline: print('Captura visual passiva: eventos, entregas e métricas idênticos à execução de referência.')
