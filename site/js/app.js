import { FLAVORS, getFlavorById } from '../data/flavors.js';
import {
  REPO,
  GLOBAL_CONTROLS,
  SIDE_LED_STACK,
  TRACK_LED_METERS,
  FLASH_PREFLIGHT,
  FLASH_STEPS,
  ANTI_BRICK_GATES,
  CREDITS,
} from '../data/shared.js';
import { Sp1Faceplate, computeTrackMeterLeds } from './sp1-faceplate.js';
import { initEuclidWidget } from './euclid-widget.js';
import { createAudioPlayer } from './audio-player.js';
import { loadReleaseManifest, formatBytes, formatDate } from './release-loader.js';

let activeFlavorId = FLAVORS[0]?.id || 'drum';
let activeModeIndex = 0;
let faceplate = null;
let currentManifest = null;

function esc(str) {
  return String(str)
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function safeHref(url, fallback = REPO.releasesUrl) {
  if (typeof url !== 'string') return fallback;
  try {
    const parsed = new URL(url);
    return parsed.protocol === 'https:' ? parsed.href : fallback;
  } catch {
    return fallback;
  }
}

function formatGestureHtml(gesture) {
  return esc(gesture)
    .split(/(\s*\+\s*|\s*\/\s*)/)
    .map((part) => {
      if (/^\s*[+/]\s*$/.test(part)) return ` ${part.trim()} `;
      return `<kbd class="kbd">${part.trim()}</kbd>`;
    })
    .join('');
}

/* ── Theme Toggle (prefers-color-scheme + live system sync + localStorage) ─ */

function initTheme() {
  const btn = document.getElementById('theme-toggle');
  if (!btn) return;

  const mq = window.matchMedia('(prefers-color-scheme: dark)');

  const updateLabel = () => {
    const isDark = document.documentElement.dataset.theme === 'dark';
    btn.textContent = isDark ? '☀ Light' : '☾ Dark';
    btn.setAttribute('aria-pressed', String(isDark));
  };

  updateLabel();

  if (typeof mq.addEventListener === 'function') {
    mq.addEventListener('change', (evt) => {
      try {
        if (localStorage.getItem('takt-theme')) return;
      } catch {
        // Ignore storage errors in private browsing.
      }
      document.documentElement.dataset.theme = evt.matches ? 'dark' : 'light';
      updateLabel();
    });
  }

  btn.addEventListener('click', () => {
    const next = document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark';
    document.documentElement.dataset.theme = next;
    try {
      localStorage.setItem('takt-theme', next);
    } catch {
      // Ignore storage errors in private browsing.
    }
    updateLabel();
  });
}

/* ── Flavor Comparison Cards + Release Downloads ────────────────────────── */

function renderFlavorCards() {
  const grid = document.getElementById('flavor-cards-grid');
  if (!grid) return;
  grid.innerHTML = '';

  FLAVORS.forEach((flavor) => {
    const card = document.createElement('article');
    card.className = 'flavor-card';
    card.dataset.flavorId = flavor.id;
    card.dataset.accent = flavor.accentHue;

    card.innerHTML = `
      <div class="flavor-card-top">
        <div>
          <span class="flavor-eyebrow">${esc(flavor.shortLabel)}</span>
          <h3 class="flavor-name">${esc(flavor.name)}</h3>
        </div>
        <span class="flavor-file-pill">${esc(flavor.binaryName)}</span>
      </div>
      <p class="flavor-tagline">${esc(flavor.tagline)}</p>
      <p class="flavor-why">${esc(flavor.whyLoad)}</p>
      <ul class="flavor-bullets">
        ${flavor.bestFor.map((b) => `<li>${esc(b)}</li>`).join('')}
      </ul>
      <div class="flavor-specs">
        ${flavor.specs
          .map(
            (s) => `
          <div class="flavor-spec-item">
            <span class="flavor-spec-label">${esc(s.label)}</span>
            <span class="flavor-spec-val">${esc(s.value)}</span>
          </div>`,
          )
          .join('')}
      </div>
      <div class="demo-stack" data-demos-for="${esc(flavor.id)}"></div>
      <div class="flavor-download-box" data-download-for="${esc(flavor.id)}"></div>
    `;

    const demoWrap = card.querySelector(`[data-demos-for="${flavor.id}"]`);
    flavor.demos.forEach((demo) => {
      demoWrap.appendChild(createAudioPlayer(demo));
    });

    grid.appendChild(card);
  });

  if (currentManifest) {
    renderReleaseBindings(currentManifest);
  }
}

function renderReleaseBindings(manifest) {
  currentManifest = manifest;

  const releasesUrl = safeHref(manifest.releases_url, REPO.releasesUrl);
  const ciUrl = safeHref(manifest.ci_workflow_url, REPO.ciUrl);

  const bar = document.getElementById('release-status-bar');
  if (bar) {
    if (manifest.release) {
      const releaseUrl = safeHref(manifest.release.url, releasesUrl);
      const dateStr = formatDate(manifest.release.published_at);
      const badgeLabel = manifest.release.prerelease
        ? `${manifest.release.tag} · pre-release`
        : `${manifest.release.tag} · latest`;
      bar.innerHTML = `
        <div class="release-bar-left">
          <span class="release-tag is-live">${esc(badgeLabel)}</span>
          <span class="release-meta">${dateStr ? `Published ${esc(dateStr)} · ` : ''}Verified by CI Anti-Brick &amp; Memory Safety Gates</span>
        </div>
        <div class="release-bar-links">
          <a href="${esc(releaseUrl)}" target="_blank" rel="noopener">Release notes ↗</a>
          <a href="${esc(releasesUrl)}" target="_blank" rel="noopener">All releases ↗</a>
        </div>
      `;
    } else {
      bar.innerHTML = `
        <div class="release-bar-left">
          <span class="release-tag">Early Alpha · CI Builds</span>
          <span class="release-meta">No tagged GitHub Release yet — grab latest verified <code class="mono">.bin</code> artifacts from GitHub Actions CI (GitHub login required) or check Releases.</span>
        </div>
        <div class="release-bar-links">
          <a href="${esc(ciUrl)}" target="_blank" rel="noopener">Latest CI builds ↗</a>
          <a href="${esc(releasesUrl)}" target="_blank" rel="noopener">GitHub Releases ↗</a>
        </div>
      `;
    }
  }

  FLAVORS.forEach((flavor) => {
    const box = document.querySelector(`[data-download-for="${flavor.id}"]`);
    if (!box) return;

    const binAsset = manifest.assets?.[flavor.binaryName];
    const shaAsset = manifest.assets?.[flavor.checksumName];
    const binHref = binAsset?.url ? safeHref(binAsset.url, '') : '';
    const shaHref = shaAsset?.url ? safeHref(shaAsset.url, '') : '';

    if (binHref) {
      const sizeText = formatBytes(binAsset.size);
      const shaText = binAsset.sha256 || (shaHref ? `Checksum file: ${flavor.checksumName}` : '');
      box.innerHTML = `
        <div class="flavor-cta-row">
          <a class="btn btn-primary" href="${esc(binHref)}" download="${esc(flavor.binaryName)}">
            Download ${esc(flavor.binaryName)}${sizeText ? ` (${esc(sizeText)})` : ''}
          </a>
          <a class="btn" href="#${esc(flavor.id)}" data-jump-flavor="${esc(flavor.id)}">Open Manual</a>
        </div>
        ${
          shaText
            ? `<div class="sha-row">
                <span class="sha-hash" title="${esc(shaText)}">SHA-256: ${esc(shaText)}</span>
                ${
                  binAsset.sha256
                    ? `<button type="button" class="sha-copy-btn" data-copy-sha="${esc(binAsset.sha256)}">Copy</button>`
                    : shaHref
                      ? `<a class="sha-copy-btn" href="${esc(shaHref)}" target="_blank" rel="noopener">.sha256 ↗</a>`
                      : ''
                }
              </div>`
            : ''
        }
      `;
    } else {
      box.innerHTML = `
        <div class="flavor-cta-row">
          <a class="btn btn-primary" href="${esc(ciUrl)}" target="_blank" rel="noopener">
            Get ${esc(flavor.ciArtifactName)} (CI) ↗
          </a>
          <a class="btn" href="#${esc(flavor.id)}" data-jump-flavor="${esc(flavor.id)}">Open Manual</a>
        </div>
        <div class="sha-row">
          <span class="sha-hash">Auto-links directly to ${esc(flavor.binaryName)} + SHA-256 once a v* tag is released.</span>
          <a class="sha-copy-btn" href="${esc(releasesUrl)}" target="_blank" rel="noopener">Releases ↗</a>
        </div>
      `;
    }

    box.querySelectorAll('[data-copy-sha]').forEach((copyBtn) => {
      copyBtn.addEventListener('click', async () => {
        try {
          await navigator.clipboard.writeText(copyBtn.dataset.copySha);
          const orig = copyBtn.textContent;
          copyBtn.textContent = 'Copied';
          setTimeout(() => {
            copyBtn.textContent = orig;
          }, 1500);
        } catch {
          copyBtn.textContent = 'Select hash';
        }
      });
    });

    box.querySelectorAll('[data-jump-flavor]').forEach((link) => {
      link.addEventListener('click', () => {
        selectFlavor(link.dataset.jumpFlavor, { scrollToManual: true });
      });
    });
  });
}

/* ── Shared Fundamentals: Global Rules & Interactive LED Meter Decoder ──── */

function renderFundamentals() {
  initEuclidWidget(document.getElementById('euclid-widget-root'));

  const rulesRoot = document.getElementById('global-rules-list');
  if (rulesRoot) {
    rulesRoot.innerHTML = GLOBAL_CONTROLS.map(
      (r) => `
      <div class="rule-item">
        <div class="rule-top">
          <kbd class="kbd">${esc(r.control)}</kbd>
          <span class="rule-behavior">${esc(r.behavior)}</span>
        </div>
        <p class="rule-note">${esc(r.note)}</p>
      </div>`,
    ).join('');
  }

  const sideRoot = document.getElementById('side-led-priority');
  if (sideRoot) {
    sideRoot.innerHTML = SIDE_LED_STACK.map(
      (item) => `
      <li class="priority-item">
        <span class="priority-num">${esc(item.priority)}</span>
        <div>
          <div class="priority-head">
            <span>${esc(item.name)}</span>
            <span class="priority-dur">${esc(item.duration)}</span>
          </div>
          <p class="priority-desc">${esc(item.detail)}</p>
        </div>
      </li>`,
    ).join('');
  }

  initTrackMeterDecoder();
}

function initTrackMeterDecoder() {
  const tabsEl = document.getElementById('meter-demo-tabs');
  const ledsEl = document.getElementById('meter-demo-leds');
  const sliderEl = document.getElementById('meter-demo-slider');
  const valEl = document.getElementById('meter-demo-val');
  const descEl = document.getElementById('meter-demo-desc');
  if (!tabsEl || !ledsEl || !sliderEl) return;

  let currentStyle = 'unbalanced';

  const updatePreview = () => {
    const spec = TRACK_LED_METERS.find((m) => m.id === currentStyle) || TRACK_LED_METERS[0];
    const raw = Number(sliderEl.value);
    let levels;
    let readout;

    if (currentStyle === 'base2') {
      const count = Math.round((raw / 100) * 32);
      levels = computeTrackMeterLeds('base2', count);
      const bin = (count & 0x0f).toString(2).padStart(4, '0');
      readout = `${count} (mod 16 → ${bin})`;
    } else if (currentStyle === 'discrete') {
      const slot = Math.min(3, Math.floor((raw / 101) * 4));
      levels = computeTrackMeterLeds('discrete', slot, 4);
      readout = `Slot ${slot + 1} / 4`;
    } else if (currentStyle === 'middle') {
      const norm = raw / 100;
      levels = computeTrackMeterLeds('middle', norm);
      if (norm >= 0.45 && norm <= 0.55) {
        readout = 'Center Detent (0)';
      } else {
        const signed = Math.round((norm - 0.5) * 200);
        readout = `${signed > 0 ? '+' : ''}${signed}%`;
      }
    } else {
      levels = computeTrackMeterLeds('unbalanced', raw / 100);
      readout = `${raw}%`;
    }

    valEl.textContent = readout;
    descEl.innerHTML = `<strong>${esc(spec.name)}:</strong> ${esc(spec.summary)} <span class="mono" style="color:var(--ink-muted)">(${esc(spec.examples)})</span>`;

    ledsEl.innerHTML = levels
      .map((lvl, idx) => {
        const lit = lvl > 0.16;
        const style = lit
          ? `background: var(--accent); border-color: var(--accent); opacity: ${(0.25 + lvl * 0.75).toFixed(2)}; box-shadow: 0 0 10px color-mix(in srgb, var(--accent) 60%, transparent);`
          : '';
        return `
          <div class="meter-led-cell">
            <span class="meter-led-bulb" style="${style}"></span>
            <span class="meter-led-caption">LED ${idx + 1}</span>
          </div>`;
      })
      .join('');
  };

  tabsEl.innerHTML = '';
  TRACK_LED_METERS.forEach((m) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `chip-btn${m.id === currentStyle ? ' is-active' : ''}`;
    btn.textContent = m.name;
    btn.addEventListener('click', () => {
      currentStyle = m.id;
      tabsEl.querySelectorAll('.chip-btn').forEach((b) => b.classList.remove('is-active'));
      btn.classList.add('is-active');
      sliderEl.value = m.id === 'middle' ? '50' : m.id === 'base2' ? '16' : '62';
      updatePreview();
    });
    tabsEl.appendChild(btn);
  });

  sliderEl.addEventListener('input', updatePreview);
  updatePreview();
}

