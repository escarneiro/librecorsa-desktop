# The content server

This is how the game downloads the cars and circuits that don't ship with it. There are three parts:

- **An R2 bucket.** It stays private: it has no public address of its own.
- **This Worker** (`src/index.js`). It is the only thing that reads the bucket, and it answers anybody. It only
  serves the names that `downloads.py` makes, supports resuming a download (Range), allows each address
  30 package downloads a minute, and can withdraw a package (`WITHDRAWN` in `wrangler.toml`).
- **The game.** It reads `catalogue.json` and downloads and checks each zip (step C.6).

Nothing here is secret, and the game holds no keys. The only key is rclone's write key, which stays on the
computer that uploads.

## Once: set up

1. **The bucket's name.** If your bucket isn't called `librecorsa-content`, put its name in `bucket_name`
   in `wrangler.toml`. Leave public access off in the bucket's settings: the Worker reads it through its
   binding.
2. **rclone's key.** In the dashboard, go to *R2 → Manage API tokens → Create API token* and choose
   *Object Read & Write*, for this bucket only. Then on this computer:

   ```
   rclone config create r2 s3 provider=Cloudflare access_key_id=KEY secret_access_key=SECRET \
     endpoint=https://ACCOUNT_ID.r2.cloudflarestorage.com acl=private no_check_bucket=true
   ```

   This writes `~/.config/rclone/rclone.conf`, outside git. Check it with `rclone lsd r2:`.
3. **Your workers.dev name.** In the dashboard, go to *Workers & Pages* and choose the account's subdomain.
   It becomes part of the address (`librecorsa-content.SUBDOMAIN.workers.dev`), so pick a neutral one.
4. **Log in and deploy.** From this folder:

   ```
   npx wrangler login
   npx wrangler deploy
   ```

   `deploy` prints the address. Use `-c wrangler.toml` if wrangler picks up the web game's config from the
   repository's root.

## Each time: pack, upload, check

```
python3 native/packaging/content/downloads.py                  # all of def-content/converted, into .work/content-server/bucket
native/packaging/content-server/upload.sh r2:librecorsa-content
native/packaging/content-server/check.sh https://librecorsa-content.SUBDOMAIN.workers.dev
```

- **Packing** only makes zips that are new. A package whose files didn't change makes the same zip to the
  byte.
- **Uploading** never overwrites a file or deletes one. It puts the catalogue up last, so the catalogue never
  names a file that isn't there yet.
- **Changing a package:** pack again and upload again. The new zip gets a new name; the old one stays for
  anyone halfway through downloading it.
- **Withdrawing a package:** add its id to `WITHDRAWN` and deploy again. Then pack without it (run
  `downloads.py` after moving its folder out of `def-content/converted/`) and upload, so the catalogue stops
  offering it.

## Limits and costs (Free plan)

- Workers: 100,000 requests a day. One download is one request, or a few if it is resumed.
- R2: 10 GB of storage and 10 million reads a month, with no charge for data downloaded. The packages take
  3.5 GB.
- A `workers.dev` address has no Cloudflare cache, so every download is read from R2. If the project ever gets
  a domain, a custom domain on this Worker adds the cache without changing anything else.
