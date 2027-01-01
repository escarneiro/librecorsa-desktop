#!/bin/bash
# upload.sh REMOTE:BUCKET [FOLDER]: copies what downloads.py made (FOLDER, by default .work/content-server/bucket)
# into the R2 bucket with rclone (REMOTE is rclone's name for your R2 account, README.md). Packages and previews
# first, never overwritten (their names are their hashes); the catalogue last, so it never names a file that
# isn't there yet. Nothing is deleted: older versions stay for players halfway through one.
set -euo pipefail
[ $# -ge 1 ] || { sed -n 2,5p "$0"; exit 2; }
DEST=$1
FROM=${2:-$(cd "$(dirname "$0")/../../.." && pwd)/.work/content-server/bucket}
[ -f "$FROM/catalogue.json" ] && [ -f "$FROM/catalogue.json.sig" ] || { echo "$FROM has no signed catalogue: run downloads.py first" >&2; exit 1; }
COMMON=(--s3-no-check-bucket --transfers 4 --s3-upload-concurrency 4 --s3-chunk-size 64M --progress)
rclone copy "$FROM" "$DEST" "${COMMON[@]}" --ignore-existing --include 'packages/**' --include 'previews/**' \
  --header-upload 'Cache-Control: public, max-age=31536000, immutable'
# The signature just before its catalogue: a game that reads between the two refuses the pair and keeps its last
rclone copyto "$FROM/catalogue.json.sig" "$DEST/catalogue.json.sig" "${COMMON[@]}" \
  --header-upload 'Cache-Control: public, max-age=300' --header-upload 'Content-Type: application/octet-stream'
rclone copyto "$FROM/catalogue.json" "$DEST/catalogue.json" "${COMMON[@]}" \
  --header-upload 'Cache-Control: public, max-age=300' --header-upload 'Content-Type: application/json; charset=utf-8'
rclone check "$FROM" "$DEST" --one-way --size-only --include 'packages/**' --include 'previews/**' \
  --include 'catalogue.json' --include 'catalogue.json.sig' --s3-no-check-bucket
