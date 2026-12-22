/* Offline runtime for the small subset of Claude canvas used by CELLO. */
(() => {
  'use strict';
  const pages = JSON.parse(document.getElementById('pages').textContent);
  const app = document.getElementById('app');
  const style = document.getElementById('page-style');
  const names = Object.keys(pages);
  let currentName = null;
  let component = null;
  let handlers = [];

  const keyOf = (expression) => (expression || '').match(/^{{\s*([^}]+?)\s*}}$/)?.[1];
  const resolve = (key, scope) => key.split('.').reduce((value, part) => value?.[part], scope);
  const interpolate = (value, scope) => value.replace(/{{\s*([^}]+?)\s*}}/g, (_, key) => {
    const result = resolve(key, scope);
    return result == null ? '' : String(result);
  });
  const escapeHtml = (value) => String(value).replace(/[&<>"']/g, (char) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
  })[char]);

  function html(node, scope) {
    if (typeof node === 'string') {
      return node.includes('{{') ? escapeHtml(interpolate(node, scope)) : node;
    }
    const attrs = Object.fromEntries(node.a);
    if (node.t === 'sc-if') {
      return resolve(keyOf(attrs.value), scope) ? node.c.map((child) => html(child, scope)).join('') : '';
    }
    if (node.t === 'sc-for') {
      return (resolve(keyOf(attrs.list), scope) || []).map((item) =>
        node.c.map((child) => html(child, { ...scope, [attrs.as]: item })).join('')
      ).join('');
    }
    const out = [];
    for (const [name, raw] of node.a) {
      if (name.startsWith('hint-')) continue;
      if (name.toLowerCase() === 'onclick') {
        const handler = resolve(keyOf(raw), scope);
        if (typeof handler === 'function') {
          out.push(`data-cello-click="${handlers.push(handler) - 1}"`);
        }
        continue;
      }
      if (name.toLowerCase().startsWith('on')) continue;
      if (raw == null) { out.push(name); continue; }
      let value = interpolate(raw, scope);
      if (name === 'disabled' && ['false', '', 'none'].includes(value.toLowerCase())) continue;
      if (name === 'href' && value.endsWith('.dc.html')) {
        value = '#' + value.replace(/^.*\//, '').replace(/\.dc\.html$/, '');
      }
      out.push(`${name}="${escapeHtml(value)}"`);
    }
    const open = '<' + node.t + (out.length ? ' ' + out.join(' ') : '') + '>';
    return node.v ? open : open + node.c.map((child) => html(child, scope)).join('') + '</' + node.t + '>';
  }

  class DCLogic {
    constructor() { this.state = {}; }
    setState(change) {
      Object.assign(this.state, change);
      render();
    }
  }

  function saveView() {
    return {
      scroll: [...app.querySelectorAll('*')].map((el) => el.scrollTop),
      details: [...app.querySelectorAll('details')].map((el) => el.open),
    };
  }
  function restoreView(view) {
    [...app.querySelectorAll('*')].forEach((el, i) => {
      if (view.scroll[i]) el.scrollTop = view.scroll[i];
    });
    [...app.querySelectorAll('details')].forEach((el, i) => { el.open = view.details[i] || false; });
  }

  function render() {
    if (!component) return;
    const view = saveView();
    handlers = [];
    const values = component.renderVals();
    app.innerHTML = pages[currentName].tree.map((node) => html(node, values)).join('');
    restoreView(view);
  }

  function navigate() {
    const wanted = decodeURIComponent(location.hash.slice(1)) || 'Login';
    const name = names.includes(wanted) ? wanted : 'Login';
    if (name === currentName) return;
    if (component?.componentWillUnmount) component.componentWillUnmount();
    currentName = name;
    style.textContent = pages[name].style;
    component = new Function('DCLogic', pages[name].script + '\nreturn new Component({});')(DCLogic);
    app.innerHTML = '';
    render();
    if (component.componentDidMount) component.componentDidMount();
    document.title = `CELLO MES · ${name}`;
  }

  app.addEventListener('click', (event) => {
    const target = event.target.closest('[data-cello-click]');
    if (!target || !app.contains(target)) return;
    const handler = handlers[Number(target.dataset.celloClick)];
    if (handler) handler(event);
  });
  app.addEventListener('submit', (event) => event.preventDefault());
  window.addEventListener('hashchange', navigate);
  navigate();
})();
