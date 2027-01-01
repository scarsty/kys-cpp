// Exercise the real Emscripten filesystem hook with in-memory numbered tiles.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');
const { gzipSync } = require('node:zlib');
const script = fs.readFileSync(path.join(__dirname, 'game_assets.js'), 'utf8');
const file = id => '/game/resource/smap/' + id + '.webp';

async function install(count, request) {
  const nodes = new Map();
  const manifest = Array.from({length: count}, (_, i) => [
    i + '.pack', 'resource', 25,
    [[file(i * 2).slice(6), 0, 1, 0], [file(i * 2 + 1).slice(6), 1, 1, 0]]
  ]);
  const Module = {
    FS: {
      mkdirTree() {}, utime() {},
      writeFile(name, contents) { nodes.set(name, {contents}); },
      lookupPath(name) {
        if (!nodes.has(name)) throw Error('Missing file');
        return {node: nodes.get(name)};
      },
      open(name) { return this.lookupPath(name).node.contents; }
    },
    showLoading(label, progress, retry) { if (retry) retry(); }
  };
  const Asyncify = {
    State: {Rewinding: 2}, state: 0,
    handleAsync(start) { this.pending = start(); }
  };
  const fetch = (url, options) => url.endsWith('manifest.json') ? Response.json(manifest) : request(url, options);
  vm.runInNewContext(script, {Module, Asyncify, fetch, Response, TransformStream, DecompressionStream});
  await Module.installGameAssets();
  Module.read = async name => {
    const value = Module.FS.open(name);
    if (value.fd !== -1) return value;
    await Asyncify.pending;
    Asyncify.state = Asyncify.State.Rewinding;
    const bytes = Module.FS.open(name);
    Asyncify.state = 0;
    return bytes;
  };
  return Module;
}

test('visible IDs and a synchronous open share one outstanding request', async () => {
  let finish, requests = 0;
  const game = await install(1, () => {
    requests++;
    return new Promise(resolve => { finish = resolve; });
  });
  game.prefetchArtwork([file(0), file(1), 'unknown', ''].join('\n'));
  const reading = game.read(file(1));
  assert.equal(requests, 1);
  assert.equal(game.artworkReady(file(0)), false);
  finish(new Response(gzipSync(Buffer.from([10, 20]))));
  assert.deepEqual([...await reading], [20]);
  assert.deepEqual([...await game.read(file(0))], [10]);
  assert.equal(game.artworkReady(file(0)), true);
  assert.equal(requests, 1);
  assert.throws(() => game.FS.open('unknown'), /Missing file/);
});

test('failed prediction and truncated data both retry through the foreground loader', async () => {
  const caches = [];
  const game = await install(1, (_, {cache}) => {
    caches.push(cache);
    if (caches.length === 1) return new Response('', {status: 503});
    if (caches.length === 2) return new Response(gzipSync(Buffer.from([1])));
    return new Response(gzipSync(Buffer.from([7, 8])));
  });
  game.prefetchArtwork(file(1));
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(game.artworkReady(file(1)), false);
  assert.deepEqual([...await game.read(file(0))], [7]);
  assert.deepEqual(caches, ['force-cache', 'force-cache', 'reload']);
});

test('at most six speculative requests start before the first one completes', async () => {
  const queue = [];
  const game = await install(9, () => new Promise(resolve => queue.push(resolve)));
  const hints = Array.from({length: 18}, (_, i) => file(i)).join('\n');
  game.prefetchArtwork(hints);
  game.prefetchArtwork(hints);
  assert.equal(queue.length, 6);
  const first = game.read(file(0));
  queue[0](new Response(gzipSync(Buffer.from([2, 3]))));
  await first;
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(queue.length, 7);
  for (let i = 1; i < 9; i++) {
    const reading = game.read(file(i * 2));
    queue[i](new Response(gzipSync(Buffer.from([2, 3]))));
    await reading;
  }
  assert.equal(queue.length, 9);
  assert.equal(game.artworkReady(file(17)), true);
});

test('a queued prediction cannot race a foreground retry', async () => {
  const queue = [], caches = [];
  const game = await install(7, (url, {cache}) => {
    if (!url.endsWith('/6.pack')) return new Promise(resolve => queue.push(resolve));
    caches.push(cache);
    if (caches.length === 1) return new Response('', {status: 503});
    return new Response(gzipSync(Buffer.from([7, 8])));
  });
  let retry;
  const failed = new Promise(resolve => {
    game.showLoading = (_, __, resume) => {
      if (resume) { retry = resume; resolve(); }
    };
  });
  game.prefetchArtwork(Array.from({length: 7}, (_, i) => file(i * 2)).join('\n'));
  const reading = game.read(file(12));
  await failed;
  for (const finish of queue) finish(new Response('', {status: 503}));
  await new Promise(resolve => setImmediate(resolve));
  assert.deepEqual(caches, ['force-cache']);
  retry();
  assert.deepEqual([...await reading], [7]);
  assert.deepEqual(caches, ['force-cache', 'reload']);
});
