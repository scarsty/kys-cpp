import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';
import {gzipSync} from 'node:zlib';

const source = fs.readFileSync(new URL('./wasm-loader.js', import.meta.url), 'utf8');
const binary = Buffer.from('0061736d010000000105016000017f03020100070a0106616e7377657200000a06010400412a0b', 'hex');

function loader(fetch) {
    return vm.runInNewContext(source + '\nloadGzipWasm;', {
        fetch, Response, TransformStream, DecompressionStream, WebAssembly
    });
}

test('streams gzip from an ordinary static response into a working WASM instance', async () => {
    const requests = [];
    const gzip = gzipSync(binary);
    const progress = [];
    const load = loader(async url => {
        requests.push(url);
        const stream = new ReadableStream({start(controller) {
            controller.enqueue(gzip.subarray(0, 8));
            controller.enqueue(gzip.subarray(8));
            controller.close();
        }});
        return new Response(stream, {headers: {'Content-Type': 'application/gzip', 'Content-Length': String(gzip.length)}});
    });
    const result = await load('kyschess.wasm.gz', {}, {
        onProgress: (received, total) => progress.push([received, total]),
        onDownloadComplete: () => progress.push('complete'),
    });
    assert.equal(result.instance.exports.answer(), 42);
    assert.ok(result.module instanceof WebAssembly.Module);
    assert.deepEqual(requests, ['kyschess.wasm.gz']);
    assert.deepEqual(progress, [[0, gzip.length], [8, gzip.length], [gzip.length, gzip.length], 'complete']);
});

test('reports received WASM payload bytes without a reliable response length', async () => {
    const gzip = gzipSync(binary);
    for (const headers of [{}, {'Content-Encoding': 'gzip', 'Content-Length': '123'}]) {
        const progress = [];
        const load = loader(async () => new Response(gzip, {headers}));
        const result = await load('kyschess.wasm.gz', {}, {
            onProgress: (received, total) => progress.push([received, total]),
        });
        assert.equal(result.instance.exports.answer(), 42);
        assert.deepEqual(progress, [[0, null], [gzip.length, null]]);
    }
});

test('reports an HTTP failure without attempting to instantiate the error document', async () => {
    const load = loader(async () => new Response('Not found', {status: 404}));
    await assert.rejects(load('kyschess.wasm.gz', {}), /HTTP 404 for kyschess.wasm.gz/);
});

test('rejects damaged gzip and invalid decompressed WASM', async () => {
    for (const bytes of [Buffer.from('not gzip'), gzipSync(Buffer.from('not wasm'))]) {
        const load = loader(async () => new Response(bytes));
        await assert.rejects(load('kyschess.wasm.gz', {}));
    }
});

test('propagates a network failure', async () => {
    const load = loader(async () => { throw new Error('connection failed'); });
    await assert.rejects(load('kyschess.wasm.gz', {}), /connection failed/);
});

function lazyAssets(paths, fetchAsset, progressForAsset) {
    const nodes = new Map(paths.map(path => [path, {_lazyUrl: 'kys' + path}]));
    const FS = {lookupPath(path) {
        const node = nodes.get(path);
        if (!node) throw new Error('ENOENT');
        return {node};
    }};
    const create = vm.runInNewContext(source + '\ncreateLazyAssetLoader;', {
        fetch: fetchAsset, Response, TransformStream, Uint8Array, setTimeout,
    });
    return {assets: create(FS, fetchAsset, progressForAsset), nodes};
}

