// SPROUT web: small page touches on top of the 3D scene (js/main.js).
// The page text does not move (the user's choice, 2026-12-12): only the top bar's SPROUT scrolls back to the top.
(function () {
  'use strict';
  var root = document.documentElement;

  // ---- the cards span the whole screen width, with the same margin on both sides as the text column's left edge.
  // (They sit in #content so their text keeps the column's size; js/main.js still measures only the column.)
  var content = document.getElementById('content');
  function fitCards() {
    if (!content) return;
    var left = content.getBoundingClientRect().left + (parseFloat(getComputedStyle(content).paddingLeft) || 0);
    var w = root.clientWidth - 2 * left;
    root.style.setProperty('--card-w', Math.max(0, Math.round(w)) + 'px');
  }
  fitCards();
  window.addEventListener('resize', fitCards);
  if (typeof ResizeObserver === 'function' && content) new ResizeObserver(fitCards).observe(content);
  if (typeof MutationObserver === 'function') {
    new MutationObserver(fitCards).observe(root, { attributes: true, attributeFilter: ['data-text'] });
  }
  var mark = document.getElementById('to-top-mark');
  if (mark) mark.addEventListener('click', function (e) {
    e.preventDefault();
    var calm = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    window.scrollTo({ top: 0, behavior: calm ? 'auto' : 'smooth' });
  });
})();
