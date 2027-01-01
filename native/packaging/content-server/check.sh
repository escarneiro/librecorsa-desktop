#!/bin/bash
# check.sh URL [PACKAGE-ID]: asks the content server at URL (its workers.dev address, or http://127.0.0.1:8790
# for a local one) what the game will ask, and checks every answer: the catalogue, one package whole and in two
# halves against its sha256, a preview, the refusals. Downloads one package (the smallest, or PACKAGE-ID).
set -uo pipefail
[ $# -ge 1 ] || { sed -n 2,4p "$0"; exit 2; }
URL=${1%/}; WANT=${2:-}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
FAIL=0
ok() { echo "ok    $*"; }
bad() { echo "FAIL  $*"; FAIL=1; }
code() { curl -s -o "$T/body" -D "$T/head" -w '%{http_code}' "$@"; }
header() { grep -i "^$1:" "$T/head" | tail -1 | cut -d' ' -f2- | tr -d '\r'; }

[ "$(code "$URL/catalogue.json")" = 200 ] && ok "catalogue.json" || { bad "catalogue.json: $(head -c 200 "$T/body")"; exit 1; }
cp "$T/body" "$T/catalogue.json"
KEY=$(cat "$(dirname "$0")/../content/catalogue-key.txt")
[ "$(code "$URL/catalogue.json.sig")" = 200 ] && python3 -I - "$KEY" "$T/catalogue.json" "$T/body" <<'PY' && ok "signed by the game's key" || bad "signature missing or wrong"
import sys
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
Ed25519PublicKey.from_public_bytes(bytes.fromhex(sys.argv[1])).verify(open(sys.argv[3], 'rb').read(), open(sys.argv[2], 'rb').read())
PY
read -r FILE SHA BYTES PREVIEW < <(python3 -I - "$T/catalogue.json" "$WANT" <<'PY'
import json, sys
c = json.load(open(sys.argv[1]))
assert c['format'] == 1
ps = c['packages']
p = next(p for p in ps if p['id'] == sys.argv[2]) if sys.argv[2] else min(ps, key=lambda p: p['bytes'])
pv = next((car['preview'] for q in ps for car in q.get('cars', []) if 'preview' in car), '-')
print(p['file'], p['sha256'], p['bytes'], pv)
PY
)
[ -n "${FILE:-}" ] && ok "$(python3 -I -c "import json,sys;print(len(json.load(open(sys.argv[1]))['packages']))" "$T/catalogue.json") packages listed; trying $FILE ($BYTES bytes)" || { bad "catalogue unreadable"; exit 1; }
ETAG=$(header etag)
[ "$(code "$URL/catalogue.json" -H "If-None-Match: $ETAG")" = 304 ] && ok "catalogue unchanged: 304" || bad "If-None-Match did not give 304"

[ "$(code "$URL/$FILE")" = 200 ] && [ "$(sha256sum < "$T/body" | cut -d' ' -f1)" = "$SHA" ] && ok "whole package, sha256 right" || bad "whole package"
[[ "$(header cache-control)" == *immutable* ]] && ok "package cached for ever" || bad "package cache-control: $(header cache-control)"
HALF=$((BYTES / 2))
code "$URL/$FILE" -r "0-$((HALF - 1))" > "$T/c1"; cp "$T/body" "$T/part1"; R1=$(header content-range)
code "$URL/$FILE" -r "$HALF-" > "$T/c2"; cat "$T/part1" "$T/body" > "$T/joined"
[ "$(cat "$T/c1")$(cat "$T/c2")" = 206206 ] && [ "$(sha256sum < "$T/joined" | cut -d' ' -f1)" = "$SHA" ] \
  && ok "resumed in two halves ($R1 ...), sha256 right" || bad "ranges: $(cat "$T/c1") $(cat "$T/c2") $R1"
[ "$(code "$URL/$FILE" -r "$((BYTES + 10))-")" = 416 ] && ok "range past the end: 416" || bad "range past the end"
[ "$(code -I "$URL/$FILE")" = 200 ] && [ "$(header content-length)" = "$BYTES" ] && ok "HEAD gives the size" || bad "HEAD"
if [ "$PREVIEW" != - ]; then
  [ "$(code "$URL/$PREVIEW")" = 200 ] && [ "$(header content-type)" = image/webp ] && ok "preview" || bad "preview $PREVIEW"
fi
[ "$(code "$URL/")" = 404 ] && ok "/ : 404" || bad "/ should be 404"
[ "$(code --path-as-is "$URL/packages/x/../../wrangler.toml")" = 404 ] && ok "odd paths refused" || bad "odd path read"
[ "$(code "$URL/$FILE" -r "-100")" = 206 ] && [ "$(stat -c %s "$T/body")" = 100 ] && ok "last 100 bytes" || bad "suffix range"
[ "$(code "$URL/packages/no.such/0123456789abcdef.zip")" = 404 ] && ok "missing package: 404" || bad "missing package"
[ "$(code -X PUT "$URL/catalogue.json" --data x)" = 405 ] && ok "PUT: 405" || bad "PUT not refused"
[ "$(code -X DELETE "$URL/$FILE")" = 405 ] && ok "DELETE: 405" || bad "DELETE not refused"
[ $FAIL = 0 ] && echo "all well" || echo "something failed"
exit $FAIL