test('reports partial boot asset bytes while sharing and completing a lazy file read', async () => {
    const path = '/game/font/wasm/chinese.ttf';
    const progress = [];
    let resolveFirstChunk;
    let resolveLastChunk;
    const firstChunk = new Promise(resolve => { resolveFirstChunk = resolve; });
    const lastChunk = new Promise(resolve => { resolveLastChunk = resolve; });
    let streamController;
    const stream = new ReadableStream({start(controller) { streamController = controller; }});
    const requests = [];
    const {assets, nodes} = lazyAssets([path], async url => {
        requests.push(url);
        return new Response(stream, {headers: {'Content-Encoding': 'gzip', 'Content-Length': '99'}});
    }, () => ({
        onProgress(received) {
            progress.push(received);
            if (received === 2) resolveFirstChunk();
            if (received === 3) resolveLastChunk();
        },
        onComplete: () => progress.push('complete'),
    }));
    const node = nodes.get(path);
    node._lazySize = 3;
    const pending = assets.load(node);
    streamController.enqueue(Uint8Array.of(1, 2));
    await firstChunk;
    assert.deepEqual(progress, [0, 2]);
    assert.equal(node._loaded, undefined);
    assert.equal(assets.load(node), pending);
    streamController.enqueue(Uint8Array.of(3));
    await lastChunk;
    assert.deepEqual(progress, [0, 2, 3]);
    assert.equal(node._loaded, undefined);
    streamController.close();
    await pending;
    assert.deepEqual(requests, ['kys' + path]);
    assert.deepEqual(progress, [0, 2, 3, 'complete']);
    assert.deepEqual(node.contents, Uint8Array.of(1, 2, 3));
});

test('portraits stay pending without blocking and share a request with a file open', async () => {
    const finishes = [];
    const requests = [];
    const {assets, nodes} = lazyAssets(['/game/resource/head/index.ka', '/game/resource/head/7.webp'], url => {
        requests.push(url);
        return new Promise(resolve => { finishes.push(resolve); });
    });
    const path = '/game/resource/head';
    assert.equal(assets.prepareTextureFallback(path, 7), 0);
    const node = nodes.get(path + '/7.webp');
    const pending = assets.load(node);
    assert.equal(assets.load(node), pending);
    assert.equal(assets.prepareTextureFallback(path, 7), 0);
    assert.equal(requests.length, 2);
    assert.equal(node._loaded, undefined);
    finishes[1](new Response(new Uint8Array([1, 2, 3])));
    await pending;
    assert.deepEqual(node.contents, new Uint8Array([1, 2, 3]));
    assert.equal(node.usedBytes, 3);
    assert.equal(node._loaded, true);
    // The index is still pending, so group initialization must still wait.
    assert.equal(assets.prepareTextureFallback(path, 7), 0);
    finishes[0](new Response('index'));
    await assets.load(nodes.get(path + '/index.ka'));
    assert.equal(assets.prepareTextureFallback(path, 7), 1);
});

test('ready portraits and their indices are reused without further fetches', async () => {
    let requests = 0;
    const {assets, nodes} = lazyAssets(['/head/index.txt', '/head/2.png'], async () => {
        requests++;
        return new Response('image');
    });
    assert.equal(assets.prepareTextureFallback('/head', 2), 0);
    await Promise.all([...nodes.values()].map(node => assets.load(node)));
    assert.equal(assets.prepareTextureFallback('/head', 2), 1);
    assert.equal(assets.prepareTextureFallback('/head', 2), 1);
    assert.equal(requests, 2);
});

test('ZIP prefetch uses the archive even when loose files and an atlas coexist', async () => {
    const requests = [];
    const files = ['/icons.zip', '/icons.atlas', '/icons.atlas.json', '/icons/index.txt', '/icons/1.webp'];
    const {assets, nodes} = lazyAssets(files, async url => {
        requests.push(url);
        return url.endsWith('.zip') ? new Response('asset') : new Response('unavailable', {status: 503});
    });
    for (const node of nodes.values()) node._lazySize = 5;
    const encounter = assets.beginPrefetch();
    assets.prefetchTexture(encounter, '/icons', 1);
    assets.prefetchTexture(encounter, '/icons', 2);
    await waitForRequests(requests, 1);
    await nodes.get('/icons.zip')._loadPromise;
    assert.equal(assets.prepareFile('/icons.zip'), 1);
    assert.deepEqual(requests, ['kys/icons.zip']);
});