/* ── Per-Flavor Interactive Manual + Sticky SP-1 Faceplate ──────────────── */

function bindTablistKeyboard(tablist, onSelectIndex) {
  if (!tablist || tablist.dataset.kbBound === '1') return;
  tablist.dataset.kbBound = '1';
  tablist.addEventListener('keydown', (evt) => {
    const tabs = Array.from(tablist.querySelectorAll('[role="tab"]'));
    if (tabs.length === 0) return;
    const current = tabs.indexOf(document.activeElement);
    if (current < 0) return;

    let next = null;
    if (evt.key === 'ArrowRight') next = (current + 1) % tabs.length;
    else if (evt.key === 'ArrowLeft') next = (current - 1 + tabs.length) % tabs.length;
    else if (evt.key === 'Home') next = 0;
    else if (evt.key === 'End') next = tabs.length - 1;

    if (next !== null) {
      evt.preventDefault();
      onSelectIndex(next);
      const updatedTabs = tablist.querySelectorAll('[role="tab"]');
      if (updatedTabs[next]) updatedTabs[next].focus();
    }
  });
}

function renderFlavorSwitcher() {
  const switcher = document.getElementById('flavor-switcher');
  if (!switcher) return;
  switcher.innerHTML = '';

  FLAVORS.forEach((flavor) => {
    const isActive = flavor.id === activeFlavorId;
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.setAttribute('role', 'tab');
    btn.id = `tab-flavor-${flavor.id}`;
    btn.className = `flavor-tab${isActive ? ' is-active' : ''}`;
    btn.setAttribute('aria-selected', String(isActive));
    btn.setAttribute('aria-controls', 'manuals-content');
    btn.setAttribute('tabindex', isActive ? '0' : '-1');
    btn.textContent = flavor.name;
    btn.addEventListener('click', () => {
      selectFlavor(flavor.id, { updateHash: true });
    });
    switcher.appendChild(btn);
  });

  bindTablistKeyboard(switcher, (idx) => {
    const target = FLAVORS[idx];
    if (target) selectFlavor(target.id, { updateHash: true });
  });

  const manualsContent = document.getElementById('manuals-content');
  if (manualsContent) {
    manualsContent.setAttribute('aria-labelledby', `tab-flavor-${activeFlavorId}`);
  }
}

