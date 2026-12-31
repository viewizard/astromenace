#!/usr/bin/env node
// Tests of the web version, needs Node 22+ and a Chromium based browser (thorium-browser, or $BROWSER).
// Part of AstroMenace, web version. SPDX-License-Identifier: GPL-3.0-or-later
//
// usage: web/test.mjs [scenario...]		(all scenarios by default, they run at the same time)
//
// Screenshots go to build-web/test. Any console error, exception or WebGL error is a failure.

import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import { createReadStream, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { dirname, extname, join, normalize } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const DIST = process.env.DIST || join(ROOT, 'build-web/dist');
const OUT = join(ROOT, 'build-web/test');
const PROFILES = join(ROOT, 'build-web/profiles');
const BROWSER = process.env.BROWSER || 'thorium-browser';
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.png': 'image/png',
	'.txt': 'text/plain', '.md': 'text/plain' };

export const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

export function serve({ failData = 0 } = {}) {
	const state = { requests: [], failData };
	const server = createServer((request, response) => {
		const path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
		const file = join(DIST, path === '/' ? 'index.html' : path);
		state.requests.push(path);
		if (path === '/gamedata.vfs.gz' && state.failData-- > 0) {
			response.writeHead(503).end();
			return;
		}
		if (!file.startsWith(DIST) || !existsSync(file)) {
			response.writeHead(404).end();
			return;
		}
		response.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream',
			'Content-Length': statSync(file).size });
		createReadStream(file).pipe(response);
	});
	return new Promise((resolve) => server.listen(0, '127.0.0.1', () =>
		resolve({ ...state, state, url: `http://127.0.0.1:${server.address().port}/`, close: () => server.close() })));
}

// Saved settings that skip the language choice and all hints.
export function config(settings = {}) {
	const all = { MenuLanguage: 'en', VoiceLanguage: 'en', MSAA: 2, CSAA: 2, VisualEffectsQuality: 0, AnisotropyLevel: 1,
		UseGLSL120: 1, ShadowMap: 1, MaxPointLights: 4, ShowFPS: 1, ...settings };
	for (let i = 1; i <= 20; i++)
		all[`HintStatus${i}`] ??= 0;
	const xml = `<?xml version="1.0" encoding="utf-8"?>\n<AstroMenaceSettings>\n${
		Object.entries(all).map(([key, value]) => `<${key} value="${value}"/>`).join('\n')}\n</AstroMenaceSettings>\n`;
	return `if (!sessionStorage.seeded) { sessionStorage.seeded = 1; localStorage.setItem('astromenace.config.xml', ${JSON.stringify(xml)}); }`;
}

