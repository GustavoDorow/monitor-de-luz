#!/usr/bin/env bash
# Sobe os três serviços
cd "$(dirname "$0")"
source .venv/bin/activate

python controle.py &
python logging_servico.py &
python gateway.py &

# Ctrl+C encerra todos
trap 'kill $(jobs -p)' EXIT
wait
