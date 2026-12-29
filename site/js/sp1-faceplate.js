/**
 * Interactive Teenage Engineering SP-1 Faceplate SVG & Dual 4-LED Simulator.
 * Renders the 4 vertical analog faders (F1-F4), 4 Track LEDs, 4 Track buttons (T1-T4),
 * Play, 4 Side/Play LEDs, Function (••), RWD/FWD rocker, and Vol-/Vol+ rocker.
 *
 * Performance & Accessibility:
 * - Every interactive control supports keyboard focus (tabindex=0, role=button, Enter/Space).
 * - Animation loop pauses automatically when off-screen (IntersectionObserver) or when the
 *   tab is hidden (visibilitychange), and throttles LED updates to ~16 Hz.
 */

const SVG_NS = 'http://www.w3.org/2000/svg';
const LED_FRAME_INTERVAL_MS = 62;

function el(tag, attrs = {}, children = []) {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [key, val] of Object.entries(attrs)) {
    node.setAttribute(key, String(val));
  }
  for (const child of children) {
    if (typeof child === 'string') {
      node.appendChild(document.createTextNode(child));
    } else if (child) {
      node.appendChild(child);
    }
  }
  return node;
}

/**
 * Compute 4 Track LED brightness values [0..1] for any takt LED meter style.
 */
export function computeTrackMeterLeds(style, value, slots = 4, phase = 0) {
  if (style === 'unbalanced') {
    const scaled = Math.max(0, Math.min(1, value)) * 4;
    return [0, 1, 2, 3].map((i) => Math.max(0, Math.min(1, scaled - i)));
  }

  if (style === 'middle') {
    const v = Math.max(0, Math.min(1, value));
    if (v >= 0.45 && v <= 0.55) {
      return [0.06, 0.72, 0.72, 0.06];
    }
    if (v < 0.45) {
      const mag = (0.45 - v) / 0.45;
      return [Math.min(1, Math.max(0, (mag - 0.35) / 0.65)), Math.min(1, 0.4 + mag * 0.6), 0.08, 0.04];
    }
    const mag = (v - 0.55) / 0.45;
    return [0.04, 0.08, Math.min(1, 0.4 + mag * 0.6), Math.min(1, Math.max(0, (mag - 0.35) / 0.65))];
  }

  if (style === 'base2') {
    const mod = Math.round(value) & 0x0f;
    return [
      mod & 0x08 ? 1 : 0.06,
      mod & 0x04 ? 1 : 0.06,
      mod & 0x02 ? 1 : 0.06,
      mod & 0x01 ? 1 : 0.06,
    ];
  }

  if (style === 'discrete') {
    const s = Math.max(1, slots);
    const idx = Math.max(0, Math.min(s - 1, Math.round(value)));
    if (s <= 4) {
      return [0, 1, 2, 3].map((i) => (i === idx ? 1 : 0.08));
    }
    const pos = (idx / (s - 1)) * 3;
    return [0, 1, 2, 3].map((i) => Math.max(0.08, 1 - Math.abs(pos - i)));
  }

  if (style === 'echo') {
    const base = [0.95, 0.68, 0.46, 0.28];
    return base.map((b, i) => {
      const wave = 0.5 + 0.5 * Math.sin(phase * 3.1 - i * 0.85);
      return Math.min(1, Math.max(0.14, b * (0.45 + 0.55 * wave)));
    });
  }

  if (style === 'siren') {
    const pos = (Math.sin(phase * 5.2) * 0.5 + 0.5) * 3;
    return [0, 1, 2, 3].map((i) => Math.max(0.1, 1 - Math.abs(pos - i) * 0.85));
  }

  if (style === 'stutter') {
    const pulse = Math.sin(phase * 16) > 0 ? 1 : 0.15;
    return [pulse, pulse, pulse, pulse];
  }

  if (style === 'reverse') {
    const active = 3 - (Math.floor(phase * 5) % 4);
    return [0, 1, 2, 3].map((i) => (i === active ? 1 : 0.14));
  }

  const step = Math.floor(phase * 4.5) % 4;
  return [0, 1, 2, 3].map((i) => (i === step ? 0.95 : 0.18));
}

export class Sp1Faceplate {
  constructor(container, { onControlClick } = {}) {
    this.container = container;
    this.onControlClick = onControlClick || (() => {});
    this.reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    this.isInView = true;
    this.isDocVisible = !document.hidden;
    this.state = {
      modeSideLeds: [0],
      buttons: [],
      faders: [],
      meterStyle: 'triggers',
      value: 0.65,
      slots: 4,
      caption: 'Hover or click any mode or gesture row to inspect SP-1 controls and LEDs.',
    };
    this.phase = 0;
    this.rafId = null;
    this.lastFrameTime = 0;
    this.lastRenderTime = 0;
    this.els = {
      buttons: {},
      faders: [],
      faderThumbs: [],
      trackLeds: [],
      sideLeds: [],
    };

    this._buildSvg();
    this._bindLifecycle();
    this._syncLoopState();
  }

