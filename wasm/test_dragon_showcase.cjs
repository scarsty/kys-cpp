// Optional visual regression capture. Reads a built site locally via Playwright.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright-core');

async function run(root, out) {
  const browser = await chromium.launch({headless: true, args: ['--enable-unsafe-swiftshader']});
  try {
    const page = await browser.newPage({viewport: {width: 1280, height: 720}});
    const errors = [], logs = [];
    page.on('pageerror', error => errors.push(error.message));
    page.on('console', message => {
      if (message.text().includes('Dragon map')) logs.push(message.text());
    });
    const mime = {'.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json'};
    await page.route('**/*', route => {
      const url = new URL(route.request().url());
      const file = path.resolve(root, decodeURIComponent(url.pathname).slice(1));
      if (url.hostname !== 'kys.test' || !file.startsWith(root + path.sep) || !fs.existsSync(file)) {
        return route.fulfill({status: 404, body: ''});
      }
      return route.fulfill({path: file, contentType: mime[path.extname(file)] || 'application/octet-stream'});
    });
    await page.goto('https://kys.test/kys.html?showcase=1', {waitUntil: 'domcontentloaded'});
    const ready = async () => {
      await page.locator('#loading').waitFor({state: 'hidden', timeout: 90000});
      await page.waitForFunction(() => document.activeElement === document.querySelector('canvas'));
    };
    async function press(key) {
      await ready();
      await page.keyboard.press(key, {delay: 100});
      await page.waitForTimeout(650);
      await ready();
    }
    async function shot(name) {
      // Hide the webpage's fullscreen button. Leave the game canvas untouched.
      await page.screenshot({path: path.join(out, name + '.png'), style: '#fullscreen { visibility: hidden }'});
      console.log(name, logs.at(-1));
    }
    await ready();
    await page.waitForTimeout(1200);
    await shot('toolbar');
    await press('h');
    for (const [name, sky] of [
      ['village', 'night, weather rain'], ['coast', 'day, weather clear'],
      ['snow', 'day, weather snow'], ['mist', 'golden, weather mist'],
      ['dust', 'day, weather dust'], ['storm', 'night, weather storm']
    ]) {
      if (name !== 'village') await press('ArrowRight');
      await shot(name);
      assert.ok(logs.at(-1)?.includes('light ' + sky), logs.at(-1));
      await press('Backslash');
      await shot(name + '-classic');
      const count = logs.length;
      await press('Backslash');
      assert.ok(logs.length > count && logs.at(-1).includes('light ' + sky));
    }
    await press('ArrowRight');
    for (const [key, expected] of [
      ['BracketLeft', 'light golden'], ['BracketRight', 'weather storm'],
      ['r', 'reflections false'], ['d', 'details false']
    ]) {
      await press(key);
      assert.ok(logs.at(-1)?.includes(expected), logs.at(-1));
    }
    // Click once to restore the bar, then select the next camera with the mouse.
    await page.mouse.click(640, 360);
    await page.waitForTimeout(450);
    await page.mouse.click(305, 657);
    await page.waitForTimeout(850);
    await ready();
    assert.ok(logs.at(-1)?.includes('light day, weather clear, reflections false, details false'));
    const saved = await page.evaluate(() => {
      const entries = dir => Module.FS.readdir(dir).filter(name => name !== '.' && name !== '..');
      return [...entries('/persist').filter(name => name !== 'save'), ...entries('/persist/save')];
    });
    assert.deepEqual(saved, []);
    await press('Escape');
    assert.deepEqual(errors, []);
    console.log('Six locations, keyboard, mouse, and save isolation passed.');
  } finally {
    await browser.close();
  }
}

if (process.argv.length !== 4) throw Error('Usage: node wasm/test_dragon_showcase.cjs SITE NEW_OUTPUT_DIRECTORY');
const root = path.resolve(process.argv[2]), out = path.resolve(process.argv[3]);
fs.mkdirSync(out);
run(root, out).catch(error => { console.error(error); process.exitCode = 1; });