test('fallback preparation fetches atlas metadata and disk files', async () => {
    const requests = [];
    const files = ['/icons.atlas', '/icons.atlas.json', '/icons/1.webp'];
    const {assets, nodes} = lazyAssets(files, async url => {
        requests.push(url);
        return new Response('asset');
    });
    assert.equal(assets.prepareFile('/icons.zip'), 2);
    assert.equal(assets.prepareTextureFallback('/icons', 1), 0);
    await Promise.all([...nodes.values()].map(node => assets.load(node)));
    assert.equal(assets.prepareTextureFallback('/icons', 1), 1);
    assert.equal(assets.prepareTextureFallback('/icons', 2), 1);
    assert.deepEqual(requests, files.map(path => 'kys' + path));
});

test('failed background images report failure without decoding empty data or refetching every frame', async () => {
    for (const result of [() => new Response('missing', {status: 404}), () => { throw new Error('offline'); }]) {
        let requests = 0;
        const {assets, nodes} = lazyAssets(['/head/1.webp'], async () => {
            requests++;
            return result();
        });
        assert.equal(assets.prepareTextureFallback('/head', 1), 0);
        const node = nodes.get('/head/1.webp');
        await assert.rejects(assets.load(node), /HTTP 404|offline/);
        assert.equal(assets.prepareTextureFallback('/head', 1), -1);
        assert.equal(node._loaded, undefined);
        assert.equal(node.contents, undefined);
        assert.equal(requests, 1);
    }
});

test('absent optional images do not fetch nonexistent files', () => {
    const {assets} = lazyAssets([], () => assert.fail('unexpected fetch'));
    assert.equal(assets.prepareTextureFallback('/optional', 10), 1);
});

test('battle preparation shares ready files and retries a failed download only on request', async () => {
    const requests = [];
    const {assets, nodes} = lazyAssets(['/fight.zip', '/terrain/7.webp', '/sound/atk01.wav'], async url => {
        requests.push(url);
        if (url.endsWith('atk01.wav') && requests.filter(path => path === url).length === 1)
            return new Response('try again', {status: 503});
        return new Response('asset');
    });
    assert.equal(assets.prepareFile('/fight.zip'), 0);
    assert.equal(assets.prepareTextureFallback('/terrain', -1), 1);
    assert.equal(assets.prepareTextureFallback('/terrain', 7), 0);
    assert.equal(assets.prepareFile('/sound/atk01.wav'), 0);
    assert.equal(assets.prepareFile('/sound/optional.wav'), 2);
    await assert.rejects(assets.load(nodes.get('/sound/atk01.wav')), /HTTP 503/);
    assert.equal(assets.prepareFile('/sound/atk01.wav'), -1);
    assert.equal(assets.prepareFile('/sound/atk01.wav', true), 0);
    await Promise.all([...nodes.values()].map(node => assets.load(node)));
    assert.equal(assets.prepareFile('/sound/atk01.wav'), 1);
    assert.equal(assets.prepareFile('/fight.zip'), 1);
    assert.deepEqual(requests, ['kys/fight.zip', 'kys/terrain/7.webp', 'kys/sound/atk01.wav', 'kys/sound/atk01.wav']);
});

async function waitForRequests(requests, count) {
    for (let turn = 0; requests.length < count && turn < 100; ++turn)
        await new Promise(resolve => setTimeout(resolve, 1));
    assert.equal(requests.length, count);
}

test('roster prefetch yields to foreground demand, shares in-flight packs, and drops queued work on exit', async () => {
    const requests = [];
    const replies = new Map();
    const {assets, nodes} = lazyAssets(['/icon.webp', '/a.zip', '/b.zip', '/c.zip'], (url, options) => {
        requests.push([url, options.priority]);
        return new Promise(resolve => replies.set(url, resolve));
    });
    for (const node of nodes.values()) node._lazySize = 2;
    const encounter = assets.beginPrefetch();
    for (const group of ['/a', '/b', '/c']) assets.prefetchTexture(encounter, group, -1);
    const icon = assets.load(nodes.get('/icon.webp'));
    await waitForRequests(requests, 1);
    assert.deepEqual(requests, [['kys/icon.webp', 'auto']]);
    replies.get('kys/icon.webp')(new Response('ok'));
    await icon;
    await waitForRequests(requests, 3);
    assert.deepEqual(requests.slice(1), [['kys/a.zip', 'low'], ['kys/b.zip', 'low']]);

    const existing = nodes.get('/a.zip')._loadPromise;
    assert.equal(assets.load(nodes.get('/a.zip')), existing);
    assets.endPrefetch(encounter);
    replies.get('kys/a.zip')(new Response('ok'));
    replies.get('kys/b.zip')(new Response('ok'));
    await existing;
    await new Promise(resolve => setTimeout(resolve, 5));
    assert.equal(requests.length, 3);
    assert.equal(nodes.get('/c.zip')._loadPromise, undefined);
});

