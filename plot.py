#!/usr/bin/env python3
"""Gera figura estática da geometria e dos resultados medidos (requer matplotlib)."""
import argparse
import json
import os
from pathlib import Path
os.environ.setdefault('MPLCONFIGDIR', '/tmp/retransmissor-matplotlib')
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('results', type=Path)
args = parser.parse_args()
summary = json.loads((args.results / 'comparison.json').read_text())
fig, (ax, bars) = plt.subplots(1, 2, figsize=(13, 5), gridspec_kw={'width_ratios': [1.4, 1]})
ax.add_patch(Rectangle((-20,-4), 180, 8, color='#dadfe5'))
ax.add_patch(Rectangle((96,-70), 8, 105, color='#dadfe5'))
ax.plot([-20,160], [0,0], '--', color='white', lw=1)
ax.plot([100,100], [-70,35], '--', color='white', lw=1)
ax.add_patch(Rectangle((65,-28), 25, 21, facecolor='#a97959', edgecolor='#633e28'))
ax.text(77.5,-17, 'Prédio\n15 m', ha='center', va='center', color='white', fontsize=10)
# Sombra projetada no plano horizontal: limites nos cantos inferiores do prédio.
left = 78 + (65-78) * 42 / 14
right = 78 + (90-78) * 42 / 14
ax.add_patch(Rectangle((left,-4), right-left, 8, color='#d65a5a', alpha=.35))
ax.scatter([78],[-42], marker='^', s=170, color='#2663b2', zorder=5)
ax.text(78,-50, 'RSU (78, −42)', ha='center', color='#2663b2')
ax.plot([78,75],[-42,-1.6], ':', color='#bd3030', lw=2)
ax.scatter([20,75],[-1.6,-1.6], marker='s', s=60, c=['#168068','#bd3030'], zorder=6)
ax.annotate('', xy=(32,-1.6), xytext=(20,-1.6), arrowprops={'arrowstyle':'->','color':'#168068','lw':2})
ax.plot([78,20],[-42,-1.6], color='#168068', lw=1.5)
ax.annotate('', xy=(73,1), xytext=(23,1), arrowprops={'arrowstyle':'->','color':'#168068','lw':2})
ax.annotate('Candidato se aproxima\nda sombra', xy=(20,-1.6), xytext=(15,20), ha='center',
            arrowprops={'arrowstyle':'-','color':'#168068'}, color='#168068')
ax.text(116,11,'Cruzamento\n(100, 0)', ha='center')
ax.text(110,-20,'Sombra na\nvia horizontal', color='#bd3030', ha='center')
ax.set(xlim=(-20,160),ylim=(-65,35),xlabel='x (m)',ylabel='y (m)',
       title='Geometria e exemplo de retransmissão')
ax.set_aspect('equal'); ax.grid(alpha=.15)
keys = ['sem-predio','predio-sem-relay','predio-com-relay']
values = [100*summary[k]['shadow_pdr'] for k in keys]
rects = bars.bar(['Sem prédio','Prédio,\nsem relay','Prédio,\ncom relay'], values,
                color=['#8c9eaf','#bd5555','#168068'], width=.65)
for r,v in zip(rects,values):
    bars.text(r.get_x()+r.get_width()/2,v+2,f'{v:.1f}%',ha='center')
bars.set(ylim=(0,112),ylabel='Atualizações DENM recebidas na sombra (%)',
         title='Medição da execução selecionada')
bars.spines[['top','right']].set_visible(False)
fig.text(.02,.02,'Veículos à esquerda são ilustrativos. À direita: métricas dos CSVs/JSONs; sombra definida pela geometria.',fontsize=9)
fig.tight_layout(rect=(0,.06,1,1))
for suffix in ['png','pdf']:
    fig.savefig(args.results / f'cenario-e-resultados.{suffix}', dpi=180)
print(args.results / 'cenario-e-resultados.png')
