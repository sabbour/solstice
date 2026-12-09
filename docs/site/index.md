---
layout: home
title: Solstice
titleTemplate: MPE preset editor and Soundpack builder

hero:
  name: Solstice
  text: MPE preset editor and Soundpack builder.
  tagline: Edit sounds for ROLI Studio Player on Windows, play them live with MPE, and install them as your own Soundpacks.
  image:
    src: /solstice-app-icon.svg
    alt: Solstice horizon mark
  actions:
    - theme: brand
      text: Get started
      link: /guide/get-started
    - theme: alt
      text: View on GitHub
      link: https://github.com/sabbour/solstice
---

<!-- Add a Download button to the hero actions when the 0.1.0 release installer is published. -->

<div class="sol-signal-bar" aria-hidden="true">
  <span></span><span></span><span></span><span></span><span></span>
</div>

::: info Pre-release
Solstice 0.1.0 is in pre-release. No release ZIP is published yet. Check [GitHub Releases](https://github.com/sabbour/solstice/releases) for build updates and future downloads.
:::

<figure class="sol-hero-stage">
  <div class="sol-hero-bar">
    <span>SYNTH &middot; 1461 &times; 972</span>
    <span class="sol-hero-status">VST3 Ready</span>
  </div>
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with six source rows, the center panel, the filters, and the lower workspace">
</figure>

<section class="sol-band">
<div>

## Edit synth, routing, and effects

The `SYNTH` page shows six source rows around one center panel. Select a source to open its Wavetable, `FM`, `RING MOD`, filter, or Noise controls. Wavetable Unison goes from 1 to 10 voices.

The `ROUTING` page sends each source to `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry`. The `EFFECTS` page shows the input rail, 12 effect slots, and the inspector of the selected slot. `GLOBAL` sets tuning, level, voice mode, and portamento.

[Edit sounds](/guide/edit-sounds)
</div>
<figure class="sol-frame">
  <img src="/images/routing.png" alt="The ROUTING page with send knobs for each source and the filter configuration diagrams">
</figure>
</section>

<section class="sol-peak">
<div class="sol-peak-head">
<div>

## Shape expression and modulation

The lower workspace holds the macros, the modulation panels, the Mod Matrix, Math and Random, the envelopes, the LFOs, and the keytracking piano. It stays in place when you change the page. Right-click any target knob to inspect and edit its modulation connections.

</div>
<div class="sol-dims">
  <span class="sol-dim strike">Strike</span>
  <span class="sol-dim glide">Glide</span>
  <span class="sol-dim slide">Slide</span>
  <span class="sol-dim press">Press</span>
  <span class="sol-dim lift">Lift</span>
</div>
</div>
<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace with macros, modulation panels, envelopes, LFOs, and the keytracking piano">
</figure>
</section>

<section class="sol-band">
<div>

## Audition live with MPE

Solstice hosts the ROLI Studio Player VST3 engine. When you release a control, Solstice applies the edit and reloads the sound. The five live macros move the sound without a change to the preset file.

The on-screen piano sends Strike, Glide, Slide, Press, and Lift on separate MIDI channels. Connect an MPE controller in `Audio and MIDI Settings` to play with your own hands.

[Play and audition](/guide/play-and-audition)
</div>
<figure class="sol-frame">
  <img src="/images/audio-midi-settings.png" alt="Audio and MIDI Settings with the audio device, the test tone, and the MIDI inputs">
</figure>
</section>

<section class="sol-band reverse">
<div>

## Browse presets and build Soundpacks

The preset browser filters the library, keeps favorites, and edits playlists. One click loads a preset. `SAVE AS` writes your copy into My presets.

The `INSTALL` page keeps each Soundpack as a saved draft with its own presets and cover art. `Install Selected` checks the packs, asks before it replaces a pack, and keeps a backup of each replaced pack.

[Manage Soundpacks](/guide/manage-soundpacks)
</div>
<figure class="sol-frame">
  <img src="/images/soundpacks-install.png" alt="The INSTALL page with the pack list, pack details, cover art, and preset selection">
</figure>
</section>

<section class="sol-band">
<div>

## System requirements and 0.1.0 specifications

Solstice 0.1.0 targets Windows 10 or 11 (x64). When published, the release will provide a signed Windows installer, a portable ZIP, license files, a checksum, and the corresponding source.

[Read the 0.1.0 release notes](/release-0.1.0)
</div>
<dl class="sol-specs">
  <div class="sol-spec"><dt>Operating system</dt><dd>Windows 10 or 11, x64</dd></div>
  <div class="sol-spec"><dt>Sound engine</dt><dd>ROLI Studio Player 1.4.1, EXE and VST3</dd></div>
  <div class="sol-spec"><dt>Editable presets</dt><dd>Preset format 2.0.11</dd></div>
  <div class="sol-spec"><dt>Older presets</dt><dd>Play with read-only controls</dd></div>
  <div class="sol-spec"><dt>Sources</dt><dd>Wavetable and Noise edit. Sampler and Granular show read-only.</dd></div>
  <div class="sol-spec"><dt>Input</dt><dd>On-screen MPE piano or any MIDI and MPE controller</dd></div>
  <div class="sol-spec"><dt>Editor canvas</dt><dd>1461 × 972 px, scales with the window</dd></div>
  <div class="sol-spec"><dt>License</dt><dd>MIT source. Binaries link JUCE under the AGPLv3.</dd></div>
</dl>
</section>

<section class="sol-faq">

## FAQ

<div class="sol-faq-grid">
<div class="sol-faq-item">
<h3>Does Solstice have its own synth engine?</h3>
<p>No. Solstice hosts the ROLI Studio Player VST3 and plays your preset through it. The sound you hear is the sound that ROLI Studio Player plays.</p>
</div>

<div class="sol-faq-item">
<h3>Does Solstice change ROLI Studio Player?</h3>
<p>Solstice patches ROLI Studio Player 1.4.1 only when you confirm the patch on the setup page. It checks the hash of each file and keeps a backup before the patch.</p>
</div>

<div class="sol-faq-item">
<h3>Which presets can Solstice edit?</h3>
<p>Solstice edits presets in format 2.0.11. It plays older presets with read-only controls. A factory preset is read-only. Use <code>Save As</code> to make an editable copy.</p>
</div>

<div class="sol-faq-item">
<h3>Does Solstice keep the parts of a preset that it does not show?</h3>
<p>Yes. Solstice changes only the bytes of the fields that you edit. All other content in the file stays the same.</p>
</div>

<div class="sol-faq-item">
<h3>Where does Solstice install a Soundpack?</h3>
<p>Solstice installs each pack to <code>%PUBLIC%\Documents\ROLI\Soundpacks</code>. It keeps a backup of each replaced pack in <code>ROLI\.solstice-soundpacks</code>. If an install stops, the next start restores or completes the pack.</p>
</div>

<div class="sol-faq-item">
<h3>How much does Solstice cost?</h3>
<p>Solstice is free and open source under the MIT License.</p>
</div>
</div>

</section>
