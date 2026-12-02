#!/usr/bin/env python3
"""Compara entregas DENM com/sem participação de carros parados usando resultados salvos."""
import csv
import json
import os
from pathlib import Path
os.environ.setdefault('MPLCONFIGDIR', '/tmp/retransmissor-matplotlib')
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.ticker import PercentFormatter

ROOT = Path(__file__).resolve().parent
FOLDERS = [ROOT/'results/validacao-final-sumo', ROOT/'results/validacao-parados-20261127']


def main():
    manifests = [json.loads((p/'run.json').read_text()) for p in FOLDERS]
    for key in ('sim_time','seed','run','loss_db','near','horizon'):
        assert manifests[0]['arguments'][key] == manifests[1]['arguments'][key], key
    for name in ('mobility.tcl','activity.tcl'):
        hashes = [next(v for k,v in m['sha256'].items() if Path(k).name == name) for m in manifests]
        assert hashes[0] == hashes[1], f'Mobilidade diferente: {name}'
    cohorts, counts = [], []
    for folder in FOLDERS:
        with (folder/'predio-com-relay-delivery.csv').open() as stream:
            rows = [r for r in csv.DictReader(stream) if r['shadow']=='1']
        cohort = {(r['reference_ms'],r['node']) for r in rows}
        assert len(cohort)==len(rows), 'Oportunidades duplicadas'
        cohorts.append(cohort)
        received = sum(int(r['received']) for r in rows)
        summary = json.loads((folder/'predio-com-relay-summary.json').read_text())
        assert received == summary['shadow_received'] and len(rows) == summary['shadow_opportunities']
        counts.append((received,len(rows)))
    assert cohorts[0]==cohorts[1], 'Destinatários/atualizações diferentes'
    rates = [100*received/total for received,total in counts]
    gain = rates[1]-rates[0]
    extra = counts[1][0]-counts[0][0]
    fmt = lambda value: f'{value:.2f}'.replace('.',',')
    plt.rcParams.update({'font.family':'DejaVu Sans','font.size':12,'axes.titleweight':'bold'})
    fig = plt.figure(figsize=(12,7.6),facecolor='white')
    fig.text(.08,.94,'Recebimento do alerta DENM',fontsize=23,weight='bold',color='#12253f')
    fig.text(.08,.895,'Comparação das políticas de retransmissão na região de sombra do prédio',
             fontsize=12,color='#526174')
    fig.text(.08,.83,f'+{fmt(gain)} pontos percentuais  ·  +{extra} oportunidades com entrega',
             fontsize=14,weight='bold',color='#116149',
             bbox=dict(boxstyle='round,pad=.65',facecolor='#e7f5ee',edgecolor='none'))
    ax=fig.add_axes([.11,.265,.81,.49])
    ax.set_axisbelow(True); ax.grid(axis='y',color='#e7ebef')
    ax.bar([0,1],[100,100],width=.55,color='#edf0f4',zorder=2)
    bars=ax.bar([0,1],rates,width=.55,color=['#bb7041','#178361'],zorder=3)
    for i,(bar,rate,(received,total)) in enumerate(zip(bars,rates,counts)):
        ax.text(bar.get_x()+bar.get_width()/2,rate-11,f'{fmt(rate)}%',
                ha='center',va='center',color='white',weight='bold',fontsize=23)
        ax.text(i,rate-23,f'{received} de {total} oportunidades',ha='center',color='white',fontsize=12)
        if total>received:
            ax.text(i,rate+(100-rate)/2,f'{total-received} sem entrega',ha='center',color='#59677b',fontsize=12)
    ax.set_xlim(-.6,1.6); ax.set_ylim(0,105)
    ax.set_yticks([0,20,40,60,80,100]); ax.yaxis.set_major_formatter(PercentFormatter(100,decimals=0))
    ax.set_ylabel('Taxa de recebimento na sombra (PDR)',labelpad=12,color='#334155')
    ax.set_xticks([0,1],['Carros parados\nnão retransmitem','Carros parados\npodem retransmitir'],fontsize=13)
    ax.tick_params(axis='both',length=0,pad=10,labelcolor='#334155')
    for spine in ax.spines.values(): spine.set_visible(False)
    fig.text(.08,.14,'Mesma mobilidade · 120 s · seed 1 / run 1 · perda adicional do prédio: 35 dB',
             fontsize=11,color='#334155')
    fig.text(.08,.10,'Uma oportunidade corresponde a uma atualização DENM destinada a um veículo na sombra.',
             fontsize=10,color='#64748b')
    fig.text(.08,.07,'Carros em movimento participam nas duas políticas; a segunda também permite parados/quase parados (< 0,5 m/s).',
             fontsize=9.5,color='#64748b')
    fig.text(.08,.035,'Fonte: CSVs validados do experimento. Resultado de uma execução; não representa garantia geral de entrega.',
             fontsize=9.5,color='#64748b')
    output=ROOT/'docs/comparacao-recebimento-carros-parados.png'
    fig.savefig(output,dpi=220,facecolor='white')
    plt.close(fig)
    print(output)
    print(f'{counts[0]} -> {counts[1]}; ganho: {fmt(gain)} p.p.; mesmas oportunidades e hashes de mobilidade.')


if __name__=='__main__': main()
