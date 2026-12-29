/**
 * Interactive Bjorklund Euclidean Rhythm Visualizer — matches src/core/euclid.c bit-for-bit.
 * Displays circular polygon geometry, linear step grid, and Mod-16 BASE2_COUNTER LEDs.
 */

const SVG_NS = 'http://www.w3.org/2000/svg';

/**
 * Exact port of sp1_euclid_compute_mask() from src/core/euclid.c.
 * Returns a uint32 bitmask where bit i (0-indexed) represents step i.
 */
export function computeEuclideanMask(pulses, steps, rotation = 0) {
  const n = Math.max(1, Math.min(32, Math.round(steps)));
  const k = Math.max(0, Math.min(n, Math.round(pulses)));

  if (k === 0) return 0;
  const fullMask = n >= 32 ? 0xffffffff : ((1 << n) - 1) >>> 0;
  if (k === n) return fullMask;

  const seq = new Uint32Array(32);
  const len = new Uint8Array(32);

  for (let i = 0; i < k; i += 1) {
    seq[i] = 1;
    len[i] = 1;
  }
  for (let i = k; i < n; i += 1) {
    seq[i] = 0;
    len[i] = 1;
  }

  let headCount = k;
  let remCount = n - k;

  while (remCount > 1) {
    const pairs = headCount < remCount ? headCount : remCount;

    for (let i = 0; i < pairs; i += 1) {
      seq[i] = (seq[i] | ((seq[headCount + i] << len[i]) >>> 0)) >>> 0;
      len[i] = len[i] + len[headCount + i];
    }

    if (remCount > headCount) {
      const leftover = remCount - headCount;
      for (let i = 0; i < leftover; i += 1) {
        seq[headCount + i] = seq[headCount + pairs + i];
        len[headCount + i] = len[headCount + pairs + i];
      }
      remCount = leftover;
    } else {
      const newRem = headCount - remCount;
      headCount = remCount;
      remCount = newRem;
    }
  }

  let mask = 0;
  let pos = 0;
  const totalGroups = headCount + remCount;
  for (let i = 0; i < totalGroups; i += 1) {
    mask = (mask | ((seq[i] << pos) >>> 0)) >>> 0;
    pos += len[i];
  }

  const r = ((Math.round(rotation) % n) + n) % n;
  if (r !== 0) {
    mask = (((mask << r) | (mask >>> (n - r))) & fullMask) >>> 0;
  }

  return mask;
}

/**
 * Deterministic integer Bjorklund Euclidean rhythm generator E(k, n, rot).
 * Matches sp1_euclid_compute_mask() in src/core/euclid.c bit-for-bit.
 */
export function generateEuclidean(hits, steps, rotation = 0) {
  const n = Math.max(1, Math.min(32, Math.round(steps)));
  const mask = computeEuclideanMask(hits, n, rotation);
  const pattern = new Array(n);
  for (let i = 0; i < n; i += 1) {
    pattern[i] = ((mask >>> i) & 1) === 1;
  }
  return pattern;
}

const PRESETS = [
  { label: '4-on-Floor E(4,16)', k: 4, n: 16, rot: 0 },
  { label: 'Tresillo E(3,8)', k: 3, n: 8, rot: 0 },
  { label: 'Bossa E(5,16)', k: 5, n: 16, rot: 0 },
  { label: 'Dub Skank E(4,16,2)', k: 4, n: 16, rot: 2 },
  { label: 'Polyrhythm E(7,12)', k: 7, n: 12, rot: 0 },
];

