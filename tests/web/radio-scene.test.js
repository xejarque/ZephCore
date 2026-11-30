const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

const script = fs.readFileSync(path.join(__dirname, "../../custom_builder_web/js/radio-scene.js"), "utf8");

function startScene(reduced) {
	const noop = () => {};
	const points = [];
	const context = {
		beginPath: noop, fill: noop, moveTo: noop, quadraticCurveTo: noop, setTransform: noop, stroke: noop,
		clearRect: () => { points.length = 0; },
		arc: (x, y) => { points.push({ x, y }); }
	};
	const elements = {
		sceneCanvas: { clientWidth: 800, clientHeight: 500, getContext: () => context },
		sceneControls: { querySelectorAll: () => [] },
		scenePhase: { textContent: "" },
		scenePlayback: { addEventListener: noop, setAttribute: noop }
	};
	class Observer {
		observe() {}
	}
	let frame;
	vm.runInNewContext(script, {
		document: { getElementById: (id) => elements[id], addEventListener: noop, hidden: false },
		window: { ZephtaSite: { t: (spanish) => spanish } },
		devicePixelRatio: 1,
		matchMedia: () => ({ matches: reduced, addEventListener: noop }),
		IntersectionObserver: Observer,
		ResizeObserver: Observer,
		requestAnimationFrame: (callback) => { frame = callback; return 1; },
		cancelAnimationFrame: () => { frame = null; }
	});

	return (now, phase) => {
		assert.equal(typeof frame, "function", "the scene should play without a click");
		frame(now);
		assert.equal(elements.scenePhase.textContent, phase);
		return points.at(-1).x;
	};
}

test("autoplay shows a packet travelling along both legs with either motion preference", () => {
	for (const reduced of [false, true]) {
		const frame = startScene(reduced);
		const start = frame(0, "Recibe · MeshCore");
		const inbound = frame(800, "Recibe · MeshCore");
		assert.ok(inbound > start);
		const relayStart = frame(2500, "Retransmite · MeshCore");
		const outbound = frame(3400, "Retransmite · MeshCore");
		assert.ok(outbound < relayStart);
	}
});