  _bindInteractive(node, controlId, ariaLabel) {
    node.setAttribute('tabindex', '0');
    node.setAttribute('role', 'button');
    node.setAttribute('aria-label', ariaLabel);
    node.addEventListener('click', () => this.onControlClick(controlId));
    node.addEventListener('keydown', (evt) => {
      if (evt.key === 'Enter' || evt.key === ' ') {
        evt.preventDefault();
        this.onControlClick(controlId);
      }
    });
  }

  _buildSvg() {
    this.container.innerHTML = '';

    const svg = el('svg', {
      viewBox: '0 0 260 400',
      role: 'group',
      'aria-label': 'Interactive Teenage Engineering SP-1 hardware faceplate diagram',
    });

    const defs = el('defs', {}, [
      el('filter', { id: 'sp1-led-glow', x: '-60%', y: '-60%', width: '220%', height: '220%' }, [
        el('feGaussianBlur', { stdDeviation: '2.6', result: 'blur' }),
        el('feMerge', {}, [
          el('feMergeNode', { in: 'blur' }),
          el('feMergeNode', { in: 'SourceGraphic' }),
        ]),
      ]),
    ]);
    svg.appendChild(defs);

    // Top port annotations (USB-C + 3.5mm)
    svg.appendChild(el('rect', { x: 86, y: 4, width: 34, height: 6, rx: 3, fill: 'var(--hw-slot)' }));
    svg.appendChild(el('text', { x: 103, y: 20, 'text-anchor': 'middle', fill: 'var(--ink-muted)', 'font-family': 'var(--font-mono)', 'font-size': '7.5' }, ['USB-C']));
    svg.appendChild(el('circle', { cx: 170, cy: 7, r: 4, fill: 'var(--hw-slot)' }));
    svg.appendChild(el('text', { x: 170, y: 20, 'text-anchor': 'middle', fill: 'var(--ink-muted)', 'font-family': 'var(--font-mono)', 'font-size': '7.5' }, ['3.5MM']));

    // Outer Chassis
    svg.appendChild(el('rect', {
      x: 16,
      y: 26,
      width: 228,
      height: 360,
      rx: 22,
      fill: 'var(--hw-body)',
      stroke: 'var(--hw-body-edge)',
      'stroke-width': '2',
    }));

    // Subtle inner machining perimeter
    svg.appendChild(el('rect', {
      x: 24,
      y: 34,
      width: 212,
      height: 344,
      rx: 16,
      fill: 'none',
      stroke: 'var(--border-subtle)',
      'stroke-width': '1',
    }));

    // Subtle top silkscreen
    svg.appendChild(el('text', {
      x: 38,
      y: 52,
      fill: 'var(--ink-muted)',
      'font-family': 'var(--font-mono)',
      'font-size': '8.5',
      'font-weight': '600',
      'letter-spacing': '0.08em',
    }, ['SP-1 // TAKT']));

    // 4 Analog Fader Sliders (F1-F4) + Track LEDs + Track Buttons (T1-T4)
    const faderXs = [54, 102, 150, 198];
    faderXs.forEach((cx, i) => {
      const faderGroup = el('g', {
        class: 'hw-interactive',
        'data-control': `F${i + 1}`,
      });

      faderGroup.appendChild(el('text', {
        x: cx,
        y: 68,
        'text-anchor': 'middle',
        fill: 'var(--ink-muted)',
        'font-family': 'var(--font-mono)',
        'font-size': '8.5',
        'font-weight': '600',
      }, [`F${i + 1}`]));

      const bay = el('rect', {
        x: cx - 14,
        y: 74,
        width: 28,
        height: 118,
        rx: 6,
        fill: 'var(--hw-recess)',
        stroke: 'var(--border-subtle)',
        'stroke-width': '1',
      });
      faderGroup.appendChild(bay);

      faderGroup.appendChild(el('line', {
        x1: cx - 10,
        y1: 133,
        x2: cx + 10,
        y2: 133,
        stroke: 'var(--border-strong)',
        'stroke-width': '1',
      }));

      faderGroup.appendChild(el('rect', {
        x: cx - 2.5,
        y: 84,
        width: 5,
        height: 98,
        rx: 2.5,
        fill: 'var(--hw-slot)',
      }));

      const thumb = el('rect', {
        x: cx - 10,
        y: 124,
        width: 20,
        height: 14,
        rx: 3,
        fill: 'var(--hw-btn)',
        stroke: 'var(--hw-btn-border)',
        'stroke-width': '1.2',
      });
      faderGroup.appendChild(thumb);

      this._bindInteractive(faderGroup, `F${i + 1}`, `Inspect Fader ${i + 1} control`);
      svg.appendChild(faderGroup);
      this.els.faders.push(bay);
      this.els.faderThumbs.push(thumb);

      const ledGlow = el('circle', {
        cx,
        cy: 208,
        r: 4.5,
        fill: 'var(--hw-led-off)',
        stroke: 'var(--border-strong)',
        'stroke-width': '0.8',
      });
      svg.appendChild(ledGlow);
      this.els.trackLeds.push(ledGlow);

      const btnG = el('g', {
        class: 'hw-interactive',
        'data-control': `T${i + 1}`,
      });
      const btnRect = el('rect', {
        x: cx - 15,
        y: 222,
        width: 30,
        height: 28,
        rx: 7,
        fill: 'var(--hw-btn)',
        stroke: 'var(--hw-btn-border)',
        'stroke-width': '1.2',
      });
      const btnTxt = el('text', {
        x: cx,
        y: 240,
        'text-anchor': 'middle',
        fill: 'var(--hw-btn-text)',
        'font-family': 'var(--font-mono)',
        'font-size': '9.5',
        'font-weight': '700',
      }, [`T${i + 1}`]);
      btnG.appendChild(btnRect);
      btnG.appendChild(btnTxt);
      this._bindInteractive(btnG, `T${i + 1}`, `Inspect Track ${i + 1} button`);
      svg.appendChild(btnG);
      this.els.buttons[`T${i + 1}`] = { rect: btnRect, text: btnTxt };
    });

    svg.appendChild(el('line', {
      x1: 36,
      y1: 266,
      x2: 224,
      y2: 266,
      stroke: 'var(--border-subtle)',
      'stroke-width': '1',
    }));

    const mkBtn = (id, x, y, w, h, label, ariaLabel, rx = 8) => {
      const g = el('g', { class: 'hw-interactive', 'data-control': id });
      const rect = el('rect', {
        x,
        y,
        width: w,
        height: h,
        rx,
        fill: 'var(--hw-btn)',
        stroke: 'var(--hw-btn-border)',
        'stroke-width': '1.2',
      });
      const text = el('text', {
        x: x + w / 2,
        y: y + h / 2 + 3.5,
        'text-anchor': 'middle',
        fill: 'var(--hw-btn-text)',
        'font-family': 'var(--font-mono)',
        'font-size': '9',
        'font-weight': '700',
      }, [label]);
      g.appendChild(rect);
      g.appendChild(text);
      this._bindInteractive(g, id, ariaLabel);
      svg.appendChild(g);
      this.els.buttons[id] = { rect, text };
    };

    mkBtn('VOL_UP', 38, 282, 42, 34, 'VOL +', 'Inspect Volume Up button', 7);
    mkBtn('VOL_DN', 38, 322, 42, 34, 'VOL −', 'Inspect Volume Down button', 7);
    mkBtn('RWD', 92, 322, 42, 34, '« RWD', 'Inspect Rewind rocker button', 7);
    mkBtn('FWD', 138, 322, 42, 34, 'FWD »', 'Inspect Fast Forward rocker button', 7);
    mkBtn('PLAY', 92, 282, 88, 34, '▶ PLAY', 'Inspect Play transport button', 7);

    svg.appendChild(el('text', {
      x: 205,
      y: 280,
      'text-anchor': 'middle',
      fill: 'var(--ink-muted)',
      'font-family': 'var(--font-mono)',
      'font-size': '7',
    }, ['SIDE LED']));

    const sideLedYs = [292, 304, 316, 328];
    sideLedYs.forEach((cy) => {
      const sLed = el('circle', {
        cx: 205,
        cy,
        r: 3.6,
        fill: 'var(--hw-led-off)',
        stroke: 'var(--border-strong)',
        'stroke-width': '0.8',
      });
      svg.appendChild(sLed);
      this.els.sideLeds.push(sLed);
    });

    mkBtn('FN', 186, 340, 38, 26, '•• FN', 'Inspect Function button', 13);

    for (let row = 0; row < 2; row += 1) {
      for (let col = 0; col < 5; col += 1) {
        svg.appendChild(el('circle', {
          cx: 98 + col * 15,
          cy: 368 + row * 6,
          r: 1.2,
          fill: 'var(--hw-slot)',
        }));
      }
    }

    this.container.appendChild(svg);
    this._applyStaticHighlights();
    this._renderLeds();
  }

