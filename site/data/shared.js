export const REPO = {
  owner: 'davidlwarner',
  name: 'takt',
  url: 'https://github.com/davidlwarner/takt',
  releasesUrl: 'https://github.com/davidlwarner/takt/releases',
  ciUrl: 'https://github.com/davidlwarner/takt/actions/workflows/ci.yml',
  solderlessUrl: 'https://solderless.engineering/',
  siteUrl: 'https://davidlwarner.github.io/takt/',
};

export const GLOBAL_CONTROLS = [
  {
    control: 'Play',
    behavior: 'Standalone Master Transport Start / Stop',
    note: 'Strictly standalone — shares the AIN0 resistor ladder with T1–T4, so Play is never used in chords.',
    buttons: ['PLAY'],
  },
  {
    control: 'Vol- / Vol+',
    behavior: '100% Standalone Master Output Volume (±8 steps across 0..127, boot default 64)',
    note: 'Shows an 800 ms vertical bar on the 4 Side LEDs. Zero button combinations.',
    buttons: ['VOL_DN', 'VOL_UP'],
  },
  {
    control: 'Short-Press Function (••)',
    behavior: 'Cycle Modes 1 → 2 → 3 → 4 → 5 → 1 (< 200 ms tap)',
    note: 'Triggers a 1.68 s Side LED Mode Toast (1.2 s solid + 2× blinks). Mode 5 lights bookend LEDs 1 + 4.',
    buttons: ['FN'],
  },
  {
    control: 'Hold Function (••) — Playing',
    behavior: 'Live Performance Overlay (Dub Siren on takt-drum · Dub Moves on takt-dub · SP-404 MFX on takt-hiphop)',
    note: 'Shutdown timer is suppressed while playing. Press Play to stop before powering off.',
    buttons: ['FN'],
  },
  {
    control: 'Hold Function (••) — Stopped',
    behavior: '3.0 s hold enters graceful SYSTEM_OFF · 1.5 s hold wakes safely on battery',
    note: 'Cleanly mutes CS42L42 + TAS2505 codecs, stops oscillators & clears PWM LEDs before sleep.',
    buttons: ['FN'],
  },
];

export const SIDE_LED_STACK = [
  { priority: '1', name: 'Master Volume HUD', duration: '800 ms', detail: 'Progressive vertical bar on Vol- / Vol+ (Side LED 1 → 4).' },
  { priority: '2', name: 'Mode Change Toast', duration: '1.68 s', detail: 'Active Mode LED solid for 1.2 s + 2× 120 ms blinks (Mode 5 = LEDs 1 + 4).' },
  { priority: '3', name: '4-Beat Clock Chaser', duration: 'Playing', detail: 'Steps Side LED 1 → 2 → 3 → 4 on quarter notes (brighter on Beat 1; dim 16/255 floor when locked to external USB MIDI clock).' },
  { priority: '4', name: 'Battery Level Bar', duration: '3.0 s', detail: 'Shown on boot, stop, or USB plug/unplug (top active LED breathes while charging over USB-C).' },
  { priority: '5', name: 'Stopped Resting Glow', duration: 'Idle', detail: 'Quiet 48/255 glow on the active Mode LED so you always know which layer you are on.' },
];

export const TRACK_LED_METERS = [
  {
    id: 'unbalanced',
    name: 'UNBALANCED_BAR',
    summary: 'Smooth 0..100% brightness fill across Track LEDs 1 → 4.',
    examples: 'Levels, Swing, Delay Sends, Hit Probability, Bitcrusher, Macros.',
  },
  {
    id: 'middle',
    name: 'MIDDLE_BALANCED',
    summary: 'Center pair (LED 2 + 3) glows symmetrically at exact detent; leans left (2 → 1) or right (3 → 4).',
    examples: 'Dilla Offset (±35 ms), BPM around 120, Track Tone (LP↔HP), Stereo Pan, DJ Isolator.',
  },
  {
    id: 'base2',
    name: 'BASE2_COUNTER',
    summary: '4-bit Mod-16 binary (MSB → LSB) for exact integer counts 0..32 (0, 16, 32 = 0000; 1, 17 = 0001; 5 = 0101; 15 = 1111).',
    examples: 'Euclidean Hits (k), Step Length (n), Rotation (rot), Semitone Root.',
  },
  {
    id: 'discrete',
    name: 'DISCRETE_SELECT',
    summary: 'Crisp stepped slot indicator for discrete choices (4, 5, 6, or 7 positions).',
    examples: 'Track Clock Speed (0.25×..2×), Synth/Dub Kits, Delay Routes & Tempo Divisions.',
  },
];

