(() => {
	const canvas = document.getElementById("sceneCanvas");
	const context = canvas.getContext("2d");
	if (!context) return;

	const { t } = window.ZephtaSite;
	const controls = document.getElementById("sceneControls");
	const playback = document.getElementById("scenePlayback");
	const phase = document.getElementById("scenePhase");
	const hub = [.504, .595];
	const networks = [
		{
			id: "meshcore",
			name: "MeshCore",
			color: "#7ff3de",
			inbound: [[.16, .35], [.30, .32], hub],
			outbound: [hub, [.43, .21], [.31, .19]]
		},
		{
			id: "meshtastic",
			name: "Meshtastic",
			color: "#ffd38a",
			inbound: [[.84, .35], [.70, .32], hub],
			outbound: [hub, [.57, .21], [.69, .19]]
		}
	];
	const cycleMs = 4200;
	const reduceMotion = matchMedia("(prefers-reduced-motion: reduce)");
	let paused = false;
	let mode = "both";
	let visible = true;
	let frame = null;
	let previous = null;
	let elapsed = 0;
	let frameWidth = 0;
	let frameHeight = 0;

	function dot([x, y], radius, color, opacity = 1) {
		context.globalAlpha = opacity;
		context.fillStyle = color;
		context.beginPath();
		context.arc(x * frameWidth, y * frameHeight, radius, 0, Math.PI * 2);
		context.fill();
	}

	function line([from, control, to], color) {
		context.globalAlpha = .66;
		context.strokeStyle = color;
		context.lineWidth = 1.4;
		context.beginPath();
		context.moveTo(from[0] * frameWidth, from[1] * frameHeight);
		context.quadraticCurveTo(control[0] * frameWidth, control[1] * frameHeight, to[0] * frameWidth, to[1] * frameHeight);
		context.stroke();
	}

	function pointOnLine([from, control, to], fraction) {
		const start = 1 - fraction;
		return from.map((coord, axis) =>
			start * start * coord + 2 * start * fraction * control[axis] + fraction * fraction * to[axis]);
	}

	function packet(path, fraction, color) {
		const position = pointOnLine(path, fraction);
		if (reduceMotion.matches) {
			dot(position, 4.3, color);
			return;
		}

		context.shadowColor = color;
		context.shadowBlur = 8;
		for (let step = 12; step >= 1; step--) {
			const position = fraction - step * .012;
			if (position >= 0) dot(pointOnLine(path, position), 2, color, 1 - step / 15);
		}
		context.shadowBlur = 18;
		dot(position, 4.3, color);
		context.shadowBlur = 0;
		dot(position, 1.7, "#ffffff");
	}

	function paint() {
		if (!frameWidth || !frameHeight) return;
		context.clearRect(0, 0, frameWidth, frameHeight);
		const selected = mode === "both" ? networks : networks.filter(({ id }) => id === mode);
		for (const { inbound, outbound, color } of selected) {
			line(inbound, color);
			line(outbound, color);
			dot(inbound[0], 4.1, color);
			dot(outbound[2], 3.5, color);
		}

		const sequence = Math.floor(elapsed / cycleMs);
		const current = selected[sequence % selected.length];
		const progress = (elapsed % cycleMs) / cycleMs;
		dot(hub, 9, current.color, .24);
		dot(hub, 4.5, "#ffffff");
		if (paused) {
			phase.textContent = t("Rutas de retransmisión", "Relay paths");
			return;
		}

		let stage;
		if (progress < .42) {
			stage = t("Recibe", "Receiving");
			packet(current.inbound, progress / .42, current.color);
		} else if (progress < .56) {
			stage = t("Procesa", "Processing");
			if (reduceMotion.matches) {
				dot(hub, 7, current.color);
			} else {
				const pulse = (progress - .42) / .14;
				context.globalAlpha = 1 - pulse;
				context.strokeStyle = current.color;
				context.lineWidth = 2;
				context.beginPath();
				context.arc(hub[0] * frameWidth, hub[1] * frameHeight, 9 + 35 * pulse, 0, 2 * Math.PI);
				context.stroke();
			}
		} else {
			stage = t("Retransmite", "Relaying");
			packet(current.outbound, Math.min((progress - .56) / .38, 1), current.color);
		}
		const label = `${stage} · ${current.name}`;
		if (phase.textContent !== label) phase.textContent = label;
	}

	function resize() {
		frameWidth = canvas.clientWidth;
		frameHeight = canvas.clientHeight;
		const scale = Math.min(devicePixelRatio || 1, 2);
		canvas.width = Math.round(frameWidth * scale);
		canvas.height = Math.round(frameHeight * scale);
		context.setTransform(scale, 0, 0, scale, 0, 0);
		paint();
	}

	function animate(now) {
		elapsed += previous === null ? 0 : now - previous;
		previous = now;
		paint();
		frame = requestAnimationFrame(animate);
	}

	function updatePlayback() {
		if (frame !== null) cancelAnimationFrame(frame);
		frame = null;
		previous = null;
		playback.textContent = paused ? t("Reproducir", "Play") : t("Pausar", "Pause");
		playback.setAttribute("aria-label", paused ? t("Reproducir animación", "Play animation") : t("Pausar animación", "Pause animation"));
		if (!paused && visible && !document.hidden) frame = requestAnimationFrame(animate);
		paint();
	}

	const networkButtons = [...controls.querySelectorAll("[data-network]")];
	for (const button of networkButtons) {
		button.addEventListener("click", () => {
			mode = button.dataset.network;
			elapsed = 0;
			for (const item of networkButtons) item.setAttribute("aria-pressed", String(item === button));
			paint();
		});
	}
	playback.addEventListener("click", () => {
		paused = !paused;
		updatePlayback();
	});
	reduceMotion.addEventListener("change", updatePlayback);
	document.addEventListener("visibilitychange", updatePlayback);
	new IntersectionObserver(([entry]) => {
		visible = entry.isIntersecting;
		updatePlayback();
	}).observe(canvas);
	new ResizeObserver(resize).observe(canvas);

	controls.hidden = false;
	playback.hidden = false;
	resize();
	updatePlayback();
})();