function updateFaceplateFromHighlight(mode, hl) {
  if (!faceplate) return;
  const captionEl = document.getElementById('faceplate-caption');
  const pillEl = document.getElementById('faceplate-mode-pill');

  if (pillEl) {
    pillEl.textContent = `MODE ${mode.number} · ${mode.shortName.toUpperCase()}`;
  }

  if (hl) {
    faceplate.setState({
      modeSideLeds: mode.sideLeds,
      buttons: hl.buttons || [],
      faders: hl.faders || [],
      meterStyle: hl.meterStyle || mode.trackLedDefault || 'triggers',
      value: hl.value ?? 0.65,
      slots: hl.slots || 4,
    });
    if (captionEl) captionEl.textContent = hl.label || mode.summary;
  } else {
    faceplate.setState({
      modeSideLeds: mode.sideLeds,
      buttons: [],
      faders: [],
      meterStyle: mode.trackLedDefault || 'triggers',
      value: 0.65,
      slots: 4,
    });
    if (captionEl) captionEl.textContent = `${mode.sideLedLabel}: ${mode.summary}`;
  }
}

function renderManualContent() {
  const flavor = getFlavorById(activeFlavorId);
  const mode = flavor.modes[activeModeIndex] || flavor.modes[0];

  renderFlavorSwitcher();

  const modeTabsEl = document.getElementById('mode-tabs');
  modeTabsEl.innerHTML = '';
  flavor.modes.forEach((m, idx) => {
    const isActive = idx === activeModeIndex;
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.setAttribute('role', 'tab');
    btn.id = `tab-mode-${flavor.id}-${m.number}`;
    btn.setAttribute('aria-selected', String(isActive));
    btn.setAttribute('aria-controls', 'mode-panel');
    btn.setAttribute('tabindex', isActive ? '0' : '-1');
    btn.className = `mode-tab${isActive ? ' is-active' : ''}`;
    btn.innerHTML = `<span class="mode-tab-num">0${esc(m.number)}</span> ${esc(m.name)}`;
    btn.addEventListener('click', () => {
      activeModeIndex = idx;
      renderManualContent();
    });
    modeTabsEl.appendChild(btn);
  });

  bindTablistKeyboard(modeTabsEl, (idx) => {
    activeModeIndex = idx;
    renderManualContent();
  });

  const modePanel = document.getElementById('mode-panel');
  modePanel.setAttribute('role', 'tabpanel');
  modePanel.setAttribute('aria-labelledby', `tab-mode-${flavor.id}-${mode.number}`);
  modePanel.innerHTML = `
    <div class="mode-summary-bar">
      <p class="mode-summary-text">${esc(mode.summary)}</p>
      <span class="mode-led-badge">${esc(mode.sideLedLabel)}</span>
    </div>
    <div class="table-wrap">
      <table class="manual-table">
        <thead>
          <tr>
            <th>Gesture</th>
            <th>Parameter</th>
            <th>Range &amp; Behavior</th>
            <th>Track LED Meter</th>
          </tr>
        </thead>
        <tbody id="mode-gesture-tbody"></tbody>
      </table>
    </div>
  `;

  const tbody = modePanel.querySelector('#mode-gesture-tbody');
  mode.rows.forEach((row) => {
    const tr = document.createElement('tr');
    tr.className = 'is-interactive';
    tr.tabIndex = 0;
    tr.innerHTML = `
      <td>${formatGestureHtml(row.gesture)}</td>
      <td class="cell-target">${esc(row.target)}</td>
      <td class="cell-range">${esc(row.range)}</td>
      <td class="cell-meter">${esc(row.meter)}</td>
    `;
    const activate = () => {
      document.querySelectorAll('.manual-table tbody tr.is-selected').forEach((r) => r.classList.remove('is-selected'));
      tr.classList.add('is-selected');
      updateFaceplateFromHighlight(mode, { ...row.highlight, meterStyle: row.meterStyle });
    };
    tr.addEventListener('mouseenter', activate);
    tr.addEventListener('focus', activate);
    tr.addEventListener('click', activate);
    tbody.appendChild(tr);
  });

  const deepEl = document.getElementById('flavor-deep-dive');
  deepEl.innerHTML = `
    <div class="manual-subsection">
      <h3 class="sub-heading">
        <span>${esc(flavor.fnOverlay.title)}</span>
        <span class="sub-tag">${esc(flavor.fnOverlay.trigger)}</span>
      </h3>
      <p class="sub-desc">${esc(flavor.fnOverlay.description)}</p>
      <div class="table-wrap">
        <table class="manual-table">
          <thead>
            <tr>
              <th>Gesture</th>
              <th>Action</th>
              <th>Behavior</th>
              <th>LED Feedback</th>
            </tr>
          </thead>
          <tbody id="fn-overlay-tbody"></tbody>
        </table>
      </div>
    </div>

    <div class="manual-subsection">
      <h3 class="sub-heading">
        <span>4-Track Voice Architecture</span>
        <span class="sub-tag">48 kHz C11 Synth</span>
      </h3>
      <div class="card-grid-2">
        ${flavor.tracks
          .map(
            (t) => `
          <div class="info-tile">
            <div class="info-tile-head">
              <span class="info-tile-title">${esc(t.id)} · ${esc(t.name)}</span>
              <span class="info-tile-meta">${esc(t.role)}</span>
            </div>
            <p>${esc(t.detail)}</p>
          </div>`,
          )
          .join('')}
      </div>
    </div>

    ${renderExtraSectionsHtml(flavor.extraSections)}

    <div class="manual-subsection">
      <h3 class="sub-heading">
        <span>4 Curated Kits &amp; Deep 4×4 Voice Edit</span>
        <span class="sub-tag">${esc(flavor.kitSelectorHint || 'RWD / FWD')}</span>
      </h3>
      <div class="card-grid-2" style="margin-bottom: 14px;">
        ${flavor.kits
          .map(
            (k) => `
          <div class="info-tile">
            <div class="info-tile-head">
              <span class="info-tile-title">Kit ${esc(k.number)} · ${esc(k.name)}</span>
            </div>
            <p>${esc(k.summary)}</p>
          </div>`,
          )
          .join('')}
      </div>
      <div class="table-wrap">
        <table class="manual-table">
          <thead>
            <tr>
              <th>Hold</th>
              <th>Voice</th>
              <th>F1 (p0)</th>
              <th>F2 (p1)</th>
              <th>F3 (p2)</th>
              <th>F4 (p3)</th>
            </tr>
          </thead>
          <tbody>
            ${flavor.voiceMatrix
              .map(
                (v) => `
              <tr>
                <td><kbd class="kbd">${esc(v.track)}</kbd></td>
                <td class="cell-target">${esc(v.voice)}</td>
                <td>${esc(v.params[0])}</td>
                <td>${esc(v.params[1])}</td>
                <td>${esc(v.params[2])}</td>
                <td>${esc(v.params[3])}</td>
              </tr>`,
              )
              .join('')}
          </tbody>
        </table>
      </div>
    </div>

    <div class="manual-subsection">
      <h3 class="sub-heading">
        <span>Quick-Start Musical Workflows</span>
        <span class="sub-tag">Hands-On Recipes</span>
      </h3>
      <div class="workflow-list">
        ${flavor.workflows
          .map(
            (w) => `
          <div class="info-tile">
            <div class="info-tile-head">
              <span class="info-tile-title">${esc(w.title)}</span>
            </div>
            <p>${esc(w.steps)}</p>
          </div>`,
          )
          .join('')}
      </div>
    </div>

    <div class="manual-subsection">
      <h3 class="sub-heading">
        <span>USB-C MIDI Implementation Chart</span>
        <span class="sub-tag">${esc(flavor.midi.deviceName)} · ${esc(flavor.midi.vidPid)}</span>
      </h3>
      <p class="sub-desc">${esc(flavor.midi.clock)}</p>
      <div class="table-wrap">
        <table class="manual-table">
          <thead>
            <tr>
              <th>Dir</th>
              <th>Channel</th>
              <th>Mapping</th>
            </tr>
          </thead>
          <tbody>
            ${flavor.midi.channels
              .map(
                (c) => `
              <tr>
                <td><kbd class="kbd">${esc(c.direction)}</kbd></td>
                <td class="mono">${esc(c.channel)}</td>
                <td class="cell-range">${esc(c.mapping)}</td>
              </tr>`,
              )
              .join('')}
          </tbody>
        </table>
      </div>
    </div>
  `;

  const fnTbody = deepEl.querySelector('#fn-overlay-tbody');
  flavor.fnOverlay.rows.forEach((row) => {
    const tr = document.createElement('tr');
    tr.className = 'is-interactive';
    tr.tabIndex = 0;
    tr.innerHTML = `
      <td>${formatGestureHtml(row.gesture)}</td>
      <td class="cell-target">${esc(row.target)}</td>
      <td class="cell-range">${esc(row.range)}</td>
      <td class="cell-meter">${esc(row.feedback)}</td>
    `;
    const activate = () => {
      document.querySelectorAll('.manual-table tbody tr.is-selected').forEach((r) => r.classList.remove('is-selected'));
      tr.classList.add('is-selected');
      updateFaceplateFromHighlight(mode, { ...row.highlight, meterStyle: row.meterStyle });
    };
    tr.addEventListener('mouseenter', activate);
    tr.addEventListener('focus', activate);
    tr.addEventListener('click', activate);
    fnTbody.appendChild(tr);
  });

  updateFaceplateFromHighlight(mode, null);
  buildPrintSheet(flavor);
}