export const FLASH_PREFLIGHT = [
  {
    tone: 'warn',
    title: 'One-Way Trip Off Stock TE Firmware',
    body: 'The SP-1 factory bootloader is write-only, and there is currently no public way to restore the original Teenage Engineering Stem Player firmware once overwritten. You can, however, freely swap between takt-drum, takt-dub, takt-hiphop, Wakes, feldd, sp1-tape-looper, or any other custom firmware anytime via T1+T4.',
  },
  {
    tone: 'info',
    title: 'Chromium Browser + Data USB-C Cable',
    body: 'solderless.engineering uses Web Serial, which works in Chrome, Edge, or Brave on desktop (not Safari or Firefox). Use a USB-C cable that carries data—many charge-only cables will not enumerate the bootloader.',
  },
  {
    tone: 'info',
    title: 'Early Alpha Community Firmware',
    body: 'takt is an open-source, MIT-licensed community instrument unaffiliated with Teenage Engineering. Flash at your own risk—and inspect our automated CI Anti-Brick Safety Gates below for full transparency.',
  },
];

export const FLASH_STEPS = [
  {
    step: '01',
    title: 'Download your firmware binary',
    body: 'Download takt-drum.bin, takt-dub.bin, or takt-hiphop.bin (and optionally its .sha256 file) from the Downloads section above. Keep the file somewhere easy to find.',
    tip: 'Want to verify file integrity before flashing? Expand the SHA-256 verification commands below.',
  },
  {
    step: '02',
    title: 'Power the SP-1 completely off',
    body: 'If your SP-1 is currently running takt (or another custom firmware), press Play to stop playback first, then hold Function (••) for 3 full seconds until all LEDs fade out into SYSTEM_OFF.',
    tip: 'On takt, holding Function while playing fires the flavor’s Live Performance Overlay (Dub Siren, Dub Moves, or SP-404 MFX) instead of powering off—always stop playback first.',
  },
  {
    step: '03',
    title: 'Enter T1+T4 Bootloader Mode (60 s window)',
    body: 'Press and hold Track 1 (T1) and Track 4 (T4) together—do NOT press Function. While keeping T1 + T4 held down, plug the USB-C cable into your computer. Release once all 4 Track LEDs glow solid.',
    tip: 'The factory bootloader stays active for 60 seconds waiting for Web Serial. If it times out, unplug, hold T1+T4 again, and reconnect.',
  },
  {
    step: '04',
    title: 'Flash via solderless.engineering',
    body: 'Open https://solderless.engineering/ in Chrome, Edge, or Brave. Launch the Firmware Utility app from the launcher, click Connect to pick your SP-1 serial port, select your .bin file, and click Flash.',
    tip: 'Leave the USB-C cable undisturbed until flashing reports 100% complete.',
  },
  {
    step: '05',
    title: 'Unplug, wake & make noise',
    body: 'Disconnect USB-C (or stay plugged in for USB-C MIDI). On battery, hold Function (••) for 1.5 seconds (watch Side LEDs 1 → 4 fill progressively) until the boot sweep plays. Press Play to start the groove!',
    tip: 'Default boot volume is a safe mid-level (64/127). Use Vol+ / Vol- anytime to adjust headphones or the built-in speaker.',
  },
];

export const ANTI_BRICK_GATES = [
  {
    check: 'slot0_partition @ 0x00020000',
    detail: 'CONFIG_USE_DT_CODE_PARTITION=y links every build strictly inside 0x00020000–0x000FEFFF. The protected 128 KB TE recovery bootloader (0x00000–0x1FFFF) is never touched.',
  },
  {
    check: 'Zero NVMC Flash-Write Symbols',
    detail: 'CI runs arm-zephyr-eabi-nm on every ELF and fails the build if any nrf_nvmc_* or nrfx_nvmc_* symbol is linked.',
  },
  {
    check: 'Vector Table & Memory Gates',
    detail: 'Automated Python audit verifies valid nRF52840 SRAM MSP, Thumb Reset_Handler inside slot0, ≤ 128 KB SRAM (of 256 KB), and ≤ 892 KB Flash.',
  },
  {
    check: 'Watchdog & Cold-Reboot Safety',
    detail: 'Hardware NRF_WDT0 (2 s timeout) + strong k_sys_fatal_error_handler() ensures faults cleanly reboot instead of hanging or crash-looping.',
  },
];

