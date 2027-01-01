// The content server: the bucket's catalogue, packages and previews, read only, to anybody (the game is free and
// open, so nothing here can tell it from a script). It answers only for names downloads.py makes, so nothing
// else in the bucket can be read, resumes broken downloads (Range), and refuses an address that downloads too much.

const CATALOGUE = '/catalogue.json';
// Its signature (downloads.py): the game takes no catalogue without it
const SIGNATURE = '/catalogue.json.sig';
const PACKAGE = /^\/packages\/([a-z0-9][a-z0-9.-]{0,99})\/[0-9a-f]{16}\.zip$/;
const PREVIEW = /^\/previews\/[0-9a-f]{16}\.webp$/;
// Packages and previews are named by their hash, so they never change; the catalogue does
const FOR_EVER = 'public, max-age=31536000, immutable';
const A_WHILE = 'public, max-age=300';

function answer(status, text, extra = {}) {
  return new Response(text + '\n', {
    status,
    headers: { 'content-type': 'text/plain; charset=utf-8', 'cache-control': 'no-store', ...extra },
  });
}

const UNSATISFIABLE = 'unsatisfiable';

// One range of "bytes=A-B", "bytes=A-" or "bytes=-N" (RFC 9110): {offset, length}, UNSATISFIABLE, or null for
// the whole file (a header it can't read, or several ranges, is passed over as the RFC allows)
function byteRange(header, size) {
  const m = /^bytes=(\d*)-(\d*)$/.exec(header.trim());
  if (!m || (m[1] === '' && m[2] === '')) return null;
  if (m[1] === '') {
    const n = Number(m[2]);
    if (n === 0 || size === 0) return UNSATISFIABLE;
    const offset = Math.max(0, size - n);
    return { offset, length: size - offset };
  }
  const offset = Number(m[1]);
  if (offset >= size) return UNSATISFIABLE;
  const end = m[2] === '' ? size - 1 : Math.min(Number(m[2]), size - 1);
  if (end < offset) return null;
  return { offset, length: end - offset + 1 };
}

function withdrawn(env, id) {
  return (env.WITHDRAWN || '').split(',').map((s) => s.trim()).includes(id);
}

export default {
  async fetch(request, env) {
    if (request.method !== 'GET' && request.method !== 'HEAD')
      return answer(405, 'Only GET and HEAD', { allow: 'GET, HEAD' });
    const path = new URL(request.url).pathname;
    const pkg = PACKAGE.exec(path);
    if (path !== CATALOGUE && path !== SIGNATURE && !pkg && !PREVIEW.test(path)) return answer(404, 'Not found');

    if (pkg) {
      if (withdrawn(env, pkg[1])) return answer(410, 'This package is no longer handed out');
      if (env.DOWNLOADS) {
        const who = request.headers.get('cf-connecting-ip') || 'unknown';
        const { success } = await env.DOWNLOADS.limit({ key: who });
        if (!success) return answer(429, 'Too many downloads: try again in a minute', { 'retry-after': '60' });
      }
    }

    const key = path.slice(1);
    const headers = new Headers();
    const asked = request.method === 'GET' ? request.headers.get('range') : null;
    let object;
    let part = null;
    if (request.method === 'HEAD') {
      object = await env.BUCKET.head(key);
    } else if (asked) {
      const whole = await env.BUCKET.head(key);
      if (!whole) return answer(404, 'Not found');
      part = byteRange(asked, whole.size);
      if (part === UNSATISFIABLE)
        return answer(416, 'Range not satisfiable', { 'content-range': `bytes */${whole.size}` });
      object = await env.BUCKET.get(key, { onlyIf: request.headers, ...(part ? { range: part } : {}) });
    } else {
      object = await env.BUCKET.get(key, { onlyIf: request.headers });
    }
    if (!object) return answer(404, 'Not found');

    object.writeHttpMetadata(headers);
    headers.set('etag', object.httpEtag);
    headers.set('cache-control', path === CATALOGUE || path === SIGNATURE ? A_WHILE : FOR_EVER);
    headers.set('accept-ranges', 'bytes');
    headers.set('content-type', path.endsWith('.zip') ? 'application/zip' : path.endsWith('.webp') ? 'image/webp'
      : path === SIGNATURE ? 'application/octet-stream' : 'application/json; charset=utf-8');

    if (request.method === 'HEAD') {
      headers.set('content-length', String(object.size));
      return new Response(null, { headers });
    }
    // onlyIf failed: the caller's copy is the one there is
    if (!('body' in object)) return new Response(null, { status: 304, headers });
    if (part) {
      headers.set('content-range', `bytes ${part.offset}-${part.offset + part.length - 1}/${object.size}`);
      headers.set('content-length', String(part.length));
      return new Response(object.body, { status: 206, headers });
    }
    headers.set('content-length', String(object.size));
    return new Response(object.body, { headers });
  },
};
