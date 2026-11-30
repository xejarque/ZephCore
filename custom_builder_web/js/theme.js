/**
 * Zephtacore Theme Controller - Dark Mode by Default
 */
(function () {
  const THEME_KEY = "zephtacore_theme";

  const SUN_SVG = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="5"></circle><line x1="12" y1="1" x2="12" y2="3"></line><line x1="12" y1="21" x2="12" y2="23"></line><line x1="4.22" y1="4.22" x2="5.64" y2="5.64"></line><line x1="18.36" y1="18.36" x2="19.78" y2="19.78"></line><line x1="1" y1="12" x2="3" y2="12"></line><line x1="21" y1="12" x2="23" y2="12"></line><line x1="4.22" y1="19.78" x2="5.64" y2="18.36"></line><line x1="18.36" y1="5.64" x2="19.78" y2="4.22"></line></svg>`;

  const MOON_SVG = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M21 12.79A9 9 0 1 1 11.21 3 7 7 0 0 0 21 12.79z"></path></svg>`;

  function getPreferredTheme() {
    const saved = localStorage.getItem(THEME_KEY);
    // Dark mode is explicitly default
    if (saved === "light") return "light";
    return "dark";
  }

  function applyTheme(theme) {
    document.documentElement.setAttribute("data-theme", theme);
    localStorage.setItem(THEME_KEY, theme);
    updateToggleButtons(theme);
  }

  function updateToggleButtons(theme) {
    const buttons = document.querySelectorAll(".theme-icon-btn, .theme-toggle-btn");
    buttons.forEach((btn) => {
      btn.innerHTML = theme === "dark" ? SUN_SVG : MOON_SVG;
      const label = window.ZephtaSite.t(
        theme === "dark" ? "Cambiar a tema claro" : "Cambiar a tema oscuro",
        theme === "dark" ? "Switch to light theme" : "Switch to dark theme"
      );
      btn.setAttribute("title", label);
      btn.setAttribute("aria-label", label);
    });
  }

  // Pre-apply theme immediately
  applyTheme(getPreferredTheme());

  document.addEventListener("DOMContentLoaded", () => {
    updateToggleButtons(document.documentElement.getAttribute("data-theme") || "dark");

    document.querySelectorAll(".theme-icon-btn, .theme-toggle-btn").forEach((btn) => {
      btn.addEventListener("click", () => {
        const current = document.documentElement.getAttribute("data-theme") || "dark";
        const next = current === "dark" ? "light" : "dark";
        applyTheme(next);
      });
    });
  });
})();
