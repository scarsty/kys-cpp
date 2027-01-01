// Install the manifest's metadata up front. Follow Chess's FS.open bridge
// to fetch asset data at the point where the synchronous engine first reads it.
Module['installGameAssets'] = async function () {
  const response = await fetch('assets/manifest.json', {cache: 'no-cache'});
  if (!response.ok) throw new Error('HTTP ' + response.status + ' (manifest.json)');
  const manifest = await response.json();
  const fs = Module.FS;
  const byNode = new Map();
  const directories = new Set();
  const labels = {
    font: '字型', cc: '文字資料', config: '遊戲設定', resource: '場景圖像',
    save: '遊戲進度', script: '劇情腳本', music: '音樂', sound: '音效', voice: '語音'
  };

  for (const [filename, category, size, entries] of manifest) {
    const bundle = {filename, label: labels[category] || '遊戲資源', size, files: [], loaded: false};
    for (const [relative, offset, length, modified] of entries) {
      const path = '/game/' + relative;
      const directory = path.slice(0, path.lastIndexOf('/'));
      if (!directories.has(directory)) {
        fs.mkdirTree(directory);
        directories.add(directory);
      }
      // Stat and directory enumeration work before file contents are available.
      fs.writeFile(path, new Uint8Array(0));
      fs.utime(path, modified, modified);
      const node = fs.lookupPath(path).node;
      node.usedBytes = length;
      byNode.set(node, bundle);
      bundle.files.push({node, offset, length});
    }
  }

  async function load(bundle) {
    const label = '正在載入' + bundle.label + '…';
    let cache = 'force-cache';
    for (;;) {
      try {
        Module['showLoading'](label, 0);
        const response = await fetch('assets/' + bundle.filename, {cache});
        if (!response.ok) throw new Error('HTTP ' + response.status);
        let downloaded = 0;
        const counted = response.body.pipeThrough(new TransformStream({
          transform(chunk, controller) {
            downloaded += chunk.byteLength;
            Module['showLoading'](label, Math.min(1, downloaded / bundle.size));
            controller.enqueue(chunk);
          }
        }));
        const decoded = counted.pipeThrough(new DecompressionStream('gzip'));
        const bytes = new Uint8Array(await new Response(decoded).arrayBuffer());
        const expected = bundle.files.at(-1);
        if (bytes.length !== expected.offset + expected.length) throw new Error('檔案大小不符');
        for (const {node, offset, length} of bundle.files) {
          node.contents = bytes.subarray(offset, offset + length);
        }
        bundle.loaded = true;
        Module['showLoading']('正在準備' + bundle.label + '…');
        return;
      } catch (error) {
        await new Promise(retry => Module['showLoading']('載入' + bundle.label + '失敗：' + error.message, null, retry));
        cache = 'reload';
      }
    }
  }

  const open = fs.open;
  let waiting = null;
  fs.open = function (path, flags, mode) {
    let bundle;
    try {
      const node = typeof path === 'string' ? fs.lookupPath(path, {follow: true}).node : path;
      bundle = byNode.get(node);
    } catch (_) {
      // The original open handles missing paths and creation flags.
    }
    if (bundle && waiting === bundle && Asyncify.state === Asyncify.State.Rewinding) {
      Asyncify.handleAsync(() => Promise.resolve());
      waiting = null;
    } else if (bundle && !bundle.loaded) {
      waiting = bundle;
      Asyncify.handleAsync(() => load(bundle));
      // openat's return value is discarded while unwinding. Open the real file on rewind.
      return {fd: -1};
    }
    return open.call(this, path, flags, mode);
  };
};