function renderExtraSectionsHtml(sections) {
  if (!Array.isArray(sections) || sections.length === 0) return '';

  return sections
    .map(
      (sec) => `
      <div class="manual-subsection">
        <h3 class="sub-heading">
          <span>${esc(sec.title)}</span>
          ${sec.tag ? `<span class="sub-tag">${esc(sec.tag)}</span>` : ''}
        </h3>
        ${
          Array.isArray(sec.tiles) && sec.tiles.length > 0
            ? `<div class="card-grid-2" style="${sec.table ? 'margin-bottom: 12px;' : ''}">
                ${sec.tiles
                  .map(
                    (tile) => `
                  <div class="info-tile">
                    <div class="info-tile-head">
                      <span class="info-tile-title">${esc(tile.title)}</span>
                      ${tile.meta ? `<span class="info-tile-meta">${esc(tile.meta)}</span>` : ''}
                    </div>
                    <p${tile.mono ? ' class="mono" style="margin-top:6px;"' : ''}>${esc(tile.body)}</p>
                  </div>`,
                  )
                  .join('')}
              </div>`
            : ''
        }
        ${
          sec.table
            ? `<div class="table-wrap">
                <table class="manual-table">
                  <thead>
                    <tr>${sec.table.headers.map((h) => `<th>${esc(h)}</th>`).join('')}</tr>
                  </thead>
                  <tbody>
                    ${sec.table.rows
                      .map(
                        (cols) =>
                          `<tr>${cols
                            .map(
                              (col, idx) =>
                                `<td class="${idx === 0 ? 'cell-target' : 'mono'}">${esc(col)}</td>`,
                            )
                            .join('')}</tr>`,
                      )
                      .join('')}
                  </tbody>
                </table>
              </div>`
            : ''
        }
      </div>`,
    )
    .join('');
}