test('prefetch counts retained compressed bytes across encounters until ordinary loading uses them', async () => {
    const requests = [];
    const size = 5 * 1024 * 1024;
    const {assets, nodes} = lazyAssets(['/large.zip', '/next.zip', '/small.zip', '/unknown.zip'], async url => {
        requests.push(url);
        return new Response(url.endsWith('/large.zip') ? new Uint8Array(size) : 'ok');
    });
    nodes.get('/large.zip')._lazySize = size;
    nodes.get('/next.zip')._lazySize = 4 * 1024 * 1024;
    nodes.get('/small.zip')._lazySize = 2;
    const oldEncounter = assets.beginPrefetch();
    assets.prefetchTexture(oldEncounter, '/large', -1);
    await waitForRequests(requests, 1);
    await nodes.get('/large.zip')._loadPromise;

    const encounter = assets.beginPrefetch();
    assets.prefetchTexture(encounter, '/next', -1);
    assets.prefetchTexture(encounter, '/small', -1);
    assets.prefetchTexture(encounter, '/unknown', -1);
    assets.endPrefetch(oldEncounter);
    await waitForRequests(requests, 2);
    assert.deepEqual(requests, ['kys/large.zip', 'kys/small.zip']);

    assert.equal(assets.prepareFile('/large.zip'), 1);
    await waitForRequests(requests, 3);
    assert.equal(requests.at(-1), 'kys/next.zip');
});

test('an overestimated pack releases its unused reservation and retains only the received bytes', async () => {
    const requests = [];
    const {assets, nodes} = lazyAssets(['/small.zip', '/next.zip'], async url => {
        requests.push(url);
        return new Response('ok');
    });
    const small = nodes.get('/small.zip');
    small._lazySize = 8 * 1024 * 1024;
    nodes.get('/next.zip')._lazySize = 4 * 1024 * 1024;
    const encounter = assets.beginPrefetch();
    assets.prefetchTexture(encounter, '/small', -1);
    assets.prefetchTexture(encounter, '/next', -1);
    await waitForRequests(requests, 2);
    assert.equal(small.usedBytes, 2);
    assert.equal(small.contents.buffer.byteLength, 2);
});

test('a speculative failure or stale size can be followed by a normal required fetch', async () => {
    for (const firstResponse of [new Response('missing', {status: 503}), new Response('longer than declared')]) {
        const requests = [];
        let respond;
        const {assets, nodes} = lazyAssets(['/fight.zip'], (url, options) => {
            requests.push(options.priority);
            return requests.length === 1 ? new Promise(resolve => { respond = resolve; }) : Promise.resolve(new Response('valid'));
        });
        const node = nodes.get('/fight.zip');
        node._lazySize = 2;
        assets.prefetchTexture(assets.beginPrefetch(), '/fight', -1);
        await waitForRequests(requests, 1);
        const failedPrefetch = node._loadPromise;
        respond(firstResponse);
        await assert.rejects(failedPrefetch, /503|exceeds/);
        assert.equal(node._loadError, undefined);
        assert.equal(node._loaded, undefined);
        assert.equal(assets.prepareFile('/fight.zip'), 0);
        await node._loadPromise;
        assert.deepEqual(requests, ['low', 'auto']);
        assert.equal(node.usedBytes, 5);
    }
});

