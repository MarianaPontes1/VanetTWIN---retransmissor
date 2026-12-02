#!/usr/bin/env python3
"""Teste curto da janela Tk; requer display. Fecha somente a janela do teste."""
import argparse
from pathlib import Path
import sys
import tkinter as tk
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from network_replay import Replay,RSU,resolve_prefix
from visualizar import NetworkViewer
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('results',type=Path)
args=parser.parse_args()
replay=Replay(resolve_prefix(args.results))
root=tk.Tk()
try:
    viewer=NetworkViewer(root,replay)
    root.title('Teste do replay DENM')
    root.update()
    assert viewer.canvas.winfo_width()>200 and viewer.canvas.find_all()
    assert RSU in viewer.coords
    reception=replay.first_useful_reception()
    viewer.seek(reception['time']+.01); root.update()
    assert abs(viewer.clock.get()-viewer.now)<1e-6
    assert replay.links(viewer.now)
    viewer.direct.set(False); viewer.render(); root.update()
    viewer.reference.set(str(reception['reference_ms'])); viewer.render()
    assert viewer.reference_value()==reception['reference_ms']
    viewer.wide.set(True); viewer.render(); root.update()
    viewer.wide.set(False); viewer.direct.set(True); viewer.reference.set('0')
    viewer.selected=reception['sender']; viewer.render(); root.update()
    old=viewer.now; viewer.next_relay(); assert viewer.now>old
    viewer.toggle(); assert viewer.playing
    viewer.toggle(); assert not viewer.playing
    viewer.seek(0); viewer.clear_selection(); root.update()
    assert viewer.now==0 and viewer.selected is None
    print('GUI OK: desenho, slider, filtros, seleção, próximo relay e reprodução/pausa.')
finally:
    root.destroy()