export class Page {
	static all = new Set();
	static async open(name, url, { mobile = null, init = '', flags = [] } = {}) {
		const page = new Page();
		page.name = name;
		page.server = url;
		Page.all.add(page);
		page.errors = [];
		page.log = [];
		page.handlers = new Map();
		mkdirSync(PROFILES, { recursive: true });		// not in /tmp, which can be too small for the browser's cache
		page.profile = mkdtempSync(join(PROFILES, 'profile-'));
		page.process = spawn(BROWSER, ['--headless=new', '--ignore-gpu-blocklist', '--enable-gpu',
			'--mute-audio', '--no-first-run', '--autoplay-policy=no-user-gesture-required',
			'--remote-debugging-port=0', `--user-data-dir=${page.profile}`,
			`--window-size=1280,820`, ...flags, 'about:blank'], { stdio: 'ignore' });
		page.exited = new Promise((resolve) => page.process.once('exit', resolve));

		const portFile = join(page.profile, 'DevToolsActivePort');
		for (let i = 0; !existsSync(portFile) || !readFileSync(portFile, 'utf8').includes('\n'); i++) {
			if (i > 150)
				throw new Error("the browser didn't start");
			await sleep(100);
		}
		const port = readFileSync(portFile, 'utf8').split('\n')[0];
		const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
		page.socket = new WebSocket(targets.find((target) => target.type === 'page').webSocketDebuggerUrl);
		await new Promise((resolve, reject) => {
			page.socket.onopen = resolve;
			page.socket.onerror = reject;
		});
		page.pending = new Map();
		page.id = 0;
		page.socket.onmessage = ({ data }) => page.onMessage(JSON.parse(data));

		await Promise.all(['Page', 'Runtime', 'Log', 'Network'].map((domain) => page.send(`${domain}.enable`)));
		if (mobile) {
			await page.send('Emulation.setDeviceMetricsOverride', { ...mobile, deviceScaleFactor: 2, mobile: true,
				screenWidth: mobile.width, screenHeight: mobile.height });
			await page.send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 5 });
		} else {
			await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 720, deviceScaleFactor: 1, mobile: false });
		}
		if (init)
			await page.send('Page.addScriptToEvaluateOnNewDocument', { source: init });
		await page.goto(url);
		return page;
	}

	onMessage(message) {
		if (message.id) {
			const { resolve, reject } = this.pending.get(message.id);
			this.pending.delete(message.id);
			message.error ? reject(new Error(message.error.message)) : resolve(message.result);
			return;
		}
		const { method, params } = message;
		if (method === 'Runtime.consoleAPICalled') {
			const text = params.args.map((arg) => arg.value ?? arg.description ?? '').join(' ');
			this.log.push(text);
			if (params.type === 'error' || /glError|not supported:|INVALID_|GL error|InfoLog[^]*(error|warning)/i.test(text))
				this.errors.push(text);
		} else if (method === 'Runtime.exceptionThrown') {
			const details = params.exceptionDetails;
			this.errors.push(details.exception?.description || details.text);
		} else if (method === 'Log.entryAdded' && (params.entry.level === 'error' || /WebGL|GL_/.test(params.entry.text))) {
			this.errors.push(`${params.entry.text} ${params.entry.url || ''}`);
		}
		this.handlers.get(method)?.(params);
	}

	send(method, params = {}) {
		return new Promise((resolve, reject) => {
			this.pending.set(++this.id, { resolve, reject });
			this.socket.send(JSON.stringify({ id: this.id, method, params }));
		});
	}

	async eval(expression) {
		const { result, exceptionDetails } = await this.send('Runtime.evaluate',
			{ expression, awaitPromise: true, returnByValue: true, userGesture: true });
		if (exceptionDetails)
			throw new Error(exceptionDetails.exception?.description || exceptionDetails.text);
		return result.value;
	}

	async goto(url) {
		const loaded = new Promise((resolve) => this.handlers.set('Page.loadEventFired', resolve));
		await this.send('Page.navigate', { url });
		await loaded;
	}

	async until(what, expression, seconds = 60) {
		for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(100))
			if (await this.eval(expression))
				return;
		await this.screenshot('timeout');
		throw new Error(`timeout: ${what}`);
	}

	async untilLog(pattern, seconds = 60) {
		for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(100))
			if (this.log.some((line) => pattern.test(line)))
				return;
		await this.screenshot('timeout');
		throw new Error(`timeout: ${pattern}`);
	}

	async screenshot(name) {
		const { data } = await this.send('Page.captureScreenshot', { format: 'png' });
		mkdirSync(OUT, { recursive: true });
		const file = join(OUT, `${this.name}-${name}.png`);
		writeFileSync(file, Buffer.from(data, 'base64'));
		return file;
	}

	// Position in the page of a point in the game's 1228x768 (wide) coordinates.
	async point(x, y) {
		const rect = await this.eval(`(() => { const r = document.getElementById('canvas').getBoundingClientRect();
			return [r.x, r.y, r.width, r.height]; })()`);
		return { x: rect[0] + x / 1228 * rect[2], y: rect[1] + y / 768 * rect[3] };
	}

	async click(x, y) {
		const at = await this.point(x, y);
		await this.send('Input.dispatchMouseEvent', { type: 'mouseMoved', ...at });
		await sleep(120);
		await this.send('Input.dispatchMouseEvent', { type: 'mousePressed', button: 'left', clickCount: 1, ...at });
		await sleep(80);
		await this.send('Input.dispatchMouseEvent', { type: 'mouseReleased', button: 'left', clickCount: 1, ...at });
		await sleep(120);
	}

	touch(type, ...touchPoints) {
		return this.send('Input.dispatchTouchEvent', { type, touchPoints });
	}

	async tapAt(at) {
		await this.touch('touchStart', at);
		await sleep(60);
		await this.touch('touchEnd');
		await sleep(150);
	}

	async tap(x, y) {
		await this.tapAt(await this.point(x, y));
	}

	center(id) {
		return this.eval(`(() => { const r = document.getElementById('${id}').getBoundingClientRect();
			return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
	}

	async key(key, code, vk, ms = 80) {
		const params = { key, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk };
		await this.send('Input.dispatchKeyEvent', { type: 'rawKeyDown', ...params });
		await sleep(ms);
		await this.send('Input.dispatchKeyEvent', { type: 'keyUp', ...params });
		await sleep(80);
	}

	async play() {
		await this.eval(`document.getElementById('play').click()`);
		await this.until('game start', `document.body.className.includes('start') === false && !document.body.classList.contains('loading') || document.body.classList.contains('message')`);
		if (await this.eval(`document.body.classList.contains('message')`))
			throw new Error(await this.eval(`document.getElementById('text').textContent`));
	}

	async type(text) {
		for (const key of text) {
			const params = { key, code: `Key${key.toUpperCase()}`, windowsVirtualKeyCode: key.toUpperCase().charCodeAt(0) };
			await this.send('Input.dispatchKeyEvent', { type: 'keyDown', text: key, ...params });
			await sleep(50);
			await this.send('Input.dispatchKeyEvent', { type: 'keyUp', ...params });
			await sleep(50);
		}
	}

	// From the Play button to the main menu.
	async toMenu() {
		await this.play();
		await sleep(300);
		await this.key('a', 'KeyA', 65);		// skip the logo
		await this.untilLog(/XML file: script\/menu/);
		await sleep(2000);
	}

	async close() {
		Page.all.delete(this);
		await this.send('Browser.close').catch(() => {});
		await Promise.race([this.exited, sleep(5000)]);
		this.process.kill();
		rmSync(this.profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
	}
}


// ---------------------------------------------------------------- Scenarios

function check(what, condition) {
	if (!condition)
		throw new Error(`failed: ${what}`);
}

const has = (page, name) => page.eval(`document.body.classList.contains('${name}')`);
const saved = (page) => page.eval(`Object.keys(localStorage).filter((key) => key.startsWith('astromenace.')).sort().join()`);
const setting = (page, name) => page.eval(`localStorage.getItem('astromenace.config.xml')?.match(/<${name} value="([^"]*)"/)?.[1]`);
const PHONE = { width: 844, height: 390 };
const PHONE_PORTRAIT = { width: 390, height: 844 };

// From the main menu to the first mission, with a new pilot.
async function toMission(page, enterName, press) {
	await press(614, 196);				// START GAME
	await sleep(1200);
	await enterName();
	await sleep(200);
	await press(922, 240);				// Create
	await sleep(300);
	await page.screenshot('profile');
	await press(780, 700);				// MISSION LIST
	await sleep(1200);
	await press(780, 700);				// NEXT
	await sleep(1200);
	await press(1035, 700);				// START
	await page.until('mission start', `document.body.classList.contains('game')`, 20);
	await sleep(2500);
}

const SCENARIOS = {
	// First visit with mouse and keyboard, up to quitting the game.
	async desktop(server) {
		const page = await Page.open('desktop', server.url);
		const click = (x, y) => page.click(x, y);
		const text = await page.eval(`document.getElementById('start').innerText`);
		for (const part of ['Play', 'MB download', 'Move: mouse or arrow keys', 'Escape', 'Viewizard', 'GPL-3.0-or-later', 'CC BY-SA 4.0'])
			check(`start screen says "${part}"`, text.includes(part));
		for (const link of await page.eval(`[...document.querySelectorAll('#start a')].map((a) => a.getAttribute('href')).filter((a) => !a.startsWith('http'))`))
			check(`link ${link}`, (await fetch(server.url + link)).ok);
		await page.toMenu();
		await sleep(500);
		await page.screenshot('language');
		await click(614, 470);				// OK in the language dialog
		await sleep(700);
		await page.screenshot('menu');
		await page.eval(`localStorage.length`);
		await click(614, 196);
		await sleep(1200);
		await click(911, 634);				// CLOSE the hint
		await sleep(600);
		await click(463, 700);				// MAIN MENU
		await sleep(1200);
		await click(614, 700);				// QUIT
		await sleep(700);
		await page.screenshot('quit');
		await click(520, 462);				// YES
		await page.until('end screen', `document.body.classList.contains('message')`, 10);
		check('end screen text', (await page.eval(`document.getElementById('text').textContent`)) === 'Thanks for playing!');
		await page.screenshot('end');
		return page;
	},

	async mission(server) {
		const page = await Page.open('mission', server.url, { init: config() });
		await page.toMenu();
		await toMission(page, () => page.type('Ada'), (x, y) => page.click(x, y));
		check('mouse is locked in a mission', await page.eval(`document.pointerLockElement === document.getElementById('canvas')`));
		await page.screenshot('start');
		await page.key('ArrowLeft', 'ArrowLeft', 37, 1200);
		await page.screenshot('left');
		const at = await page.point(614, 384);
		await page.send('Input.dispatchMouseEvent', { type: 'mousePressed', button: 'left', clickCount: 1, ...at });
		await sleep(700);
		await page.screenshot('fire');
		await page.send('Input.dispatchMouseEvent', { type: 'mouseReleased', button: 'left', clickCount: 1, ...at });
		await page.eval(`document.exitPointerLock()`);		// (what the browser does with Escape)
		await page.until('menu', `!document.body.classList.contains('game')`, 5);
		await sleep(700);
		await page.screenshot('menu');
		await page.key('Escape', 'Escape', 27);
		await page.until('back in the mission', `document.body.classList.contains('game')`, 5);
		await sleep(2000);
		await page.screenshot('resumed');

		// A hidden tab pauses the game and saves.
		await page.eval(`Object.defineProperty(document, 'hidden', { value: true, configurable: true });
			document.dispatchEvent(new Event('visibilitychange'))`);
		await sleep(500);
		await page.eval(`Object.defineProperty(document, 'hidden', { value: false, configurable: true });
			document.dispatchEvent(new Event('visibilitychange'))`);
		await sleep(700);
		check('paused after the tab was hidden', !(await has(page, 'game')));
		check('saved after the tab was hidden', (await saved(page)).includes('PilotProfiles'));
		await page.screenshot('hidden');
		return page;
	},

	// A made-up gamepad: the browser can't emulate one.
	async gamepad(server) {
		const page = await Page.open('gamepad', server.url, { init: `${config()}
			const pad = { id: 'Test pad', index: 0, connected: true, mapping: 'standard', timestamp: 1, axes: [0, 0, 0, 0],
				buttons: Array.from({ length: 17 }, () => ({ pressed: false, touched: false, value: 0 })) };
			let connected = false;
			Object.defineProperty(navigator, 'getGamepads', { value: () => connected ? [pad] : [] });
			window.setPad = (x, y, fire) => {
				pad.axes = [x, y, 0, 0];
				pad.buttons[0] = { pressed: fire, touched: fire, value: +fire };
				pad.timestamp++;
				if (!connected) {
					connected = true;
					window.dispatchEvent(Object.assign(new Event('gamepadconnected'), { gamepad: pad }));
				}
			};` });
		await page.toMenu();
		await page.eval('setPad(0, 0, false)');			// connected late, as real ones are
		await page.untilLog(/Opened Joystick/, 5);
		await toMission(page, () => page.type('Kim'), (x, y) => page.click(x, y));
		await page.screenshot('start');
		await page.eval('setPad(-1, 0, true)');
		await sleep(1200);
		await page.screenshot('left');
		await page.eval('setPad(0, 0, false)');
		return page;
	},

	async phone(server) {
		return phone(server, 'phone', PHONE);
	},

	async portrait(server) {
		return phone(server, 'portrait', PHONE_PORTRAIT);
	},

	// Settings and pilots survive a reload, and the data comes from the cache.
	async storage(server) {
		const page = await Page.open('storage', server.url, { init: config({ MusicVolume: 7 }) });
		await page.eval(`document.getElementById('resolution').value = '960x540';
			document.getElementById('resolution').dispatchEvent(new Event('change'))`);
		await page.toMenu();
		check('chosen resolution', await page.eval(`document.getElementById('canvas').width === 960 && document.getElementById('canvas').height === 540`));
		await page.click(614, 196);
		await sleep(1200);
		await page.type('Bob');
		await page.click(922, 240);
		await sleep(300);
		await page.click(463, 700);			// MAIN MENU
		await sleep(1200);
		await page.click(614, 396);			// OPTIONS
		await sleep(1200);
		await page.screenshot('options');
		await page.click(604, 76);			// Music Volume: Decrease
		await sleep(300);
		await page.screenshot('changed');
		await page.log.splice(0);
		await page.goto(server.url);			// pagehide saves
		check('setting is saved', (await setting(page, 'MusicVolume')) === '6');
		check('resolution is saved', (await page.eval(`document.getElementById('resolution').value`)) === '960x540');
		await page.toMenu();
		await page.click(614, 196);
		await sleep(1200);
		await page.screenshot('reloaded');		// there's Bob (or his mission list, right away)
		check('data comes from the cache', server.state.requests.filter((path) => path === '/gamedata.vfs.gz').length === 1);
		return page;
	},

	// Everything works without storage, just nothing is saved. And a failed download can be repeated.
	async blocked(server) {
		server.state.failData = 1;
		const page = await Page.open('blocked', server.url, { init: `
			for (const name of ['localStorage', 'caches'])
				Object.defineProperty(window, name, { get() { throw new DOMException('denied', 'SecurityError'); } });` });
		await page.eval(`document.getElementById('play').click()`);
		await page.until('error message', `document.body.classList.contains('message')`, 10);
		await page.screenshot('failed');
		check('retry button', (await page.eval(`document.getElementById('retry').textContent`)) === 'Retry');
		await page.eval(`document.getElementById('retry').click()`);
		await page.until('game start', `!document.body.classList.contains('loading')`);
		await sleep(300);
		await page.key('a', 'KeyA', 65);
		await page.untilLog(/XML file: script\/menu/);
		await sleep(2000);
		await page.screenshot('menu');
		check('one warning only', page.log.filter((line) => /progress will be lost/.test(line)).length === 1);
		page.errors = page.errors.filter((error) => !/503/.test(error));	// that's the failed download
		return page;
	},

	async old(server) {
		const page = await Page.open('old', server.url, { init: `
			const original = HTMLCanvasElement.prototype.getContext;
			HTMLCanvasElement.prototype.getContext = function (type, ...args) {
				return type === 'webgl2' ? null : original.call(this, type, ...args); };` });
		await page.eval(`document.getElementById('play').click()`);
		await page.until('message', `document.body.classList.contains('message')`, 10);
		check('message', /too old/.test(await page.eval(`document.getElementById('text').textContent`)));
		check('nothing is downloaded', !server.state.requests.includes('/gamedata.vfs.gz'));
		return page;
	},
};

async function phone(server, name, size) {
	const page = await Page.open(name, server.url, { mobile: size, init: config({ MSAA: 0, CSAA: 0, ShadowMap: 0, MaxPointLights: 3, VisualEffectsQuality: 1 }) });
	const tap = (x, y) => page.tap(x, y);
	await page.screenshot('start');
	check('touch help', (await page.eval(`document.getElementById('start').innerText`)).includes('drag a finger'));
	await page.tapAt(await page.center('play'));
	await page.until('game start', `document.body.classList.contains('touch') && !document.body.classList.contains('loading')`);
	await sleep(300);
	await tap(614, 384);					// skip the logo
	await page.untilLog(/XML file: script\/menu/);
	await sleep(2000);
	await page.screenshot('menu');

	await toMission(page, async () => {
		await tap(400, 240);				// opens the text field
		await page.until('text field', `document.body.classList.contains('name')`, 5);
		await page.screenshot('name');
		await page.send('Input.insertText', { text: 'Zoë' });
		await page.eval(`document.querySelector('#name button').click()`);
	}, tap);
	check('touch keys are shown', await page.eval(`getComputedStyle(document.getElementById('fire')).display !== 'none'`));
	await page.screenshot('mission');

	const held = () => page.eval(`[...document.querySelectorAll('.held')].map((key) => key.id).sort().join()`);
	const [corner, left, fire, pause] = await Promise.all(['upleft', 'left', 'fire', 'pause'].map((id) => page.center(id)));
	await page.touch('touchStart', { ...left, id: 1 });
	await sleep(700);
	check('left is held', (await held()) === 'left');
	await page.touch('touchMove', { ...corner, id: 1 });
	check('sliding to a corner holds two keys', (await held()) === 'left,up');
	await page.touch('touchStart', { ...corner, id: 1 }, { ...fire, id: 2 });
	await sleep(700);
	check('two fingers', (await held()) === 'fire,left,up');
	await page.screenshot('keys');
	await page.touch('touchEnd');
	await sleep(100);
	check('all keys are released', (await held()) === '');

	const from = await page.point(614, 300);
	await page.touch('touchStart', from);
	for (let i = 1; i <= 12; i++) {
		await page.touch('touchMove', { x: from.x + i * 12, y: from.y });
		await sleep(30);
	}
	await page.touch('touchEnd');
	await sleep(500);
	await page.screenshot('dragged');

	await page.tapAt(pause);
	await page.until('game menu', `!document.body.classList.contains('game')`, 5);
	await sleep(700);
	await page.screenshot('paused');
	return page;
}

async function run(name) {
	const server = await serve();
	let page;
	const started = Date.now();
	try {
		page = await SCENARIOS[name](server);
		check(`no errors in the console, but got:\n${[...new Set(page.errors)].slice(0, 5).join('\n')}`, !page.errors.length);
		console.log(`ok      ${name} (${((Date.now() - started) / 1000).toFixed(0)} s)`);
		return true;
	} catch (error) {
		console.log(`FAILED  ${name}: ${error.message}`);
		return false;
	} finally {
		await Promise.all([...Page.all].filter((other) => other.server === server.url).map((other) => other.close()));
		server.close();
	}
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
	const names = process.argv.length > 2 ? process.argv.slice(2) : Object.keys(SCENARIOS);
	const results = await Promise.all(names.map(run));
	process.exit(results.every(Boolean) ? 0 : 1);
}
