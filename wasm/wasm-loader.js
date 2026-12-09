function trackResponseBytes(stream, onProgress, onComplete) {
    let received = 0;
    onProgress?.(received);
    return stream.pipeThrough(new TransformStream({
        transform(chunk, controller) {
            received += chunk.byteLength;
            onProgress?.(received);
            controller.enqueue(chunk);
        },
        flush() {
            onComplete?.();
        },
    }));
}

async function loadGzipWasm(url, imports, {onProgress, onDownloadComplete} = {}) {
    const response = await fetch(url);
    if (!response.ok) {
        throw new Error('HTTP ' + response.status + ' for ' + url);
    }
    let body = response.body;
    if (onProgress || onDownloadComplete) {
        const length = Number(response.headers.get('Content-Length'));
        const encoding = response.headers.get('Content-Encoding');
        const total = (!encoding || encoding === 'identity') && Number.isSafeInteger(length) && length > 0
            ? length : null;
        body = trackResponseBytes(body, received => onProgress?.(received, total), onDownloadComplete);
    }
    const stream = body.pipeThrough(new DecompressionStream('gzip'));
    return WebAssembly.instantiateStreaming(new Response(stream, {
        headers: { 'Content-Type': 'application/wasm' }
    }), imports);
}

// Share background UI requests with synchronous file opens. A pending request
// never marks its empty manifest entry as usable file data.
function createLazyAssetLoader(FS, fetchAsset = fetch, progressForAsset) {
    const textures = new Map();
    const groupNodes = new Map();
    const foreground = new Map();
    const prefetchQueue = new Set();
    const reservations = new Map();
    const maxPrefetchBytes = 8 * 1024 * 1024;
    const maxPrefetchRequests = 2;
    let prefetchBytes = 0;
    let prefetchRequests = 0;
    let prefetchScheduled = false;
    let nextPrefetchId = 0;
    let activePrefetchId = 0;

    function normalizePath(path) {
        return path.replace(/\/+/g, '/').replace(/\/$/, '');
    }

    function find(path) {
        try { return FS.lookupPath(path, {follow: true}).node; }
        catch (_) { return null; }
    }

    function releaseReservation(node) {
        const bytes = reservations.get(node);
        if (bytes === undefined) return;
        prefetchBytes -= bytes;
        reservations.delete(node);
        schedulePrefetch();
    }

    async function readReserved(response, node, capacity, pending) {
        let bytes = new Uint8Array(capacity);
        const reader = response.body.getReader();
        let offset = 0;
        try {
            for (;;) {
                const {done, value} = await reader.read();
                if (node._loadPromise !== pending) {
                    await reader.cancel();
                    return new Uint8Array(0);
                }
                if (done) return offset === bytes.byteLength ? bytes : bytes.slice(0, offset);
                if (value.byteLength > bytes.byteLength - offset) {
                    if (reservations.has(node)) {
                        // Let required loading start a fresh request while this stream closes.
                        delete node._loadPromise;
                        releaseReservation(node);
                        await reader.cancel();
                        throw new Error('Asset exceeds its declared prefetch size');
                    }
                    const grown = new Uint8Array(Math.max(bytes.byteLength * 2, offset + value.byteLength));
                    grown.set(bytes);
                    bytes = grown;
                }
                bytes.set(value, offset);
                offset += value.byteLength;
            }
        } finally {
            reader.releaseLock();
        }
    }

    function download(node, capacity) {
        const speculative = capacity !== undefined;
        const pending = fetchAsset(node._lazyUrl, {cache: 'no-cache', priority: speculative ? 'low' : 'auto'})
            .then(async response => {
                if (node._loadPromise !== pending) return;
                if (!response.ok) throw new Error('HTTP ' + response.status + ' for ' + node._lazyUrl);
                const progress = speculative ? undefined : progressForAsset?.(node);
                const readable = progress && response.body
                    ? new Response(trackResponseBytes(response.body, progress.onProgress)) : response;
                const bytes = (speculative && reservations.has(node))
                    ? await readReserved(response, node, capacity, pending)
                    : new Uint8Array(await readable.arrayBuffer());
                if (node._loadPromise !== pending) return;
                const reserved = reservations.get(node);
                if (reserved !== undefined && reserved !== bytes.byteLength) {
                    prefetchBytes -= reserved - bytes.byteLength;
                    reservations.set(node, bytes.byteLength);
                }
                node.contents = bytes;
                node.usedBytes = bytes.byteLength;
                node._loaded = true;
                progress?.onComplete();
            }).catch(error => {
                if (node._loadPromise !== pending) throw error;
                if (speculative && !foreground.has(node)) {
                    // A request made only for prefetch can fail and still be fetched normally later.
                    delete node._loadPromise;
                    releaseReservation(node);
                } else {
                    node._loadError = error;
                }
                throw error;
            });
        node._loadPromise = pending;
        return pending;
    }

    function load(node) {
        releaseReservation(node);
        if (node._loaded) return Promise.resolve();
        const pending = node._loadPromise ?? download(node);
        if (foreground.get(node) !== pending) {
            foreground.set(node, pending);
            const done = () => {
                if (foreground.get(node) === pending) {
                    foreground.delete(node);
                    schedulePrefetch();
                }
            };
            pending.then(done, done);
        }
        return pending;
    }

    function schedulePrefetch() {
        if (prefetchScheduled || prefetchQueue.size === 0) return;
        prefetchScheduled = true;
        setTimeout(() => {
            prefetchScheduled = false;
            if (foreground.size !== 0) return;
            for (const node of prefetchQueue) {
                if (prefetchRequests >= maxPrefetchRequests) break;
                const bytes = node._lazySize;
                if (node._loaded || node._loadPromise || !Number.isSafeInteger(bytes) || bytes <= 0 || bytes > maxPrefetchBytes) {
                    prefetchQueue.delete(node);
                    continue;
                }
                if (bytes > maxPrefetchBytes - prefetchBytes) continue;
                prefetchQueue.delete(node);
                reservations.set(node, bytes);
                prefetchBytes += bytes;
                ++prefetchRequests;
                const done = () => {
                    --prefetchRequests;
                    schedulePrefetch();
                };
                download(node, bytes).then(done, done);
            }
        }, 0);
    }

    function beginPrefetch() {
        prefetchQueue.clear();
        activePrefetchId = ++nextPrefetchId;
        return activePrefetchId;
    }

    function endPrefetch(id) {
        if (id !== activePrefetchId) return;
        prefetchQueue.clear();
        activePrefetchId = 0;
    }

    function prepareNode(node, retry) {
        if (!node) return 2;
        if (!node._lazyUrl || node._loaded) {
            releaseReservation(node);
            return 1;
        }
        if (node._loadError) {
            if (!retry) return -1;
            delete node._loadError;
            delete node._loadPromise;
        }
        load(node).catch(() => {});
        return 0;
    }

    function prepareFile(path, retry) {
        return prepareNode(find(path), retry);
    }

    function fallbackTextureNodes(path, id, looseOnly) {
        const normPath = normalizePath(path);
        const key = JSON.stringify([normPath, id, looseOnly]);
        let nodes = textures.get(key);
        if (!nodes) {
            const atlas = !looseOnly && find(normPath + '.atlas');
            nodes = [];
            const add = filename => {
                const node = find(filename);
                if (node && node._lazyUrl) {
                    nodes.push(node);
                    let set = groupNodes.get(normPath);
                    if (!set) {
                        set = new Set();
                        groupNodes.set(normPath, set);
                    }
                    set.add(node);
                }
            };
            if (atlas) {
                add(normPath + '.atlas');
                add(normPath + '.atlas.json');
            }
            add(normPath + '/index.txt');
            add(normPath + '/index.ka');
            if (id < 0) {
                add(normPath + '/fightframe.txt');
                add(normPath + '/kit_schema.txt');
            }
            if (id >= 0) {
                for (const suffix of ['', ...Array.from({length: 10}, (_, i) => '_' + i)]) {
                    add(normPath + '/' + id + suffix + '.webp');
                    add(normPath + '/' + id + suffix + '.png');
                }
            }
            textures.set(key, nodes);
        }
        return nodes;
    }

    function prefetchTexture(prefetchId, path, id, looseOnly) {
        if (prefetchId !== activePrefetchId) return;
        const normPath = normalizePath(path);
        const zip = !looseOnly && find(normPath + '.zip');
        const nodes = zip ? [zip] : fallbackTextureNodes(normPath, id, looseOnly);
        for (const node of nodes)
            if (node._lazyUrl && !node._loaded && !node._loadPromise) prefetchQueue.add(node);
        schedulePrefetch();
    }

    function prepareTextureFallback(path, id, retry, looseOnly) {
        let state = 1;
        for (const node of fallbackTextureNodes(path, id, looseOnly)) {
            const readiness = prepareNode(node, retry);
            if (readiness === -1) return -1;
            if (readiness === 0) state = 0;
        }
        return state;
    }

    function invalidateNode(node) {
        if (!node || !node._lazyUrl) return;
        releaseReservation(node);
        foreground.delete(node);
        delete node._loaded;
        delete node._loadError;
        delete node._loadPromise;
        node.contents = new Uint8Array(0);
        node.usedBytes = 0;
    }

    function invalidateFile(path) {
        invalidateNode(find(path));
    }

    function invalidateTexture(path, id, looseOnly) {
        const normPath = normalizePath(path);
        const zip = !looseOnly && find(normPath + '.zip');
        if (zip) {
            invalidateNode(zip);
        }
        // Always invalidate fallback/loose nodes too so Retry recovers when a corrupt ZIP falls back to loose files.
        for (const node of fallbackTextureNodes(normPath, id, looseOnly)) {
            invalidateNode(node);
        }
        if (id < 0) {
            const tracked = groupNodes.get(normPath);
            if (tracked) {
                for (const node of tracked) {
                    invalidateNode(node);
                }
            }
        }
    }

    return {
        find, load, prepareFile, prepareTextureFallback,
        invalidateFile, invalidateTexture,
        beginPrefetch, prefetchTexture, endPrefetch, releaseReservation,
    };
}
