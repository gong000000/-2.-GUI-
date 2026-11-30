#!/bin/bash
# docs/diagrams/*.dot → PNG (보고서용)
set -e
cd "$(dirname "$0")/.."
mkdir -p docs/diagrams
for f in docs/diagrams/*.dot; do
    base="${f%.dot}"
    dot -Tpng -Gdpi=200 "$f" -o "$base.png"
    echo "generated $base.png"
done
