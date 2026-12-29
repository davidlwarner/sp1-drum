/**
 * Hybrid GitHub Release Loader:
 * 1. Immediately reads build-time baked data/release.json (zero API latency / rate limit).
 * 2. Performs a background refresh against GitHub Releases API (including prereleases)
 *    so fresh releases surface immediately even before Pages finishes redeploying.
 * 3. Falls back gracefully to GitHub Releases + passing CI Actions artifacts when no
 *    v* release tag exists yet.
 */

import { REPO } from '../data/shared.js';

const FALLBACK_MANIFEST = {
  repo: `${REPO.owner}/${REPO.name}`,
  generated_at: null,
  release: null,
  ci_workflow_url: REPO.ciUrl,
  releases_url: REPO.releasesUrl,
  assets: {},
};

function normalizeApiRelease(rel) {
  if (!rel || !Array.isArray(rel.assets)) return null;
  const assets = {};
  for (const asset of rel.assets) {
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
      url: rel.html_url,
      prerelease: Boolean(rel.prerelease),
      published_at: rel.published_at || rel.created_at || null,
    },
    ci_workflow_url: REPO.ciUrl,
    releases_url: REPO.releasesUrl,
    assets,
  };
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

  // Background check for any newer release than what was baked at deploy time.
  try {
    const apiRes = await fetch(
      `https://api.github.com/repos/${REPO.owner}/${REPO.name}/releases?per_page=5`,
      { headers: { Accept: 'application/vnd.github+json' } },
    );
    if (!apiRes.ok) return;
    const releases = await apiRes.json();
    if (!Array.isArray(releases)) return;

    const latest = releases.find((r) => !r.draft);
    if (!latest) return;

    const live = normalizeApiRelease(latest);
    if (!live) return;

    // Preserve baked SHA-256 digests when the tag matches (browser CORS blocks
    // reading raw .sha256 release asset redirects directly).
    if (baked.release && baked.release.tag === live.release.tag && baked.assets) {
      for (const [name, meta] of Object.entries(live.assets)) {
        if (baked.assets[name] && baked.assets[name].sha256) {
          meta.sha256 = baked.assets[name].sha256;
        }
      }
    }

    onUpdate(live);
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
