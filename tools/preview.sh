#!/bin/sh
# sh tools/preview.sh: build/preview/<page>.html, FruitBasket's own preview of every page with layout.py's sample values
cd "$(dirname "$0")/.." || exit 1
export FRUITBASKET="${FRUITBASKET:-$(cd .. && pwd)/fruitbasket-v0.3.4-official}"
mkdir -p build/preview; n=0
for p in now history running system; do
    python3 "$FRUITBASKET/sdk/tools/render.py" . --no-png --state $p --int PhoneNav._widgetHeaderText=$n --int PhoneNav._widgetSubheaderText=$n --out build/preview/$p.html || exit 1
    n=$((n + 1))
done