function selectFlavor(id, { updateHash = false, scrollToManual = false } = {}) {
  const flavor = getFlavorById(id);
  activeFlavorId = flavor.id;
  activeModeIndex = 0;
  renderManualContent();

  if (updateHash) {
    history.replaceState(null, '', `#${flavor.id}`);
  }
  if (scrollToManual) {
    const manualSection = document.getElementById('manuals');
    if (manualSection) manualSection.scrollIntoView({ behavior: 'smooth' });
  }
}

/* ── 1-Page Printable Pocket Cheat Sheet ────────────────────────────────── */

function formatModePrintColumns(mode) {
  const faderRows = mode.rows.filter((r) => /^F\d/.test(r.gesture));
  const f14 = faderRows.length === 1
    ? faderRows[0].target
    : faderRows.map((r) => `${r.gesture}: ${r.target}`).join(' · ');

  const taps = mode.rows
    .filter((r) => r.gesture.startsWith('Tap T') || /^Hold T1[–-]T4$/.test(r.gesture))
    .map((r) => `${r.gesture}: ${r.target}`)
    .join(' · ');

  const rwd = mode.rows
    .filter((r) => r.gesture.includes('RWD'))
    .map((r) => r.target)
    .join(' · ');

  const holds = mode.rows
    .filter((r) => /^Hold T[^\s]*\s*\+\s*F/.test(r.gesture))
    .map((r) => `${r.gesture.replace(/^Hold\s+/, '')}: ${r.target}`)
    .join(' · ');

  return {
    f14: f14 || '—',
    taps: taps || '—',
    rwd: rwd || '—',
    holds: holds || mode.printHoldFallback || '—',
  };
}

