(() => {
	const siteScript = document.currentScript;
	const siteRoot = new URL("../", siteScript.src);
	const page = new URL(location.href);
	const requestedLanguage = page.searchParams.get("lang");
	const language = requestedLanguage === "en" ? "en" : "es";
	const t = (es, en = es) => language === "en" ? en : es;

	function siteLink(path) {
		const url = new URL(path, siteRoot);
		if (language === "en") url.searchParams.set("lang", "en");
		return url.href;
	}

	window.ZephtaSite = { t, siteLink };
	document.documentElement.lang = language;

	document.addEventListener("DOMContentLoaded", () => {
		const paths = [
			["index.html", t("Inicio", "Home")],
			["index.html#caracteristicas", t("Características", "Features")],
			["flasher.html", t("Instalar", "Install")],
			["builder.html", t("Configurar", "Configure")],
			["docs/index.html", t("Ayuda", "Help")],
		];
		const current = page.pathname.slice(siteRoot.pathname.length) || "index.html";
		const section = current.startsWith("docs/") ? "docs/index.html" : current;
		const currentSection = () => section === "index.html" && location.hash === "#caracteristicas"
			? "index.html#caracteristicas" : section;
		const alternate = new URL(page);
		if (language === "en") alternate.searchParams.delete("lang");
		else alternate.searchParams.set("lang", "en");

		const header = document.querySelector("[data-site-header]");
		if (header) {
			header.classList.add("beta-header");
			header.innerHTML = `
				<a class="skip-link" href="#main">${t("Saltar al contenido", "Skip to content")}</a>
				<nav class="nav-content" aria-label="${t("Navegación principal", "Main navigation")}">
					<a class="brand-logo" href="${siteLink("index.html")}">
						<img src="${new URL("assets/zephtacore-mark.png", siteRoot).href}" alt="" width="32" height="32">ZephtaCore
					</a>
					<ul class="nav-center">${paths.map(([path, title]) =>
						`<li><a href="${siteLink(path)}"${path === currentSection() ? ' aria-current="page"' : ""}>${title}</a></li>`).join("")}
					</ul>
					<div class="nav-actions">
						<a class="language-toggle" ${language === "es" ? 'lang="en"' : 'lang="es"'}></a>
						<button class="theme-icon-btn" type="button" aria-label="${t("Cambiar tema", "Change theme")}"></button>
					</div>
				</nav>`;
			const toggle = header.querySelector(".language-toggle");
			toggle.href = alternate;
			toggle.textContent = t("EN", "ES");
			toggle.setAttribute("aria-label", t("English", "Español"));
			window.addEventListener("hashchange", () => {
				for (const link of header.querySelectorAll(".nav-center a")) {
					if (link.href === siteLink(currentSection())) link.setAttribute("aria-current", "page");
					else link.removeAttribute("aria-current");
				}
				const nextLanguage = new URL(toggle.href);
				nextLanguage.hash = location.hash;
				toggle.href = nextLanguage;
			});
		}

		const footer = document.querySelector("[data-site-footer]");
		if (footer) {
			const repo = "https://github.com/xejarque/ZephtaCore";
			footer.innerHTML = `<strong>ZephtaCore</strong>
				<a href="${repo}">GitHub</a>
				<a href="${repo}/releases">${t("Versiones", "Releases")}</a>
				<a href="${repo}/issues/new/choose">${t("Reportar un fallo", "Report an issue")}</a>`;
		}

		if (language !== "en") return;
		for (const element of document.querySelectorAll("[data-en]")) {
			element.textContent = element.dataset.en;
		}
		for (const element of document.querySelectorAll("[data-en-placeholder]")) {
			element.placeholder = element.dataset.enPlaceholder;
		}
		for (const anchor of document.querySelectorAll("a[href]")) {
			if (anchor.matches(".language-toggle")) continue;
			const destination = new URL(anchor.href);
			if (destination.origin === siteRoot.origin &&
				destination.pathname.startsWith(siteRoot.pathname) &&
				(destination.pathname.endsWith(".html") || destination.pathname.endsWith("/"))) {
				destination.searchParams.set("lang", "en");
				anchor.href = destination;
			}
		}
	});
})();
