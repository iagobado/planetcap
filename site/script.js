(() => {
  'use strict';

  const STORAGE_KEY = 'planetcap-theme';
  const root = document.documentElement;
  const themeToggle = document.getElementById('theme-toggle');

  // --- Tema Dark / NightRed (misma filosofía que la app) ---
  function applyTheme(theme) {
    const value = theme === 'nightred' ? 'nightred' : 'dark';
    root.setAttribute('data-theme', value);
    if (!themeToggle) return;
    themeToggle.setAttribute('aria-pressed', String(value === 'nightred'));
    const dark = themeToggle.querySelector('[data-theme-label="dark"]');
    const red = themeToggle.querySelector('[data-theme-label="nightred"]');
    if (dark && red) {
      dark.classList.toggle('is-active', value === 'dark');
      red.classList.toggle('is-active', value === 'nightred');
    }
  }

  let saved = 'dark';
  try {
    saved = localStorage.getItem(STORAGE_KEY) || 'dark';
  } catch (_) { /* almacenamiento no disponible */ }
  applyTheme(saved);

  if (themeToggle) {
    themeToggle.addEventListener('click', () => {
      const next = root.getAttribute('data-theme') === 'nightred' ? 'dark' : 'nightred';
      applyTheme(next);
      try {
        localStorage.setItem(STORAGE_KEY, next);
      } catch (_) { /* ignorar */ }
    });
  }

  // --- Scroll suave para enlaces internos ---
  document.querySelectorAll('a[href^="#"]').forEach((link) => {
    link.addEventListener('click', (event) => {
      const id = link.getAttribute('href');
      if (!id || id === '#') return;
      const target = document.querySelector(id);
      if (!target) return;
      event.preventDefault();
      target.scrollIntoView({ behavior: 'smooth', block: 'start' });
      if (history.replaceState) history.replaceState(null, '', id);
    });
  });

  // --- Fade-in al hacer scroll con IntersectionObserver ---
  const revealEls = document.querySelectorAll('.reveal');
  if ('IntersectionObserver' in window && revealEls.length) {
    const io = new IntersectionObserver((entries, observer) => {
      entries.forEach((entry) => {
        if (entry.isIntersecting) {
          entry.target.classList.add('is-visible');
          observer.unobserve(entry.target);
        }
      });
    }, { threshold: 0.15, rootMargin: '0px 0px -40px 0px' });
    revealEls.forEach((el) => io.observe(el));
  } else {
    revealEls.forEach((el) => el.classList.add('is-visible'));
  }

  // --- Botón Copiar del bloque Quick Start ---
  const copyBtn = document.getElementById('copy-quickstart');
  const codeEl = document.getElementById('quickstart-code');
  if (copyBtn && codeEl) {
    const original = copyBtn.textContent;
    copyBtn.addEventListener('click', async () => {
      const text = codeEl.innerText.trim();
      let ok = false;
      try {
        if (navigator.clipboard && window.isSecureContext) {
          await navigator.clipboard.writeText(text);
          ok = true;
        }
      } catch (_) { /* caer al fallback */ }
      if (!ok) {
        try {
          const ta = document.createElement('textarea');
          ta.value = text;
          ta.setAttribute('readonly', '');
          ta.style.position = 'fixed';
          ta.style.opacity = '0';
          document.body.appendChild(ta);
          ta.select();
          ok = document.execCommand('copy');
          document.body.removeChild(ta);
        } catch (_) { /* ignorar */ }
      }
      copyBtn.textContent = ok ? 'Copiado ✓' : 'Error al copiar';
      copyBtn.classList.toggle('is-copied', ok);
      window.setTimeout(() => {
        copyBtn.textContent = original;
        copyBtn.classList.remove('is-copied');
      }, 1800);
    });
  }

  // --- Año dinámico en el footer ---
  const yearEl = document.getElementById('year');
  if (yearEl) yearEl.textContent = String(new Date().getFullYear());
})();
