/**
 * Hybrid GitHub Release Loader:
 * 1. Immediately reads build-time baked data/release.json (zero API latency / rate limit).
 * 2. Performs a sessionStorage-cached (10 min TTL) background refresh against the
 *    GitHub Releases API (including prereleases) so fresh releases surface immediately
 *    even before Pages finishes redeploying, without exhausting unauthenticated IP quotas.
 * 3. Falls back gracefully to GitHub Releases + passing CI Actions artifacts when no
 *    v* release tag exists yet.
 */

import { REPO } from '../data/shared.js';

const CACHE_KEY = `takt-release-api:${REPO.owner}/${REPO.name}`;
const CACHE_TTL_MS = 10 * 60 * 1000;

const FALLBACK_MANIFEST = {
  repo: `${REPO.owner}/${REPO.name}`,
  generated_at: null,
  release: null,
  ci_workflow_url: REPO.ciUrl,
  releases_url: REPO.releasesUrl,
  assets: {},
};

function isHttpsUrl(url) {
  if (typeof url !== 'string') return false;
  try {
    return new URL(url).protocol === 'https:';
  } catch {
    return false;
  }
}

function normalizeApiRelease(rel) {
  if (!rel || !Array.isArray(rel.assets)) return null;
  const assets = {};
  for (const asset of rel.assets) {
    if (!asset?.name || !isHttpsUrl(asset.browser_download_url)) continue;
    assets[asset.name] = {
      name: asset.name,
      url: asset.browser_download_url,
      size: asset.size || 0,
      sha256: null,
    };
  }
  return {
    repo: `${REPO.owner}/${REPO.name}`,
    generated_at: new Date().toISOString(),
    release: {
      tag: rel.tag_name,
      name: rel.name || rel.tag_name,
      url: isHttpsUrl(rel.html_url) ? rel.html_url : REPO.releasesUrl,
      prerelease: Boolean(rel.prerelease),
      published_at: rel.published_at || rel.created_at || null,
    },
    ci_workflow_url: REPO.ciUrl,
    releases_url: REPO.releasesUrl,
    assets,
  };
}

function mergeBakedDigests(baked, live) {
  if (baked.release && live.release && baked.release.tag === live.release.tag && baked.assets) {
    for (const [name, meta] of Object.entries(live.assets)) {
      if (baked.assets[name] && baked.assets[name].sha256) {
        meta.sha256 = baked.assets[name].sha256;
      }
    }
  }
  return live;
}

function readCachedLive() {
  try {
    const raw = sessionStorage.getItem(CACHE_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    if (!parsed || typeof parsed.ts !== 'number' || Date.now() - parsed.ts > CACHE_TTL_MS) {
      return null;
    }
    return parsed.data || null;
  } catch {
    return null;
  }
}

function writeCachedLive(data) {
  try {
    sessionStorage.setItem(CACHE_KEY, JSON.stringify({ ts: Date.now(), data }));
  } catch {
    // Ignore quota or private-mode sessionStorage errors.
  }
}

function shouldUseCandidate(baked, candidate) {
  if (!candidate || !candidate.release) return false;
  if (!baked || !baked.release) return true;
  if (candidate.release.tag === baked.release.tag) return true;

  const candTs = Date.parse(candidate.release.published_at || '');
  const bakedTs = Date.parse(baked.release.published_at || '');
  if (Number.isFinite(candTs) && Number.isFinite(bakedTs)) {
    return candTs > bakedTs;
  }
  return Number.isFinite(candTs) && !Number.isFinite(bakedTs);
}

export async function loadReleaseManifest(onUpdate) {
  let baked = FALLBACK_MANIFEST;

  try {
    const res = await fetch('data/release.json', { cache: 'no-cache' });
    if (res.ok) {
      baked = await res.json();
    }
  } catch {
    // Offline or file:// preview: stick with fallback manifest.
  }

  onUpdate(baked);

  const cached = readCachedLive();
  if (cached) {
    if (shouldUseCandidate(baked, cached)) {
      onUpdate(mergeBakedDigests(baked, cached));
    }
    return;
  }

  try {
    const apiRes = await fetch(
      `https://api.github.com/repos/${REPO.owner}/${REPO.name}/releases?per_page=5`,
      { headers: { Accept: 'application/vnd.github+json' } },
    );
    if (!apiRes.ok) return;
    const releases = await apiRes.json();
    if (!Array.isArray(releases)) return;

    const latest = releases.find((r) => !r.draft);
    if (!latest) {
      writeCachedLive({ release: null });
      return;
    }

    const live = normalizeApiRelease(latest);
    if (!live) return;

    writeCachedLive(live);
    if (shouldUseCandidate(baked, live)) {
      onUpdate(mergeBakedDigests(baked, live));
    }
  } catch {
    // Silent fallback to baked manifest on network error or rate limit.
  }
}

export function formatBytes(bytes) {
  if (!bytes || bytes <= 0) return '';
  const kb = bytes / 1024;
  return kb >= 1024 ? `${(kb / 1024).toFixed(2)} MB` : `${Math.round(kb)} KB`;
}

export function formatDate(iso) {
  if (!iso) return '';
  try {
    return new Date(iso).toLocaleDateString('en-US', {
      year: 'numeric',
      month: 'short',
      day: 'numeric',
    });
  } catch {
    return '';
  }
}
