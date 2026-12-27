// GPL-2.0-only. Shows every authored recipe next to the sprite it was measured against.
let base = '/recipe-data/';
const status = document.getElementById('status');
const zoom = document.getElementById('zoom');
const enlarged = document.getElementById('enlarged');

const pct = v => v === undefined || v === null ? '—' : (v * 100).toFixed(1) + ' %';
const iou = v => v === undefined || v === null ? '—' : v.toFixed(3);

/** Click any sheet to see it full size; the pixels are small on purpose. */
function enlargeable(img) {
  img.tabIndex = 0;
  const open = () => { enlarged.replaceChildren(Object.assign(new Image(), { src: img.src, alt: img.alt })); zoom.showModal(); };
  img.addEventListener('click', open);
  img.addEventListener('keydown', event => { if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); open(); } });
  return img;
}

function sheet(file, alt, caption) {
  const figure = document.createElement('figure');
  figure.append(enlargeable(Object.assign(new Image(), { src: base + file, alt, loading: 'lazy' })));
  const label = document.createElement('figcaption');
  label.textContent = caption;
  figure.append(label);
  return figure;
}

function stateCard(state, model) {
  const card = document.createElement('article');
  card.className = 'state';

  const head = document.createElement('header');
  if (state.pass !== null && state.pass !== undefined) {
    const verdict = document.createElement('span');
    verdict.className = state.pass ? 'verdict pass' : 'verdict fail';
    verdict.textContent = state.pass ? 'prošlo' : 'neprošlo';
    card.append(verdict);
  }
  head.innerHTML = `<h3>${state.name}</h3><span>stav ${state.state} · sprite ${state.source_sprite}`
    + ` · podklad ${state.ground_sprite} · ${state.recipe_rows} řádků receptu</span>`;
  card.append(head);

  const numbers = document.createElement('dl');
  numbers.className = 'numbers';
  const rows = [
    ['IoU', iou(state.iou)],
    ['barva', pct(state.colour_delta)],
    ['výška', `${state.world_height} j.`],
    ['šablona', model.measured?.template ?? '—'],
    ['půdorys', model.measured?.fitted ? `${model.measured.fitted.f} × ${model.measured.fitted.fy} j. od [${model.measured.fitted.x0}, ${model.measured.fitted.y0}]` : '—'],
    ['střecha', model.measured?.fitted?.roof_shape ?? '—'],
    ['hmot', model.measured?.masses ?? '—'],
    ['silueta při hledání', model.measured ? `${model.measured.derived_iou.toFixed(3)} → ${model.measured.fitted.silhouette_iou.toFixed(3)}` : '—'],
    ['vymyšleno', (state.yaws ?? []).map(v => (v * 100).toFixed(0) + ' %').join(' · ') || '—'],
    ['půlotáčka', state.half_turn ? `${pct(state.half_turn.colour_delta)} barva · ${pct(state.half_turn.silhouette_mismatch)} silueta` : '—'],
  ];
  // A bundle without orbit evidence should not show a column of dashes.
  for (const [term, value] of rows.filter(([, value]) => value !== '—' && value !== undefined)) {
    const dt = document.createElement('dt'); dt.textContent = term;
    const dd = document.createElement('dd'); dd.textContent = value;
    numbers.append(dt, dd);
  }
  card.append(numbers);

  const sheets = document.createElement('div');
  sheets.className = 'sheets';
  if (state.sheet) sheets.append(sheet(state.sheet, `Zdroj, render a překryv pro ${state.name}`,
    'zdroj · render · překryv (zelená shoda, červená jen sprite, modrá jen model)'));
  if (state.orbit_sheet) sheets.append(sheet(state.orbit_sheet, `Čtyři yawy pro ${state.name}`,
    'čtyři yawy kamery; dole zeleně plochy, které sprite viděl, purpurově odvozené'));
  card.append(sheets);

  const links = document.createElement('p');
  links.className = 'links';
  links.innerHTML = `<a href="${base}${state.file}" download>mesh JSON</a>`;
  card.append(links);
  return card;
}

/** Draw one set: its own atlas, its own models, its own folder. */
async function showSet(set, catalogue) {
  base = `/recipe-data/${set.id}/`;
  const response = await fetch(base + 'index.json');
  if (!response.ok) throw new Error(`${set.id}/index.json: HTTP ${response.status}`);
  const data = await response.json();
  document.getElementById('atlas').src = base + data.atlas.file;
  const note = document.getElementById('atlas-note');
  if (note && data.scale) {
    note.textContent = note.textContent.replace(/ Atlas je .*$/, '');
    note.insertAdjacentText('beforeend',
      ` Atlas je ${data.scale}× zvětšení skutečných pixelů nejbližším sousedem; zvětšení nepřidává obrazový detail.`);
  }
  const host = document.getElementById('models');
  host.replaceChildren();
  for (const model of data.models) {
    const section = document.createElement('section');
    section.className = 'model';
    const title = document.createElement('div');
    title.className = 'section-title';
    title.innerHTML = `<div><p class="eyebrow">${model.id}</p><h2>${model.name}</h2></div>`
      + `<span>${model.states.length} stav${model.states.length === 1 ? '' : 'y'}</span>`;
    section.append(title);
    for (const state of model.states) section.append(stateCard(state, model));
    host.append(section);
  }
  const measured = data.models.flatMap(m => m.states).filter(s => typeof s.iou === 'number');
  const mean = measured.reduce((n, s) => n + s.iou, 0) / measured.length;
  const worst = Math.min(...measured.map(s => s.iou)), best = Math.max(...measured.map(s => s.iou));
  status.textContent = `${set.label}: ${data.models.length} receptů, ${measured.length} změřených stavů.`
    + ` IoU průměr ${mean.toFixed(3)}, rozsah ${worst.toFixed(3)} až ${best.toFixed(3)}.`
    + ` Oběma mírami prošlo ${set.passed}.`
    + (set.authored ? ` Ručně ${set.authored}.` : '')
    + ` Celkem v katalogu ${catalogue} modelů.`;
}

try {
  const overview = await fetch('/recipe-data/index.json');
  if (!overview.ok) throw new Error(`index.json: HTTP ${overview.status}`);
  const { sets } = await overview.json();
  const catalogue = sets.reduce((n, s) => n + s.models, 0);
  const picker = document.createElement('div');
  picker.className = 'sets';
  for (const set of sets) {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = `${set.label} · ${set.models} · ⌀ ${set.mean.toFixed(3)}`;
    button.addEventListener('click', () => {
      for (const other of picker.children) other.setAttribute('aria-pressed', String(other === button));
      showSet(set, catalogue).catch(error => { status.textContent = error.message; });
    });
    picker.append(button);
  }
  status.before(picker);
  picker.firstChild.setAttribute('aria-pressed', 'true');
  await showSet(sets[0], catalogue);
} catch (error) {
  status.textContent = `${error.message}. Spusť kompilaci podle README; stránka čte /recipe-data/.`;
}

zoom.querySelector('.close').addEventListener('click', () => zoom.close());