export function initEuclidWidget(root) {
  if (!root) return;

  let state = { k: 5, n: 16, rot: 0 };

  root.innerHTML = `
    <div class="euclid-layout">
      <div class="euclid-ring-wrap">
        <svg id="euclid-svg" viewBox="0 0 180 180" width="176" height="176" role="img" aria-label="Euclidean rhythm polygon diagram"></svg>
        <div id="euclid-formula" class="euclid-formula">E(5, 16, 0)</div>
      </div>
      <div class="euclid-controls">
        <label class="euclid-slider-row">
          <span>Hits (k)</span>
          <input id="euclid-k" type="range" min="0" max="16" value="5" />
          <span id="euclid-k-val" class="euclid-val">5</span>
        </label>
        <label class="euclid-slider-row">
          <span>Steps (n)</span>
          <input id="euclid-n" type="range" min="1" max="32" value="16" />
          <span id="euclid-n-val" class="euclid-val">16</span>
        </label>
        <label class="euclid-slider-row">
          <span>Rot (rot)</span>
          <input id="euclid-rot" type="range" min="0" max="15" value="0" />
          <span id="euclid-rot-val" class="euclid-val">0</span>
        </label>
        <div class="euclid-presets" id="euclid-presets"></div>
      </div>
    </div>
    <div class="euclid-steps" id="euclid-steps" aria-label="Step grid"></div>
    <div class="euclid-binary-strip">
      <span>SP-1 Track LEDs <strong class="mono">BASE2_COUNTER</strong> for Hits <span id="euclid-mod-label">k = 5</span>:</span>
      <span class="led-dots" id="euclid-led-dots" aria-label="4-bit binary LED display"></span>
    </div>
  `;

  const svg = root.querySelector('#euclid-svg');
  const formulaEl = root.querySelector('#euclid-formula');
  const kInput = root.querySelector('#euclid-k');
  const nInput = root.querySelector('#euclid-n');
  const rotInput = root.querySelector('#euclid-rot');
  const kVal = root.querySelector('#euclid-k-val');
  const nVal = root.querySelector('#euclid-n-val');
  const rotVal = root.querySelector('#euclid-rot-val');
  const presetsEl = root.querySelector('#euclid-presets');
  const stepsEl = root.querySelector('#euclid-steps');
  const modLabel = root.querySelector('#euclid-mod-label');
  const dotsEl = root.querySelector('#euclid-led-dots');

  PRESETS.forEach((preset) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'chip-btn';
    btn.textContent = preset.label;
    btn.addEventListener('click', () => {
      state = { k: preset.k, n: preset.n, rot: preset.rot };
      render();
    });
    presetsEl.appendChild(btn);
  });

  const render = () => {
    if (state.k > state.n) state.k = state.n;
    if (state.rot >= state.n) state.rot = Math.max(0, state.n - 1);

    kInput.max = String(state.n);
    kInput.value = String(state.k);
    nInput.value = String(state.n);
    rotInput.max = String(Math.max(0, state.n - 1));
    rotInput.value = String(state.rot);

    kVal.textContent = String(state.k);
    nVal.textContent = String(state.n);
    rotVal.textContent = String(state.rot);
    formulaEl.textContent = `E(${state.k}, ${state.n}, ${state.rot})`;

    const pattern = generateEuclidean(state.k, state.n, state.rot);

    svg.innerHTML = '';
    const cx = 90;
    const cy = 90;
    const r = 68;

    const ring = document.createElementNS(SVG_NS, 'circle');
    ring.setAttribute('cx', String(cx));
    ring.setAttribute('cy', String(cy));
    ring.setAttribute('r', String(r));
    ring.setAttribute('fill', 'none');
    ring.setAttribute('stroke', 'var(--border-strong)');
    ring.setAttribute('stroke-width', '1.2');
    svg.appendChild(ring);

    const hitPoints = [];
    const nodes = [];
    for (let i = 0; i < state.n; i += 1) {
      const angle = (i / state.n) * Math.PI * 2 - Math.PI / 2;
      const x = cx + Math.cos(angle) * r;
      const y = cy + Math.sin(angle) * r;
      if (pattern[i]) hitPoints.push(`${x.toFixed(1)},${y.toFixed(1)}`);
      nodes.push({ x, y, hit: pattern[i], downbeat: i === 0 });
    }

    if (hitPoints.length >= 2) {
      const poly = document.createElementNS(SVG_NS, hitPoints.length === 2 ? 'line' : 'polygon');
      if (hitPoints.length === 2) {
        const [x1, y1] = hitPoints[0].split(',');
        const [x2, y2] = hitPoints[1].split(',');
        poly.setAttribute('x1', x1);
        poly.setAttribute('y1', y1);
        poly.setAttribute('x2', x2);
        poly.setAttribute('y2', y2);
      } else {
        poly.setAttribute('points', hitPoints.join(' '));
        poly.setAttribute('fill', 'var(--accent-soft)');
      }
      poly.setAttribute('stroke', 'var(--accent)');
      poly.setAttribute('stroke-width', '1.6');
      svg.appendChild(poly);
    }

    nodes.forEach((pt) => {
      const c = document.createElementNS(SVG_NS, 'circle');
      c.setAttribute('cx', pt.x.toFixed(1));
      c.setAttribute('cy', pt.y.toFixed(1));
      c.setAttribute('r', pt.hit ? (pt.downbeat ? '6.2' : '5') : '2.8');
      c.setAttribute('fill', pt.hit ? 'var(--accent)' : 'var(--bg-surface)');
      c.setAttribute('stroke', pt.downbeat ? 'var(--ink-primary)' : pt.hit ? 'var(--accent)' : 'var(--border-strong)');
      c.setAttribute('stroke-width', pt.downbeat ? '1.8' : '1.1');
      svg.appendChild(c);
    });

    stepsEl.innerHTML = '';
    pattern.forEach((isHit, idx) => {
      const cell = document.createElement('span');
      cell.className = `euclid-step${isHit ? ' is-hit' : ''}${idx === 0 ? ' is-downbeat' : ''}`;
      cell.textContent = String(idx + 1);
      stepsEl.appendChild(cell);
    });

    const mod = state.k & 0x0f;
    const bin = mod.toString(2).padStart(4, '0');
    modLabel.textContent = `k = ${state.k} (mod 16 = ${bin})`;
    dotsEl.innerHTML = '';
    for (let bit = 0; bit < 4; bit += 1) {
      const dot = document.createElement('span');
      dot.className = `led-dot${bin[bit] === '1' ? ' is-on' : ''}`;
      dot.title = `Track LED ${bit + 1} (bit ${3 - bit})`;
      dotsEl.appendChild(dot);
    }
  };

  kInput.addEventListener('input', () => {
    state.k = Number(kInput.value);
    render();
  });
  nInput.addEventListener('input', () => {
    state.n = Number(nInput.value);
    render();
  });
  rotInput.addEventListener('input', () => {
    state.rot = Number(rotInput.value);
    render();
  });

  render();
}