export const CREDITS = [
  {
    name: 'ericlewis/sp1-midi',
    author: 'Eric Lewis',
    license: 'MIT License',
    url: 'https://github.com/ericlewis/sp1-midi',
    role: 'Upstream Zephyr RTOS Board Support Package (BSP) foundation — stem_player Devicetree, CS42L42 & TAS2505 codec drivers, BQ24232 charger, PowerManager, Watchdog, ResetBreadcrumbs, and app skeleton.',
  },
  {
    name: 'timknapen/SP-1-dev',
    author: 'Tim Knapen',
    license: 'Open-Source Hardware Docs',
    url: 'https://github.com/timknapen/SP-1-dev',
    role: 'Reverse-engineered SP-1 nRF52840 pinouts, SAADC fader & resistor-ladder thresholds (AIN0/AIN1), PWM2/PWM3 LED mapping, and T1+T4 USB-C recovery documentation.',
  },
  {
    name: 'solderless.engineering',
    author: 'Tim Knapen & Contributors',
    license: 'Community Web Tooling',
    url: 'https://solderless.engineering/',
    role: 'Browser-based Web Serial Firmware Utility, Stem Loader, and Device Info launcher that makes flashing custom SP-1 firmware accessible without soldering an SWD header.',
  },
  {
    name: 'chattock/sp1-tape-looper',
    author: 'Charlie Shattock',
    license: 'MIT License',
    url: 'https://github.com/chattock/sp1-tape-looper',
    role: 'SP-1 hardware findings and Zephyr real-time audio/USB experimental reference.',
  },
  {
    name: 'Worldwave/Wakes',
    author: 'Worldwave (Adara Barami) & Contributors',
    license: 'MIT License',
    url: 'https://github.com/Worldwave/Wakes',
    role: 'Architectural reference for 48 kHz I2S0 EasyDMA block streaming (96-frame / 2.0 ms stereo slabs), CS42L42/TAS2505 lifecycle management, and nRF52840 USBD performance.',
  },
  {
    name: 'SP-1 Knowledgebase Skill',
    author: 'dot-Justin',
    license: 'Community Reference Archive',
    url: 'https://github.com/dot-Justin/SP-1-knowledgebase-skill',
    role: 'Curated, citation-backed synthesis of SP-1 hardware findings, bootloader CDC protocol details, and community corrections.',
  },
  {
    name: 'The Zephyr Project',
    author: 'Zephyr RTOS v4.3.1',
    license: 'Apache-2.0 License',
    url: 'https://www.zephyrproject.org/',
    role: 'Real-time operating system, Devicetree infrastructure, Nordic nRF52840 HAL, I2S/SAADC/PWM drivers, and USB MIDI 2.0 UMP stack.',
  },
  {
    name: 'DSP & Rhythm Foundations',
    author: 'Andrew Simper (Cytomic) & Godfried Toussaint',
    license: 'Academic / Technical Papers',
    url: 'https://cytomic.com/',
    role: 'Clean-room C11 implementations inspired by Godfried Toussaint’s Bjorklund Euclidean rhythm paper (2005) and Andrew Simper’s linear Trapezoidal Integrated State-Variable Filter (TPT SVF, 2013).',
  },
  {
    name: 'SP-1 Hardware Community',
    author: 'murray, JoseJX, Lines, Elektronauts & Discord',
    license: 'Community Research',
    url: 'https://github.com/davidlwarner/takt/blob/main/ATTRIBUTION.md',
    role: 'Years of collaborative reverse engineering—from murray’s January 2025 nRF52840 APPROTECT glitch breakthrough to countless hardware testers and builders keeping these orphaned prototypes making music.',
  },
];
