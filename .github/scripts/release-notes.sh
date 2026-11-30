#!/bin/bash
# Notas de la release de la etiqueta $1.
# Si la etiqueta anotada trae texto después de su primera línea (el título), se usa ese texto;
# si no, se listan los commits desde la etiqueta anterior (sin merges ni cambios solo de README).
tag="$1"
body=$(git for-each-ref "refs/tags/$tag" --format='%(contents:body)' | sed -e '/^-----BEGIN PGP/,$d' | grep -viE '^(co-authored-by|signed-off-by):')
if [ -n "$(printf '%s' "$body" | tr -d '[:space:]')" ]; then
  printf '%s\n' "$body" | sed -e '/./,$!d'
  exit 0
fi
prev=$(git describe --tags --abbrev=0 "$tag^" 2>/dev/null)
range="$tag"
[ -n "$prev" ] && range="$prev..$tag"
list=$(git log --no-merges --format='- %s' "$range" | grep -viE '^- (readme|docs?\b|version [0-9]|bump )')
[ -z "$list" ] && list="- Maintenance release."
printf '%s\n' "$list"
