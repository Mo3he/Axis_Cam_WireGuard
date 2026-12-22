/* Light or dark: what was chosen with the button, else what the browser asks for.
 * The choice is kept under the same name as Event Engine's, so it goes for both. */
(function () {
  'use strict';
  const root = document.documentElement;
  let chosen = null;
  try { chosen = localStorage.getItem('theme'); } catch (e) { /* storage is blocked */ }
  const dark = matchMedia('(prefers-color-scheme: dark)');
  const set = (theme) => {
    root.dataset.theme = theme;
    const button = document.getElementById('theme');
    if (button) button.textContent = theme === 'dark' ? '\u2600' : '\u263e';
  };
  const show = () => set(chosen === 'dark' || chosen === 'light' ? chosen : dark.matches ? 'dark' : 'light');
  show();
  dark.addEventListener('change', show);
  document.addEventListener('DOMContentLoaded', () => {
    show();
    document.getElementById('theme').onclick = () => {
      chosen = root.dataset.theme === 'dark' ? 'light' : 'dark';
      try { localStorage.setItem('theme', chosen); } catch (e) { /* for this page only */ }
      show();
    };
  });
})();

/* The menu: each entry shows one <section class="view"> of the page. The address
 * keeps it (index.html#log), so reload, back and links work. */
document.addEventListener('DOMContentLoaded', () => {
  'use strict';
  const views = [...document.querySelectorAll('.view')];
  const links = [...document.querySelectorAll('nav a[href^="#"]')];
  const show = () => {
    const wanted = views.find((view) => '#' + view.dataset.view === location.hash) || views[0];
    views.forEach((view) => { view.hidden = view !== wanted; });
    links.forEach((link) => {
      const on = link.hash === '#' + wanted.dataset.view;
      link.classList.toggle('active', on);
      if (on) link.setAttribute('aria-current', 'page'); else link.removeAttribute('aria-current');
    });
    scrollTo(0, 0);
    wanted.dispatchEvent(new Event('viewshown'));
  };
  addEventListener('hashchange', show);
  show();
});
