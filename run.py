#!/usr/bin/env python3
"""Executa o cruzamento SUMO + ns-3 e compara obstrução/retransmissão DENM."""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
SCENARIO = ROOT / 'sumo/cruzamento'


def execute(command, cwd, log):
    with log.open('w') as stream:
        result = subprocess.run([str(x) for x in command], cwd=cwd,
                                stdout=stream, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f'Comando falhou ({result.returncode}): {command}\n{log.read_text()[-6000:]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--compare', action='store_true', help='Executar três controles com a mesma mobilidade')
    parser.add_argument('--original-trace', action='store_true', help='Usar os TCL históricos em vez de gerar mobilidade SUMO')
    parser.add_argument('--no-build', action='store_true')
    parser.add_argument('--sim-time', type=float, default=120)
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--run', type=int, default=1)
    parser.add_argument('--loss-db', type=float, default=35)
    parser.add_argument('--near', type=float, default=35)
    parser.add_argument('--horizon', type=float, default=6)
    parser.add_argument('--no-relay', action='store_true')
    parser.add_argument('--no-building', action='store_true')
    parser.add_argument('--pcap', action='store_true')
    parser.add_argument('--visual-trace', action='store_true', help='Gravar replay de nós e exportar XML para NetAnim')
    parser.add_argument('--visualize', action='store_true', help='Gravar replay e abrir visualizador local após simular')
    args = parser.parse_args()
    import math
    if not 2 <= args.sim_time <= 120:
        parser.error('--sim-time deve estar entre 2 e 120 s')
    if not (0 < args.seed < 2**32 and args.run > 0):
        parser.error('seed e run devem ser positivos (seed < 2^32)')
    if not all(math.isfinite(x) for x in [args.loss_db, args.near, args.horizon]) or args.loss_db < 0 or args.near <= 0 or args.horizon <= 0:
        parser.error('loss-db >= 0, near > 0, horizon > 0; valores finitos')
    if args.compare and (args.no_relay or args.no_building):
        parser.error('--compare já define os três modos; não use --no-relay/--no-building')
    if not args.no_build:
        subprocess.run(['cmake', '-S', str(ROOT), '-B', str(ROOT / 'build')], check=True)
        subprocess.run(['cmake', '--build', str(ROOT / 'build'), '-j', '2'], check=True)
    executable = ROOT / 'build/denm-cruzamento'
    if not executable.is_file():
        parser.error('Executável ausente; execute sem --no-build')
    output = (args.output or ROOT / 'results' / datetime.now().strftime('%Y%m%d-%H%M%S-%f')).resolve()
    output.mkdir(parents=True, exist_ok=False)
    manifest = {'arguments': vars(args) | {'output': str(output)}, 'commands': []}
    trace, activity = SCENARIO / 'mobility.tcl', SCENARIO / 'activity.tcl'
    if not args.original_trace:
        exporter = Path(os.environ.get('SUMO_HOME', '/usr/share/sumo')) / 'tools/traceExporter.py'
        if not exporter.is_file() or not shutil.which('sumo'):
            parser.error('Necessário SUMO e $SUMO_HOME/tools/traceExporter.py (ou --original-trace)')
        command = ['sumo', '-c', str(SCENARIO / 'cruzamento.sumocfg'), '--seed', str(args.seed),
                   '--end', str(args.sim_time), '--fcd-output', str(output / 'mobility.fcd.xml'),
                   '--no-step-log', 'true', '--duration-log.disable', 'true']
        manifest['commands'].append(command)
        execute(command, output, output / 'sumo.log')
        trace, activity = output / 'mobility.tcl', output / 'activity.tcl'
        command = [sys.executable, str(exporter), '--fcd-input', str(output / 'mobility.fcd.xml'),
                   '--ns2mobility-output', str(trace), '--ns2activity-output', str(activity),
                   '--seed', str(args.seed)]
        manifest['commands'].append(command)
        execute(command, output, output / 'trace-export.log')
    modes = [('sem-predio', False, False), ('predio-sem-relay', True, False),
             ('predio-com-relay', True, True)] if args.compare else [('denm', not args.no_building, not args.no_relay)]
    comparison = {}
    for name, building, relay in modes:
        command = [str(executable), f'--traceFile={trace}', f'--activityFile={activity}',
                   f'--output={output / name}', f'--building={int(building)}', f'--relay={int(relay)}',
                   f'--simTime={args.sim_time}', f'--seed={args.seed}', f'--run={args.run}',
                   f'--lossDb={args.loss_db}', f'--near={args.near}', f'--horizon={args.horizon}',
                   f'--visualTrace={int(args.visual_trace or args.visualize)}',
                   f'--pcap={int(args.pcap)}']
        manifest['commands'].append(command)
        execute(command, output, output / f'{name}.log')
        comparison[name] = json.loads((output / f'{name}-summary.json').read_text())
        print(name + ': ' + (output / f'{name}.log').read_text().strip(), flush=True)
    manifest['sha256'] = {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
                          for p in [executable, trace, activity, SCENARIO / 'relay-policy.h',
                                    SCENARIO / 'denm-cruzamento.cc', SCENARIO / 'cruzamento.net.xml',
                                    SCENARIO / 'cruzamento.rou.xml', SCENARIO / 'predio-rsu.add.xml']}
    (output / 'run.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (output / 'comparison.json').write_text(json.dumps(comparison, indent=2) + '\n')
    print(f'Resultados: {output}')
    if args.visual_trace or args.visualize:
        from export_netanim import export_netanim
        from network_replay import Replay
        for name, _, _ in modes:
            path = export_netanim(Replay(output / name))
            print(f'XML NetAnim (entregas da aplicação): {path}')
        print(f'Reabrir replay: python3 {ROOT / "visualizar.py"} {output}')
    if args.visualize:
        result = subprocess.run([sys.executable, str(ROOT / 'visualizar.py'), str(output)])
        if result.returncode:
            print('A simulação terminou. Para visualizar, execute o comando acima na sessão gráfica.', file=sys.stderr)
            raise SystemExit(result.returncode)


if __name__ == '__main__':
    main()
