---
layout: page
title: Solstice
titleTemplate: MPE synthesizer for Windows · Standalone and VST3
description: Solstice is a free MPE synthesizer for Windows with six sound sources, audio matching, and per-note expression. Available standalone and as a VST3 plug-in.
---

<script setup>
import GuideVideo from './.vitepress/theme/GuideVideo.vue'
import FeatureViews from './.vitepress/theme/FeatureViews.vue'

const engine = [
  {
    name: 'Six sound sources',
    text: 'A patch can combine wavetables, samples, granular synthesis, and noise. FM and ring modulation let one source change the tone of another.',
    image: 'hero-synth.png',
    alt: 'Six source waveforms around the output display'
  },
  {
    name: 'Modulation',
    text: 'Envelopes, LFOs, and custom curves give each note its own movement. One macro can control several parameters at once.',
    image: 'modulation-popup.png',
    alt: 'Modulation controls for a synth parameter'
  },
  {
    name: 'Filters and routing',
    text: 'Each layer has its own filter and sends. Two shared filters can shape several layers together while others pass through unchanged.',
    image: 'routing.png',
    alt: 'Routing matrix with sends to filters, effects, and the dry output'
  },
  {
    name: 'Two effects lanes',
    text: 'Effects run in series or in parallel. A bass layer can stay dry while a second layer echoes through delay and reverb.',
    image: 'effects.png',
    alt: 'Two effects lanes and controls for the selected effect'
  }
]

const performance = [
  {
    name: 'Per-note expression',
    text: 'An MPE controller or the on-screen Seaboard lets you bend one note in a chord and brighten another with pressure.',
    image: 'seaboard-playing.webp',
    alt: 'Seaboard with individual touches on the playing surface'
  },
  {
    name: 'Smart Chords',
    text: 'Try Dreamy to play a melody inside a chord. Press adds a seventh. Slide raises an inner note by an octave.',
    image: 'perform-chord.webp',
    alt: 'Smart Chords with chord shapes assigned to individual keys'
  },
  {
    name: 'Arpeggiator',
    text: 'Play notes in sequence or choose Chord Repeat to strike the whole chord on each hit. Set the order for each layer.',
    image: 'perform-pulse.webp',
    alt: 'Arpeggiator timing controls and active notes on the piano'
  },
  {
    name: 'Maqam tuning',
    text: 'Rast, Bayati, and Hijaz profiles change the intervals between notes. The keyboard shows the pitch offset for each key.',
    image: 'perform-maqam.webp',
    alt: 'Maqam tuning with pitch offsets above the keys'
  }
]
</script>

<main class="studio">
<header class="instrument">
  <div>
    <h1>A free MPE synth for Windows</h1>
    <p>Layer six sound sources, match a synth from a recording, and shape each note with touch.</p>
    <p>Standalone app and VST3 plug-in.</p>
    <div class="actions">
      <a class="download" href="https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe">
        <svg width="20" height="20" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" aria-hidden="true"><path d="M10 2v11m-5-5 5 5 5-5M3 13v4h14v-4"/></svg>
        Download for Windows
      </a>
      <a href="./guide/get-started">Get started</a>
    </div>
    <p class="release"><a href="./release-notes#public-dev-build">Signed Dev preview</a> · Windows 10 or 11 x64</p>
  </div>
  <div class="tour">
    <GuideVideo clip="Meet-Solstice" title="Meet Solstice (14:45)" poster="/images/hero-synth.png" />
    <a href="./guide/perform#play-six-short-hits-and-a-long-seventh">Get the Six Plus One rhythm pattern</a> ·
    <a href="./images/hero-synth.png">View the full Synth screenshot</a>
  </div>
</header>

<FeatureViews title="Inside the synth" :views="engine" />

<section class="prism">
  <a class="capture" href="./images/prism-heatmap.png">
    <img src="/images/prism-heatmap.png" loading="lazy" width="1461" height="972" alt="PRISM showing how the match score changes as it adjusts the patch">
  </a>
  <div>
    <h2>From a recording to a playable preset</h2>
    <p>Separate a WAV file or YouTube clip into stems. Select your instrument to detect its notes. PRISM compares two searches for a matching sound on your computer.</p>
    <p>It can adapt a factory preset or build a patch from scratch. You can edit the result and play your own melody.</p>
    <a href="./guide/prism">How PRISM works</a>
  </div>
</section>

<FeatureViews title="Expression and performance" :views="performance" />

<section class="library">
  <div>
    <h2>Presets and Soundpacks</h2>
    <p>Solstice plays and edits your Equator2 presets. The browser keeps factory sounds, personal presets, and playlists together.</p>
    <p>You can build and install Soundpacks with your own cover art.</p>
    <a href="./guide/find-and-save-presets">Preset library</a>
    <a href="./guide/manage-soundpacks">Soundpacks</a>
  </div>
  <div>
    <details>
      <summary>What do I need to play?</summary>
      <p>Use a 1280 × 720 display or larger. Play with a mouse, MIDI keyboard, or MPE controller.</p>
      <p><a href="./guide/get-started#install-solstice">Get the portable ZIP and checksums</a></p>
    </details>
    <details>
      <summary>Do I need ROLI Studio Player?</summary>
      <p>No. Solstice has its own synth engine. To use ROLI Studio Player 1.4.1, run <a href="./guide/get-started#configure-roli-studio-player">ROLI Setup</a>.</p>
    </details>
    <details>
      <summary>Which presets can I edit?</summary>
      <p>Edit presets in formats 2.0.6 through 2.0.11. Solstice opens them as 2.0.11. Older supported formats are read-only.</p>
      <p>Save overwrites the file, including factory presets. Use Save As to keep the original.</p>
    </details>
    <details>
      <summary>Where do Soundpacks go?</summary>
      <p>Solstice installs packs in <code>%PUBLIC%\Documents\ROLI\Soundpacks</code> and backs up replaced packs in <code>ROLI\.solstice-soundpacks</code>.</p>
    </details>
    <details>
      <summary>Is Solstice open source?</summary>
      <p>Yes. The <a href="https://github.com/sabbour/solstice">source code</a> uses the MIT license. The binaries link JUCE under the AGPLv3.</p>
    </details>
  </div>
</section>
</main>