  _bindLifecycle() {
    if ('IntersectionObserver' in window) {
      this._io = new IntersectionObserver(
        (entries) => {
          this.isInView = Boolean(entries[0]?.isIntersecting);
          this._syncLoopState();
        },
        { threshold: 0.05 },
      );
      this._io.observe(this.container);
    }

    document.addEventListener('visibilitychange', () => {
      this.isDocVisible = !document.hidden;
      this._syncLoopState();
    });
  }

  _syncLoopState() {
    const shouldRun = !this.reducedMotion && this.isInView && this.isDocVisible;
    if (shouldRun && this.rafId === null) {
      this.lastFrameTime = performance.now();
      this.lastRenderTime = 0;
      const tick = (now) => {
        const dt = Math.min(0.25, (now - this.lastFrameTime) / 1000);
        this.lastFrameTime = now;
        this.phase += dt;
        if (now - this.lastRenderTime >= LED_FRAME_INTERVAL_MS) {
          this.lastRenderTime = now;
          this._renderLeds();
        }
        this.rafId = requestAnimationFrame(tick);
      };
      this.rafId = requestAnimationFrame(tick);
    } else if (!shouldRun && this.rafId !== null) {
      cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
  }

  setState(next) {
    this.state = { ...this.state, ...next };
    this._applyStaticHighlights();
    this._renderLeds();
  }

  _applyStaticHighlights() {
    const activeBtns = new Set(this.state.buttons || []);
    const activeFaders = new Set(this.state.faders || []);
    const val = typeof this.state.value === 'number' ? this.state.value : 0.65;
    const norm = this.state.meterStyle === 'base2'
      ? Math.min(1, Math.max(0, val / 16))
      : this.state.meterStyle === 'discrete'
        ? Math.min(1, Math.max(0, val / Math.max(1, (this.state.slots || 4) - 1)))
        : Math.min(1, Math.max(0, val));

    for (const [id, refs] of Object.entries(this.els.buttons)) {
      const isOn = activeBtns.has(id);
      refs.rect.setAttribute('fill', isOn ? 'var(--accent)' : 'var(--hw-btn)');
      refs.rect.setAttribute('stroke', isOn ? 'var(--accent)' : 'var(--hw-btn-border)');
      refs.text.setAttribute('fill', isOn ? 'var(--accent-ink)' : 'var(--hw-btn-text)');
    }

    this.els.faders.forEach((bay, idx) => {
      const isOn = activeFaders.has(idx);
      bay.setAttribute('stroke', isOn ? 'var(--accent)' : 'var(--border-subtle)');
      bay.setAttribute('stroke-width', isOn ? '1.8' : '1');

      const thumb = this.els.faderThumbs[idx];
      const defaultPos = [0.68, 0.52, 0.4, 0.62][idx];
      const pos = isOn ? norm : defaultPos;
      const y = 168 - pos * 84;
      thumb.setAttribute('y', y.toFixed(1));
      thumb.setAttribute('fill', isOn ? 'var(--accent)' : 'var(--hw-btn)');
      thumb.setAttribute('stroke', isOn ? 'var(--accent)' : 'var(--hw-btn-border)');
    });
  }

  _renderLeds() {
    const trackLevels = computeTrackMeterLeds(
      this.state.meterStyle || 'triggers',
      this.state.value ?? 0.65,
      this.state.slots || 4,
      this.phase,
    );

    this.els.trackLeds.forEach((led, idx) => {
      const lvl = trackLevels[idx] ?? 0.08;
      if (lvl > 0.22) {
        led.setAttribute('fill', 'var(--hw-led-on)');
        led.setAttribute('fill-opacity', Math.min(1, 0.3 + lvl * 0.7).toFixed(2));
        led.setAttribute('stroke', 'var(--hw-led-on)');
        led.setAttribute('filter', 'url(#sp1-led-glow)');
      } else {
        led.setAttribute('fill', 'var(--hw-led-off)');
        led.setAttribute('fill-opacity', '1');
        led.setAttribute('stroke', 'var(--border-strong)');
        led.removeAttribute('filter');
      }
    });

    const modeLeds = new Set(this.state.modeSideLeds || [0]);
    const beatIdx = Math.floor(this.phase * 2) % 4;
    this.els.sideLeds.forEach((led, idx) => {
      const isMode = modeLeds.has(idx);
      const isBeat = !this.reducedMotion && idx === beatIdx;
      if (isMode) {
        led.setAttribute('fill', 'var(--hw-led-on)');
        led.setAttribute('fill-opacity', '1');
        led.setAttribute('stroke', 'var(--hw-led-on)');
        led.setAttribute('filter', 'url(#sp1-led-glow)');
      } else if (isBeat) {
        led.setAttribute('fill', 'var(--hw-led-on)');
        led.setAttribute('fill-opacity', '0.32');
        led.setAttribute('stroke', 'var(--border-strong)');
        led.removeAttribute('filter');
      } else {
        led.setAttribute('fill', 'var(--hw-led-off)');
        led.setAttribute('fill-opacity', '1');
        led.setAttribute('stroke', 'var(--border-strong)');
        led.removeAttribute('filter');
      }
    });
  }
}
