#!/usr/bin/env bash
# Lint every hardware module on its own. Testbenches are checked when they build. Any Verilator warning is an error.
set -euo pipefail
cd "$(dirname "$0")/.."

packages=()
modules=()
search=()
while IFS= read -r file; do
  case "$file" in
    *_pkg.sv) packages+=("$file") ;;
    *) modules+=("$file") ;;
  esac
done < <(find rtl tests/counter/counter.sv -name '*.sv' | LC_ALL=C sort)

# Lets Verilator find a module's submodules by file name.
while IFS= read -r dir; do
  search+=(-y "$dir")
done < <(find rtl -type d | LC_ALL=C sort)

failed=0
for file in ${modules[@]+"${modules[@]}"}; do
  echo "lint $file"
  verilator --lint-only -Wall --timing "${search[@]}" \
    --top-module "$(basename "$file" .sv)" \
    ${packages[@]+"${packages[@]}"} "$file" || failed=1
done
exit "$failed"