function buildPrintSheet(flavor) {
  const sheet = document.getElementById('print-sheet');
  if (!sheet) return;

  sheet.innerHTML = `
    <div class="ps-header">
      <h1 class="ps-title">${esc(flavor.name)} — SP-1 Pocket Cheat Sheet</h1>
      <span class="ps-subtitle">takt firmware · ${esc(flavor.usbName)} (${esc(flavor.midi.vidPid)})</span>
    </div>

    <div class="ps-global">
      <div><strong>PLAY:</strong> Standalone Start / Stop</div>
      <div><strong>VOL±:</strong> Standalone Master Volume (0..127)</div>
      <div><strong>FN (••) Tap:</strong> Cycle Modes 1 → 5</div>
      <div><strong>FN Hold (Playing):</strong> ${esc(flavor.fnOverlay.title)}</div>
      <div><strong>FN Hold (Stopped):</strong> 3 s Power Off / 1.5 s Wake</div>
      <div><strong>Recovery Bootloader:</strong> Hold T1 + T4 + plug USB-C</div>
    </div>

    <div class="ps-section-title">5 Performance Modes (Anti-Clobber Fader Pickup: ~1.6% / 64 LSB)</div>
    <table class="ps-table">
      <thead>
        <tr>
          <th>Mode (Side LED)</th>
          <th>Unshifted F1–F4</th>
          <th>Tap / Hold T1–T4</th>
          <th>RWD / FWD</th>
          <th>Hold T_x + F1..F4</th>
        </tr>
      </thead>
      <tbody>
        ${flavor.modes
          .map((m) => {
            const cols = formatModePrintColumns(m);
            return `
              <tr>
                <td><strong>${esc(m.number)}. ${esc(m.name)}</strong><br/><em>${esc(m.sideLedLabel)}</em></td>
                <td>${esc(cols.f14)}</td>
                <td>${esc(cols.taps)}</td>
                <td>${esc(cols.rwd)}</td>
                <td>${esc(cols.holds)}</td>
              </tr>`;
          })
          .join('')}
      </tbody>
    </table>

    <div class="ps-two-col">
      <div>
        <div class="ps-section-title">${esc(flavor.fnOverlay.title)} (${esc(flavor.fnOverlay.trigger)})</div>
        <table class="ps-table">
          <thead><tr><th>Gesture</th><th>Action</th></tr></thead>
          <tbody>
            ${flavor.fnOverlay.rows.map((r) => `<tr><td><strong>${esc(r.gesture)}</strong></td><td>${esc(r.target)} — ${esc(r.range)}</td></tr>`).join('')}
          </tbody>
        </table>
      </div>
      <div>
        <div class="ps-section-title">4 Tracks &amp; 4×4 Deep Voice Edit</div>
        <table class="ps-table">
          <thead><tr><th>Track</th><th>F1 · F2 · F3 · F4</th></tr></thead>
          <tbody>
            ${flavor.voiceMatrix.map((v) => `<tr><td><strong>${esc(v.track)} ${esc(v.voice)}</strong></td><td>${v.params.map(esc).join(' · ')}</td></tr>`).join('')}
          </tbody>
        </table>
        <div class="ps-box">
          <strong>4 Kits:</strong>
          <ul>
            ${flavor.kits.map((k) => `<li><strong>${esc(k.name)}:</strong> ${esc(k.summary)}</li>`).join('')}
          </ul>
        </div>
      </div>
    </div>

    <div class="ps-footer">
      <span>Flash via https://solderless.engineering/ (Firmware Utility · Chrome/Edge)</span>
      <span>${esc(REPO.siteUrl)}</span>
    </div>
  `;
}

