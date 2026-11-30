(function() {
  const canvas = document.getElementById("rfCanvas");
  if (!canvas) return;
  const ctx = canvas.getContext("2d");
  let width = canvas.width = canvas.offsetWidth;
  let height = canvas.height = canvas.offsetHeight;

  window.addEventListener("resize", () => {
    width = canvas.width = canvas.offsetWidth;
    height = canvas.height = canvas.offsetHeight;
  });

  const packets = [];
  let animation = null;

  function addPacket(type) {
    packets.push({
      x: 20,
      y: type === "mc" ? height * 0.35 : height * 0.65,
      type: type,
      color: type === "mc" ? "#10b981" : "#00f2fe",
      speed: 3.5 + Math.random(),
      size: 6,
      label: type === "mc" ? "MC [0x12]" : "MT [0x2B]"
    });
    if (animation === null) animation = requestAnimationFrame(draw);
  }

  document.getElementById("btnEmitMC")?.addEventListener("click", () => addPacket("mc"));
  document.getElementById("btnEmitMT")?.addEventListener("click", () => addPacket("mt"));
  document.getElementById("btnEmitBoth")?.addEventListener("click", () => {
    addPacket("mc");
    setTimeout(() => addPacket("mt"), 150);
  });

  function draw() {
    ctx.fillStyle = "#03060c";
    ctx.fillRect(0, 0, width, height);

    // Center chip (SX126x Transceiver)
    const chipX = width * 0.75;
    const chipY = height * 0.5;
    ctx.fillStyle = "#111a30";
    ctx.strokeStyle = "#00f2fe";
    ctx.lineWidth = 2;
    ctx.strokeRect(chipX - 45, chipY - 35, 90, 70);
    ctx.fillRect(chipX - 45, chipY - 35, 90, 70);

    ctx.fillStyle = "#f8fafc";
    ctx.font = "bold 11px JetBrains Mono, monospace";
    ctx.textAlign = "center";
    ctx.fillText("SX1262", chipX, chipY - 8);
    ctx.fillStyle = "#00f2fe";
    ctx.font = "10px JetBrains Mono, monospace";
    ctx.fillText("0x14B4", chipX, chipY + 12);

    // RF Antenna on left
    ctx.strokeStyle = "rgba(255,255,255,0.15)";
    ctx.beginPath();
    ctx.moveTo(30, 20);
    ctx.lineTo(30, height - 20);
    ctx.stroke();

    // Animate and draw packets
    for (let i = packets.length - 1; i >= 0; i--) {
      const p = packets[i];
      p.x += p.speed;

      // Draw wave pulse
      ctx.beginPath();
      ctx.arc(p.x, p.y, p.size, 0, Math.PI * 2);
      ctx.fillStyle = p.color;
      ctx.shadowColor = p.color;
      ctx.shadowBlur = 12;
      ctx.fill();
      ctx.shadowBlur = 0;

      ctx.fillStyle = "#ffffff";
      ctx.font = "9px JetBrains Mono, monospace";
      ctx.fillText(p.label, p.x, p.y - 10);

      // Reached chip
      if (p.x >= chipX - 40) {
        packets.splice(i, 1);
      }
    }

    animation = packets.length ? requestAnimationFrame(draw) : null;
  }

  draw();
})();
