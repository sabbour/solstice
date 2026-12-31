---
layout: page
title: Solstice
titleTemplate: MPE synthesizer for Windows · Standalone and VST3
description: Play a free MPE synth on Windows. Build a patch from a waveform, turn a chord into a pattern, or match a recording with PRISM.
---

<main class="studio">
<header class="instrument">
  <div>
    <h1>Shape every note as you play.</h1>
    <p>Solstice is a free MPE synthesizer for Windows. Play the standalone app or load the VST3 instrument in your DAW.</p>
    <div class="actions">
      <a class="download" href="https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe">
        <svg width="20" height="20" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" aria-hidden="true"><path d="M10 2v11m-5-5 5 5 5-5M3 13v4h14v-4"/></svg>
        Download for Windows
      </a>
      <a href="./guide/get-started">Install and play</a>
    </div>
    <p class="release"><a href="./release-notes#public-dev-build">Signed Dev preview</a> · Windows 10 or 11 x64</p>
  </div>
  <a class="capture" href="./images/hero-synth.png">
    <img src="/images/hero-synth.png" width="2192" height="1458" fetchpriority="high" alt="Open the full Synth view with six sound sources, filters and the on-screen piano">
  </a>
</header>

<section class="lessons">
  <div>
    <h2>Build your first patch</h2>
    <p>Start with a single wave. Hold a key as you turn a knob to hear what changes.</p>
    <a href="./guide/tutorials">See all six sound design tutorials</a>
  </div>
  <nav aria-label="Featured sound design tutorials">
    <a href="./guide/tutorials#sunburst-brass">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="M0 28 23 4v24L47 4v24L71 4"/></svg>
      <span><strong>Sunburst Brass</strong>Detune two sawtooth waves for a bright chord.</span>
    </a>
    <a href="./guide/tutorials#glass-arcade-bass">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="m0 16 9-12 18 24L45 4l18 24 9-12"/></svg>
      <span><strong>Glass Arcade Bass</strong>Add a burst of FM to a low bass note.</span>
    </a>
    <a href="./guide/tutorials#violet-horizon">
      <svg viewBox="0 0 72 32" aria-hidden="true"><path d="M0 28 23 4v24L47 4v24L71 4"/><path opacity=".55" d="M0 24 20 4v24L43 4v24L66 4v24l6-6"/></svg>
      <span><strong>Violet Horizon</strong>Open the filter as you press into a soft pad.</span>
    </a>
  </nav>
</section>

<section class="expression">
  <div>
    <h2>Bend one note. Hold the other.</h2>
    <p>Play a low C and a higher G on an MPE controller. Move one finger sideways to bend the G while the C stays in tune.</p>
    <a href="./guide/play-and-audition#play-the-on-screen-piano">Try MPE on the on-screen piano</a>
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
    <p>In Perform, hold C with Smart Chords on. Turn on the arpeggiator to hear C, E and G in sequence.</p>
    <a href="./guide/perform#play-a-progression">Play a progression in Perform</a>
    <a href="./guide/perform#pulse-a-chord-at-128-bpm">Pulse a chord at 128 BPM</a>
    <a href="./guide/perform#compare-three-maqam-profiles">Compare three maqam tunings</a>
  </section>
  <section>
    <a class="capture" href="./images/prism-heatmap.png">
      <img src="/images/prism-heatmap.png" loading="lazy" width="1461" height="972" alt="Open the PRISM heatmap to see how the controls change during a search">
    </a>
    <h2>Match a sound with PRISM</h2>
    <p>Pick a short lead from a recording. Compare the original with the closest synth sounds. Save your favorite as an editable preset.</p>
    <a href="./guide/prism#match-a-lead-and-shorten-its-release">Match a lead and shorten its release</a>
    <a href="./guide/prism">Read the PRISM guide</a>
  </section>
</div>

<section class="library">
  <div>
    <h2>Keep your sounds together</h2>
    <p>Save a copy of each patch in My presets. Choose a set of sounds and add cover art to make a Soundpack.</p>
    <a href="./guide/find-and-save-presets">Find and save presets</a>
    <a href="./guide/manage-soundpacks">Build and install a Soundpack</a>
  </div>
  <div>
    <details>
      <summary>What do I need to play?</summary>
      <p>Use Windows 10 or 11 x64 and a display of at least 1280 × 720 pixels. The standalone app has its own synth engine. Play with a mouse, a MIDI keyboard or an MPE controller.</p>
      <p><a href="./guide/get-started#install-solstice">Get the portable ZIP and checksums</a></p>
    </details>
    <details>
      <summary>Do I need ROLI Studio Player?</summary>
      <p>No. For compatibility with ROLI Studio Player 1.4.1, use <a href="./guide/get-started#configure-roli-studio-player">ROLI Setup</a>. It checks and backs up both files before it changes them.</p>
    </details>
    <details>
      <summary>Which presets can I edit?</summary>
      <p>Solstice edits format 2.0.11 and opens formats 2.0.6 to 2.0.10 as 2.0.11. Supported older presets play with read-only controls.</p>
      <p>Solstice preserves fields you do not edit. Save replaces the open file, even a factory preset. Use Save As to keep the original.</p>
    </details>
    <details>
      <summary>Where do Soundpacks go?</summary>
      <p>Solstice installs packs in <code>%PUBLIC%\Documents\ROLI\Soundpacks</code>. It keeps a backup of each replaced pack in <code>ROLI\.solstice-soundpacks</code>.</p>
    </details>
    <details>
      <summary>Is Solstice open source?</summary>
      <p>Yes. The <a href="https://github.com/sabbour/solstice">source code</a> uses the MIT license. The binaries link JUCE under the AGPLv3.</p>
    </details>
  </div>
</section>
</main>
