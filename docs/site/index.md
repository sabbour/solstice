---
layout: page
title: Solstice
titleTemplate: MPE synthesizer for Windows · Standalone and VST3
description: Solstice is a free MPE synthesizer for Windows. Play it as a standalone app or a VST3 plug-in.
---

<script setup>
import GuideVideo from './.vitepress/theme/GuideVideo.vue'
</script>

<main class="studio">
<header class="instrument">
  <div>
    <h1>A free MPE synth for Windows</h1>
    <p>Play Solstice on its own or in your DAW as a VST3 plug-in.</p>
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
    <GuideVideo clip="Solstice" title="Sound design tour (7:10)" poster="/images/hero-synth.png" />
    <a href="./images/hero-synth.png">View the full Synth screenshot</a>
  </div>
</header>

<section class="lessons">
  <div>
    <h2>Build your first patch</h2>
    <a href="./guide/tutorials">See all six tutorials</a>
  </div>
  <nav aria-label="Featured sound design tutorials">
    <a href="./guide/tutorials#sunburst-brass">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="M0 28 23 4v24L47 4v24L71 4"/></svg>
      <span><strong>Sunburst Brass</strong>Detune two sawtooth waves for a bright chord.</span>
    </a>
    <a href="./guide/tutorials#glass-arcade-bass">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="m0 16 9-12 18 24L45 4l18 24 9-12"/></svg>
      <span><strong>Glass Arcade Bass</strong>Use FM to sharpen the attack.</span>
    </a>
    <a href="./guide/tutorials#violet-horizon">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="M0 28 23 4v24L47 4v24L71 4"/><path opacity=".55" d="M0 24 20 4v24L43 4v24L66 4v24l6-6"/></svg>
      <span><strong>Violet Horizon</strong>Press harder to brighten the pad.</span>
    </a>
  </nav>
</section>

<section class="expression">
  <div>
    <h2>Bend one note in a chord</h2>
    <p>With MPE, you can bend the G while the C stays in tune.</p>
    <a href="./guide/play-and-audition#play-the-on-screen-piano">Try the on-screen piano</a>
  </div>
  <div class="sol-dims">
    <span class="sol-dim strike">Strike</span>
    <span class="sol-dim glide">Glide</span>
    <span class="sol-dim slide">Slide</span>
    <span class="sol-dim press">Press</span>
    <span class="sol-dim lift">Lift</span>
  </div>
  <a class="capture" href="./images/lower-workspace.png">
    <img src="/images/lower-workspace.png" loading="lazy" width="2192" height="753" alt="Open the full modulation workspace with macros, envelopes and the keytracking piano">
  </a>
</section>

<div class="sessions">
  <section>
    <a class="capture" href="./images/perform-maqam.webp">
      <img src="/images/perform-maqam.webp" loading="lazy" width="1461" height="972" alt="Open Perform with Maqam tuning and pitch offsets above the keys">
    </a>
    <h2>Play a chord with one key</h2>
    <p>Smart Chords turns a single C into a chord. The arpeggiator plays each note in turn.</p>
    <a href="./guide/perform#play-a-progression">Play a chord progression</a>
    <a href="./guide/perform#pulse-a-chord-at-128-bpm">Pulse a chord at 128 BPM</a>
    <a href="./guide/perform#compare-three-maqam-profiles">Compare three maqam tunings</a>
  </section>
  <section>
    <a class="capture" href="./images/prism-heatmap.png">
      <img src="/images/prism-heatmap.png" loading="lazy" width="1461" height="972" alt="Open the PRISM heatmap to see how the controls change during a search">
    </a>
    <h2>Match a sound with PRISM</h2>
    <p>Choose a clip from a recording. Compare PRISM’s matches and save the one you like as a preset.</p>
    <a href="./guide/prism#match-a-lead-and-shorten-its-release">Recreate a synth lead</a>
    <a href="./guide/prism">Read the PRISM guide</a>
  </section>
</div>

<section class="library">
  <div>
    <h2>Organize your presets</h2>
    <p>Group presets into a Soundpack and add cover art.</p>
    <a href="./guide/find-and-save-presets">Find and save presets</a>
    <a href="./guide/manage-soundpacks">Build and install a Soundpack</a>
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