test('foreground demand starts a fresh request while an oversized prefetch is cancelling', async () => {
    const requests = [];
    let releaseCancel;
    let startedCancel;
    const cancelling = new Promise(resolve => { startedCancel = resolve; });
    const cancelled = new Promise(resolve => { releaseCancel = resolve; });
    let respond;
    const {assets, nodes} = lazyAssets(['/fight.zip'], (url, options) => {
        requests.push(options.priority);
        return requests.length === 1 ? new Promise(resolve => { respond = resolve; }) : Promise.resolve(new Response('valid'));
    });
    const node = nodes.get('/fight.zip');
    node._lazySize = 2;
    assets.prefetchTexture(assets.beginPrefetch(), '/fight', -1);
    await waitForRequests(requests, 1);
    const failedPrefetch = node._loadPromise;
    respond(new Response(new ReadableStream({
        start(controller) { controller.enqueue(new Uint8Array(5)); },
        cancel() { startedCancel(); return cancelled; }
    })));
    await cancelling;
    assert.equal(assets.prepareFile('/fight.zip'), 0);
    await node._loadPromise;
    releaseCancel();
    await assert.rejects(failedPrefetch, /exceeds/);
    assert.equal(assets.prepareFile('/fight.zip'), 1);
    assert.equal(node._loadError, undefined);
    assert.equal(node.usedBytes, 5);
    assert.deepEqual(requests, ['low', 'auto']);
});

test('invalidating a downloaded ZIP clears cached bytes so Retry fetches a replacement archive', async () => {
    let calls = 0;
    const {assets, nodes} = lazyAssets(['/smap-events-hd.zip'], async () => {
        calls++;
        return new Response(calls === 1 ? 'corrupt-zip' : 'valid-zip-bytes');
    });
    const node = nodes.get('/smap-events-hd.zip');
    assert.equal(assets.prepareFile('/smap-events-hd.zip'), 0);
    await node._loadPromise;
    assert.equal(assets.prepareFile('/smap-events-hd.zip'), 1);
    assert.equal(Buffer.from(node.contents).toString(), 'corrupt-zip');

    assets.invalidateTexture('/smap-events-hd', -1, false);
    assert.equal(node._loaded, undefined);
    assert.equal(node.usedBytes, 0);
    assert.equal(assets.prepareFile('/smap-events-hd.zip', true), 0);
    await node._loadPromise;
    assert.equal(assets.prepareFile('/smap-events-hd.zip'), 1);
    assert.equal(Buffer.from(node.contents).toString(), 'valid-zip-bytes');
    assert.equal(calls, 2);
});

test('group invalidation clears cached and failed loose images for Retry refetch', async () => {
    const requests = [];
    let attempt = 0;
    const {assets, nodes} = lazyAssets(['/loose/index.txt', '/loose/7.webp'], async url => {
        requests.push(url);
        if (url.endsWith('7.webp')) {
            attempt++;
            return attempt === 1 ? new Response('bad-webp') : new Response('fixed-webp');
        }
        return new Response('7: 0, 0\n');
    });
    assert.equal(assets.prepareTextureFallback('/loose', -1, false, false), 0);
    await nodes.get('/loose/index.txt')._loadPromise;
    assert.equal(assets.prepareTextureFallback('/loose', 7, false, false), 0);
    await nodes.get('/loose/7.webp')._loadPromise;
    assert.equal(Buffer.from(nodes.get('/loose/7.webp').contents).toString(), 'bad-webp');

    assets.invalidateTexture('/loose', -1, false);
    assert.equal(nodes.get('/loose/7.webp')._loaded, undefined);
    assert.equal(assets.prepareTextureFallback('/loose', 7, false, false), 0);
    await Promise.all([...nodes.values()].map(node => assets.load(node)));
    assert.equal(Buffer.from(nodes.get('/loose/7.webp').contents).toString(), 'fixed-webp');
    assert.equal(attempt, 2);
});

