/**
 * Tactile Hardware-Styled Audio Demo Mini-Player.
 * Ensures only one DSP audio preview plays at a time, syncs UI strictly to media
 * events, and supports full keyboard seeking on the progress slider.
 */

let activeAudio = null;

function esc(str) {
  return String(str)
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function formatTime(sec) {
  if (!Number.isFinite(sec) || sec < 0) return '0:00';
  const m = Math.floor(sec / 60);
  const s = Math.floor(sec % 60);
  return `${m}:${String(s).padStart(2, '0')}`;
}

export function createAudioPlayer(demo) {
  const wrap = document.createElement('div');
  wrap.className = 'audio-player';
  wrap.dataset.demoId = demo.id;

  const audio = new Audio(demo.src);
  audio.preload = 'metadata';

  wrap.innerHTML = `
    <button type="button" class="audio-play-btn" aria-label="Play ${esc(demo.title)}">
      <svg width="12" height="12" viewBox="0 0 12 12" fill="currentColor" aria-hidden="true">
        <polygon points="2,1 11,6 2,11"></polygon>
      </svg>
    </button>
    <div class="audio-meta">
      <div class="audio-title-row">
        <span class="audio-title">${esc(demo.title)}</span>
      </div>
      <div class="audio-sub">${esc(demo.subtitle)}</div>
      <div class="audio-progress" role="slider" aria-label="Seek ${esc(demo.title)}" aria-valuemin="0" aria-valuemax="100" aria-valuenow="0" tabindex="0">
        <div class="audio-progress-fill"></div>
      </div>
    </div>
    <span class="audio-time">${esc(demo.duration)}</span>
  `;

  const btn = wrap.querySelector('.audio-play-btn');
  const progressBar = wrap.querySelector('.audio-progress');
  const progressFill = wrap.querySelector('.audio-progress-fill');
  const timeEl = wrap.querySelector('.audio-time');

  const setPlayingUi = (playing) => {
    wrap.classList.toggle('is-playing', playing);
    btn.setAttribute('aria-label', `${playing ? 'Pause' : 'Play'} ${demo.title}`);
    btn.innerHTML = playing
      ? '<svg width="11" height="11" viewBox="0 0 12 12" fill="currentColor" aria-hidden="true"><rect x="1.5" y="1" width="3.2" height="10"></rect><rect x="7.3" y="1" width="3.2" height="10"></rect></svg>'
      : '<svg width="12" height="12" viewBox="0 0 12 12" fill="currentColor" aria-hidden="true"><polygon points="2,1 11,6 2,11"></polygon></svg>';
  };

  const syncProgressUi = () => {
    if (!Number.isFinite(audio.duration) || audio.duration <= 0) return;
    const pct = Math.max(0, Math.min(100, (audio.currentTime / audio.duration) * 100));
    progressFill.style.width = `${pct.toFixed(1)}%`;
    progressBar.setAttribute('aria-valuenow', String(Math.round(pct)));
    timeEl.textContent = `${formatTime(audio.currentTime)} / ${formatTime(audio.duration)}`;
  };

  btn.addEventListener('click', () => {
    if (audio.paused) {
      if (activeAudio && activeAudio !== audio) {
        activeAudio.pause();
      }
      const playPromise = audio.play();
      if (playPromise && typeof playPromise.catch === 'function') {
        playPromise.catch(() => {
          setPlayingUi(false);
          if (activeAudio === audio) activeAudio = null;
        });
      }
    } else {
      audio.pause();
    }
  });

  audio.addEventListener('play', () => {
    if (activeAudio && activeAudio !== audio) {
      activeAudio.pause();
    }
    activeAudio = audio;
    setPlayingUi(true);
  });

  audio.addEventListener('pause', () => {
    setPlayingUi(false);
    if (activeAudio === audio) activeAudio = null;
  });

  audio.addEventListener('error', () => {
    setPlayingUi(false);
    if (activeAudio === audio) activeAudio = null;
  });

  audio.addEventListener('ended', () => {
    setPlayingUi(false);
    if (activeAudio === audio) activeAudio = null;
    progressFill.style.width = '0%';
    progressBar.setAttribute('aria-valuenow', '0');
    timeEl.textContent = Number.isFinite(audio.duration) && audio.duration > 0
      ? formatTime(audio.duration)
      : demo.duration;
  });

  audio.addEventListener('loadedmetadata', () => {
    if (Number.isFinite(audio.duration) && audio.duration > 0) {
      timeEl.textContent = formatTime(audio.duration);
    }
  });

  audio.addEventListener('timeupdate', syncProgressUi);

  progressBar.addEventListener('click', (evt) => {
    if (!Number.isFinite(audio.duration) || audio.duration <= 0) return;
    const rect = progressBar.getBoundingClientRect();
    const ratio = Math.max(0, Math.min(1, (evt.clientX - rect.left) / rect.width));
    audio.currentTime = ratio * audio.duration;
    syncProgressUi();
  });

  progressBar.addEventListener('keydown', (evt) => {
    if (!Number.isFinite(audio.duration) || audio.duration <= 0) return;
    let nextTime = null;
    if (evt.key === 'ArrowLeft' || evt.key === 'ArrowDown') {
      nextTime = Math.max(0, audio.currentTime - 1);
    } else if (evt.key === 'ArrowRight' || evt.key === 'ArrowUp') {
      nextTime = Math.min(audio.duration, audio.currentTime + 1);
    } else if (evt.key === 'PageDown') {
      nextTime = Math.max(0, audio.currentTime - 2);
    } else if (evt.key === 'PageUp') {
      nextTime = Math.min(audio.duration, audio.currentTime + 2);
    } else if (evt.key === 'Home') {
      nextTime = 0;
    } else if (evt.key === 'End') {
      nextTime = audio.duration;
    }

    if (nextTime !== null) {
      evt.preventDefault();
      audio.currentTime = nextTime;
      syncProgressUi();
    }
  });

  return wrap;
}