/* ── Flashing Guide & Credits Rendering ─────────────────────────────────── */

function renderFlashingAndCredits() {
  const preflightEl = document.getElementById('flash-preflight');
  if (preflightEl) {
    preflightEl.innerHTML = FLASH_PREFLIGHT.map(
      (item) => `
      <div class="callout-card${item.tone === 'warn' ? ' is-warn' : ''}">
        <h3>${esc(item.title)}</h3>
        <p>${esc(item.body)}</p>
      </div>`,
    ).join('');
  }

  const stepsEl = document.getElementById('flash-steps');
  if (stepsEl) {
    stepsEl.innerHTML = FLASH_STEPS.map(
      (s) => `
      <li class="step-card">
        <span class="step-num">${esc(s.step)}</span>
        <div>
          <h3>${esc(s.title)}</h3>
          <p>${esc(s.body)}</p>
          <p class="step-tip">${esc(s.tip)}</p>
        </div>
      </li>`,
    ).join('');
  }

  const gatesEl = document.getElementById('anti-brick-gates');
  if (gatesEl) {
    gatesEl.innerHTML = ANTI_BRICK_GATES.map(
      (g) => `
      <div class="gate-item">
        <div class="gate-title">✓ ${esc(g.check)}</div>
        <p>${esc(g.detail)}</p>
      </div>`,
    ).join('');
  }

  const creditsEl = document.getElementById('credits-grid');
  if (creditsEl) {
    creditsEl.innerHTML = CREDITS.map(
      (c) => `
      <article class="credit-card">
        <div class="credit-head">
          <a class="credit-name" href="${esc(safeHref(c.url, REPO.url))}" target="_blank" rel="noopener">${esc(c.name)} ↗</a>
        </div>
        <div class="credit-author">${esc(c.author)}</div>
        <p class="credit-role">${esc(c.role)}</p>
        <div class="credit-license">${esc(c.license)}</div>
      </article>`,
    ).join('');
  }
}

