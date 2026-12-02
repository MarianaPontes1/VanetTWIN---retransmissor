#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$project_dir"

scenario="${1:-vanet-sumo}"
case "$scenario" in
  vanet-sumo|vanet-rsu) ;;
  *) echo "Uso: bash scratch/sumo/visualizar.sh [vanet-sumo|vanet-rsu]" >&2; exit 1 ;;
esac

# The C++ executable embeds Python, so expose the virtual environment explicitly.
pyviz_packages="$(.venv-pyviz/bin/python -c 'import sysconfig; print(sysconfig.get_path("purelib"))')"
export PYTHONPATH="$pyviz_packages${PYTHONPATH:+:$PYTHONPATH}"

cmake --build cmake-cache --target "scratch_sumo_$scenario" -j 4
exec .venv-pyviz/bin/python ./ns3 run --no-build \
  "scratch/sumo/$scenario --traceFile=scratch/sumo/cruzamento/mobility.tcl --nVeiculos=91" \
  --visualize
