---
layout: home
title: Solstice
titleTemplate: Synth, MPE preset editor, and Soundpack builder

hero:
  text: Shape, play, and match synth sounds.
  tagline: Solstice is a Windows synth and MPE preset editor. Use PRISM to match a synth sound from audio. Build Soundpacks from your presets.
  actions:
    - theme: brand
      text: Download Dev for Windows
      link: https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe
    - theme: alt
      text: Get started
      link: /guide/get-started
    - theme: alt
      text: View on GitHub
      link: https://github.com/sabbour/solstice
---

<div class="sol-signal-bar" aria-hidden="true">
  <span></span><span></span><span></span><span></span><span></span>
</div>

::: info Development preview
The signed Dev installer runs on Windows 10 or 11 x64. See [what is in the download](/release-notes#public-dev-build).
:::

<figure class="sol-hero-stage">
  <div class="sol-hero-bar">
    <span>SYNTH</span>
    <span class="sol-hero-status">Solstice Ready</span>
  </div>
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with a format 2.0.9 factory preset open as format 2.0.11, six source rows, the center panel, the filters, the lower workspace, and the Solstice Ready status">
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

The lower workspace holds macros, the Mod Matrix, Math and Random, envelopes, LFOs, and the keytracking piano. Right-click a target knob to edit its modulation connections. Supported knobs show a live marker as modulation moves the sound.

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

Solstice plays each preset with its own synth engine. While you drag a control, you hear the change on the notes that you hold. When you select a preset, Solstice holds new notes until the sound is ready, and then plays the new preset. The five live macros move the sound without a change to the preset file.

The on-screen piano sends Strike, Glide, Slide, Press, and Lift on separate MIDI channels. Connect an MPE controller in `Audio and MIDI Settings` to play with your own hands. Use **PERFORM** to play Smart Chords and arpeggios.

[Play and audition](/guide/play-and-audition)
</div>
<figure class="sol-frame">
  <a href="/images/seaboard-playing.webp">
    <img src="/images/seaboard-playing.webp" width="1461" height="972" loading="lazy" alt="The SEABOARD view with four held notes. Each note shows a lit touch point with its Press glow, a vertical Slide trail, and Glide markers above and below the keys">
  </a>
</figure>
</section>

<section class="sol-band reverse">
<div>

## Play with Maqam tuning

In **Seaboard** or **Perform**, click **Tuning**. Set **Tuning mode** to **Maqam**. Then select a **Maqam profile** and a **Tonic**. Solstice gives six fixed profiles in a 50-cent approximation: Rast (Upper Rast), Bayati (Nahawand), Hijaz (Rast), Suznak, Bayati (Rast), and Nairuz.

The piano labels show the offset on each tuned key, so you can see the maqam while you play. Select **Quarter-tone keys** to play the quarter-tone layout on screen.

[Play with Maqam tuning](/guide/play-and-audition#play-with-maqam-tuning)
</div>
<figure class="sol-frame">
  <a href="/images/perform-maqam.webp">
    <img src="/images/perform-maqam.webp" width="1461" height="972" loading="lazy" alt="The PERFORM view with Maqam tuning. The piano labels show a -50 cent offset on the tuned keys">
  </a>
  <figcaption>PERFORM with Maqam tuning. The labels above the piano show −50¢ on each tuned key.</figcaption>
</figure>
</section>

<section class="sol-band">
<div>

## Match a synth sound with PRISM

Open a WAV file or import a YouTube recording that you have permission to use. Mark a short passage. PRISM separates the instruments and finds the notes in the selected stem.

Listen to the stem and compare up to three sounds while PRISM searches. Select a dot on the search map to hear another trial. Save the best match as a new preset.

[Match audio with PRISM](/guide/prism)
</div>
<figure class="sol-frame">
  <a href="./images/prism-heatmap.png">
    <img src="/images/prism-heatmap.png" width="1461" height="972" loading="lazy" alt="PRISM shows the expanded Factory heatmap for Glass Horizon, with seven controls across eight generations.">
  </a>
  <figcaption>Factory started with Glass Horizon. Each heatmap row tracks one control. Each column shows the best trial in that generation.</figcaption>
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

## System requirements and specs

Solstice runs on Windows 10 or 11 x64. The [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) provides a signed installer, a portable ZIP, checksums, and the corresponding source.

[Read release notes](/release-notes)
</div>
<dl class="sol-specs">
  <div class="sol-spec"><dt>Operating system</dt><dd>Windows 10 or 11, x64</dd></div>
  <div class="sol-spec"><dt>Sound engine</dt><dd>Solstice engine.</dd></div>
  <div class="sol-spec"><dt>Editable presets</dt><dd>Format 2.0.11. Formats 2.0.6 to 2.0.10 open as 2.0.11.</dd></div>
  <div class="sol-spec"><dt>Older presets</dt><dd>Play supported older presets with read-only controls.</dd></div>
  <div class="sol-spec"><dt>Sources</dt><dd>Switch each source among Wavetable, Sampler, Noise, and Granular.</dd></div>
  <div class="sol-spec"><dt>Input</dt><dd>On-screen MPE piano or any MIDI and MPE controller</dd></div>
  <div class="sol-spec"><dt>Minimum display</dt><dd>1280 × 720 px or higher, scales with window</dd></div>
  <div class="sol-spec"><dt>License</dt><dd>MIT source. Binaries link JUCE under the AGPLv3.</dd></div>
</dl>
</section>

<section class="sol-faq">

## FAQ

<div class="sol-faq-grid">
<div class="sol-faq-item">
<h3>Does Solstice have its own synth engine?</h3>
<p>Yes. The Solstice engine plays your preset and reads the wavetables and samples on your computer. The ROLI Studio Player VST3 is the reference for the Equator2 sound. If the Solstice engine cannot play a preset, the top bar shows <code>Solstice Error</code> and the reason. Use <code>Select VST3</code> to play the preset through ROLI Studio Player.</p>
</div>

<div class="sol-faq-item">
<h3>Does Solstice change ROLI Studio Player?</h3>
<p>Only when you confirm setup on the setup page. ROLI Studio Player 1.4.1 is configured to load presets and soundpacks from Solstice after checking each file hash and saving a backup.</p>
</div>

<div class="sol-faq-item">
<h3>Which presets can Solstice edit?</h3>
<p>Solstice edits presets in format 2.0.11. It opens formats 2.0.6 to 2.0.10 as format 2.0.11. <code>Save</code> replaces the open file, including a factory preset. <code>Save As</code> keeps the original and writes a copy in My presets. Supported older presets play with read-only controls.</p>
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