/* ── Hash Deep-Link Routing & Active Nav Observer ───────────────────────── */

function hasFlavorId(id) {
  return FLAVORS.some((f) => f.id === id);
}

function handleHashChange() {
  const hash = window.location.hash.replace('#', '').toLowerCase();
  if (hasFlavorId(hash)) {
    selectFlavor(hash);
    const manuals = document.getElementById('manuals');
    if (manuals) manuals.scrollIntoView({ behavior: 'smooth' });
  }
}

function initNavObserver() {
  const navLinks = Array.from(document.querySelectorAll('.site-nav a'));
  const sections = ['flavors', 'fundamentals', 'manuals', 'flash', 'credits']
    .map((id) => document.getElementById(id))
    .filter(Boolean);

  if (!('IntersectionObserver' in window) || sections.length === 0) return;

  const observer = new IntersectionObserver(
    (entries) => {
      entries.forEach((entry) => {
        if (!entry.isIntersecting) return;
        const id = entry.target.id;
        navLinks.forEach((link) => {
          const href = link.getAttribute('href') || '';
          const match = href === `#${id}` || (id === 'manuals' && hasFlavorId(href.replace('#', '')));
          link.classList.toggle('is-active', match);
        });
      });
    },
    { rootMargin: '-10% 0px -75% 0px', threshold: 0 },
  );

  sections.forEach((sec) => observer.observe(sec));
}

/* ── Boot Application ───────────────────────────────────────────────────── */

function init() {
  initTheme();
  renderFlavorCards();
  renderFundamentals();
  renderFlashingAndCredits();

  const svgRoot = document.getElementById('sp1-faceplate-svg');
  if (svgRoot) {
    faceplate = new Sp1Faceplate(svgRoot, {
      onControlClick: (controlId) => {
        const flavor = getFlavorById(activeFlavorId);
        const mode = flavor.modes[activeModeIndex] || flavor.modes[0];
        const captionEl = document.getElementById('faceplate-caption');

        if (controlId === 'PLAY') {
          if (captionEl) captionEl.textContent = 'PLAY (AIN0): Standalone Master Start / Stop — never combined in chords.';
          return;
        }
        if (controlId === 'VOL_UP' || controlId === 'VOL_DN') {
          if (captionEl) captionEl.textContent = 'VOL+ / VOL−: 100% standalone Master Volume (±8 steps, 800 ms Side LED HUD).';
          return;
        }
        if (controlId === 'FN') {
          if (captionEl) captionEl.textContent = `FUNCTION (••): Tap (< 200 ms) cycles Modes 1→5 · Hold while playing fires ${flavor.fnOverlay.title} · Hold 3 s stopped powers off.`;
          return;
        }

        const rows = Array.from(document.querySelectorAll('#mode-gesture-tbody tr'));
        const isFader = /^F\d+$/.test(controlId);
        const matchIdx = mode.rows.findIndex((r) => {
          const btns = r.highlight?.buttons || [];
          const faders = r.highlight?.faders || [];
          if (isFader) {
            return faders.includes(Number(controlId.slice(1)) - 1);
          }
          return btns.includes(controlId);
        });

        if (matchIdx >= 0 && rows[matchIdx]) {
          rows[matchIdx].click();
        }
      },
    });
  }

  const printBtn = document.getElementById('print-sheet-btn');
  if (printBtn) {
    printBtn.addEventListener('click', () => {
      buildPrintSheet(getFlavorById(activeFlavorId));
      window.print();
    });
  }

  const initialHash = window.location.hash.replace('#', '').toLowerCase();
  if (hasFlavorId(initialHash)) {
    activeFlavorId = initialHash;
  }
  renderManualContent();

  window.addEventListener('hashchange', handleHashChange);
  initNavObserver();
  loadReleaseManifest(renderReleaseBindings);
}

document.addEventListener('DOMContentLoaded', init);