test('superseded in-flight download cannot overwrite a newer retry payload', async () => {
    let resolveStale;
    let calls = 0;
    const {assets, nodes} = lazyAssets(['/loose/1.webp'], () => {
        calls++;
        if (calls === 1) {
            return new Promise(resolve => { resolveStale = resolve; });
        }
        return Promise.resolve(new Response('fresh-bytes'));
    });
    const node = nodes.get('/loose/1.webp');
    assert.equal(assets.prepareFile('/loose/1.webp'), 0);
    const stalePromise = node._loadPromise;

    assets.invalidateFile('/loose/1.webp');
    assert.equal(assets.prepareFile('/loose/1.webp', true), 0);
    await node._loadPromise;
    assert.equal(Buffer.from(node.contents).toString(), 'fresh-bytes');

    resolveStale(new Response('stale-bytes'));
    await stalePromise;
    assert.equal(Buffer.from(node.contents).toString(), 'fresh-bytes');
    assert.equal(node._loaded, true);
});

test('group invalidation normalizes double slashes and clears loose fallbacks even when a ZIP exists', async () => {
    let imgAttempt = 0;
    let zipAttempt = 0;
    const {assets, nodes} = lazyAssets(['/res/pack.zip', '/res/pack/index.txt', '/res/pack/7.webp'], async url => {
        if (url.endsWith('.zip')) {
            zipAttempt++;
            return new Response('zip-v' + zipAttempt);
        }
        if (url.endsWith('7.webp')) {
            imgAttempt++;
            return new Response('img-v' + imgAttempt);
        }
        return new Response('7: 0, 0\n');
    });
    assert.equal(assets.prepareFile('/res/pack.zip'), 0);
    await nodes.get('/res/pack.zip')._loadPromise;
    // Record loose image under a double-slash spelling matching legacy getTextureGroup paths.
    assert.equal(assets.prepareTextureFallback('/res//pack', 7, false, false), 0);
    await Promise.all([nodes.get('/res/pack/index.txt')._loadPromise, nodes.get('/res/pack/7.webp')._loadPromise]);
    assert.equal(Buffer.from(nodes.get('/res/pack/7.webp').contents).toString(), 'img-v1');

    // Invalidate using normalized single-slash spelling while /res/pack.zip exists.
    assets.invalidateTexture('/res/pack', -1, false);
    assert.equal(nodes.get('/res/pack.zip')._loaded, undefined);
    assert.equal(nodes.get('/res/pack/7.webp')._loaded, undefined);
    assert.equal(assets.prepareTextureFallback('/res/pack', 7, false, false), 0);
    await Promise.all([nodes.get('/res/pack/index.txt')._loadPromise, nodes.get('/res/pack/7.webp')._loadPromise]);
    assert.equal(Buffer.from(nodes.get('/res/pack/7.webp').contents).toString(), 'img-v2');
    assert.equal(imgAttempt, 2);
});

test('a superseded foreground response cannot cancel or clear a newer prefetch reservation', async () => {
    let resolveStale;
    let resolvePrefetch;
    const {assets, nodes} = lazyAssets(['/res/0.webp'], (url, options) => {
        if (options.priority === 'auto') {
            return new Promise(resolve => { resolveStale = resolve; });
        }
        return new Promise(resolve => { resolvePrefetch = resolve; });
    });
    const node = nodes.get('/res/0.webp');
    node._lazySize = 5;

    assert.equal(assets.prepareFile('/res/0.webp'), 0);
    const stalePromise = node._loadPromise;

    assets.invalidateFile('/res/0.webp');
    assets.prefetchTexture(assets.beginPrefetch(), '/res', 0, true);
    await new Promise(resolve => setTimeout(resolve, 10));
    const activePrefetch = node._loadPromise;
    assert.ok(activePrefetch && activePrefetch !== stalePromise);

    // Resolve the superseded foreground request with a body larger than node._lazySize.
    resolveStale(new Response(new Uint8Array(10)));
    await stalePromise;
    assert.equal(node._loadPromise, activePrefetch);
    assert.equal(node._loaded, undefined);

    resolvePrefetch(new Response(new Uint8Array([1, 2, 3, 4, 5])));
    await activePrefetch;
    assert.equal(node._loaded, true);
    assert.deepEqual(node.contents, new Uint8Array([1, 2, 3, 4, 5]));
});
