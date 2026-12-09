# solstice

## 0.1.0

### Minor Changes

- 9c4f4c6: Solstice applies committed editor controls to the current preset and reloads the hosted sound.
  The piano sends MPE gestures and shows live feedback from the on-screen and external MIDI paths.
- 3f4c528: A new Soundpack starts with one of 12 original default covers that Solstice selects at random. The pack keeps its copy of that cover after a restart. **Select Image** and **Crop** replace or crop the default cover.
- 8131bcb: Solstice lets you edit Wavetable Unison from 1 to 10 voices.
  The tooltip states that ROLI Studio Player plays a maximum of 5 unison voices.
- 615ba1e: The EFFECTS page uses the Equator2 layout.
  It shows the chain header, the FX 1, FX 2, and DRY input rail, two lanes of six effect slots, and the inspector of the selected slot.
  Select a slot to show it in the inspector. The preset keeps its bytes when the selection moves.
  The slot toggle and the inspector Power toggle set the same Enabled field of the slot.
  A Bitcrusher slot shows its Drive, Reduce, Crush, Tone, Level, and Dry / Wet settings as read-only knobs.
- 3e0903b: The GLOBAL PRESET SETTINGS modal uses the Equator2 layout.
  It shows the clock and tempo row, the octave and preset adjustments row, the modes row, and the portamento row.
  The octave arrows step Octave Shift by one octave. Fine, Coarse, and Level set the tuning and the preset level.
  In Poly, the modal shows the voice count and dims the portamento controls. In a mono voice mode, the voice count goes away and the portamento Time and TIME SYNC controls are available.
  CLOCK, TEMPO, and TAP are disabled, because the preset file has no clock or tempo setting.
  Click X, press Escape, or click outside the card to close the modal. The focus goes back to GLOBAL.
- 75d3bec: The lower workspace uses the Equator2 layout under SYNTH, ROUTING, and EFFECTS.
  It shows MACROS with dials or faders, MOD PANELS and MOD MATRIX, the Math and Random tabs, the envelope and LFO groups with their expanded views, the voice and slide mode readout, and the Keytracking curve on the piano note axis.
  The selected tabs, curve, active modulation source, and expanded view stay the same when you change the page.
  The macro faders show the value above the track and use the Equator2 fader gestures: a drag of 116 px covers the full range, one wheel notch moves 3.5%, and a click, a double-click, or Alt+click keeps the value.
- c3225f9: Right-click a modulation target knob, or press Shift+F10 on it, to open the modulation pop-up on the Equator2 layout.
  The pop-up shows each connection to the knob with its source, destination, amount, and `DELETE`, and an empty row to add a connection.
  The pop-up shows each connection to a source, filter, effect, envelope, LFO, Math, Multi-mod, or mixer knob. It uses the Equator2 amount scale: Coarse, Fine, Pan, Symmetry, Comb Mix, Comb Feedback, EQ Gain, and Utility Pan show half the stored weight.
  An amount change writes the connection weight to the preset with the same scale.
  The source selectors, `ADD NEW CONNECTION`, and `DELETE` are disabled until #108 adds route add, change, and delete. Their tooltip gives the reason.
  Click X or press Escape to close the pop-up. The focus goes back to the knob.
- 5859bd5: The unsaved dialog uses the Equator2 layout. It asks "Save the current preset before this action?" and shows `Save`, `Discard`, and `Cancel`.
  It opens before `NEW` and `Open` when the open preset has edits. The focus starts on `Cancel`.
  `Save` writes the preset and then continues. If the write fails, the preset stays open with its edits.
  `Discard` continues one time without a write. Click X, click `Cancel`, or press Escape to keep the preset open.
- 943a280: Knobs and selectors in the editor use the Equator2 gestures. A click on a knob keeps its value, and a double-click also keeps it. Alt+click resets the knob to its default value. One wheel notch moves 3.5% of the range, and Ctrl+drag gives fine steps. A field with choices, for example `Voice Mode` or `Filter 1 Type`, uses a selector in place of `-` and `+` buttons. The selector shows the choices in field order: a list, the filter type tiles, or the LFO waveform buttons. Up and Down step through the choices and stop at the first and last choice. A stored value that matches no choice shows its stored value and selects no choice.
- cf347d0: The editor shows one fixed canvas of 1461 × 972 px with the Equator2 panel layout. A resize scales the whole canvas, and the menus and tooltips scale with it. The window keeps the canvas ratio. Its smallest size is 75% of the canvas on a large display and fits the work area on a small display. On a display too small for 68%, the window fills the work area and the canvas scrolls. The macros, modulation, envelopes, LFOs, and keytracking piano stay in one lower workspace under `SYNTH`, `ROUTING`, and `EFFECTS`. A 110 px knob drag covers the full range at each scale.
- f195ac2: Each control on the EFFECTS page shows its help in the Info panel, the tooltip, and the screen reader description.
  A slot card shows the effect in the slot. An empty slot tells you that Solstice cannot add an effect.
  The Load... selectors, the save icons, and the Bitcrusher knobs tell you why you cannot use them. A disabled save icon keeps a focus stop, so you can read its help with the keyboard.
- 9f7466d: Each editor control shows its own help in the Info panel, the tooltip, and the screen reader description.
  The help gives the value range or choices, the setting that turns the control on, and the reason when you cannot edit it.
  A factory or play-only preset gives its own reason and next action. Keyboard and screen reader users can focus a disabled control to read its help.
- 47db1bc: Each control in the GLOBAL panel shows its own help in the Info panel, the tooltip, and the screen reader description.
  The clock, tempo, TAP, and close controls have their own help topics. The voice count help gives the count that the box shows.
  The preset file has no clock or tempo setting, so the clock, tempo, and TAP help gives that reason and these controls keep their shown values.
  In Poly, the portamento help tells you to set VOICE MODE to Mono Retrigger or Mono Legato. An octave arrow at the end of the range gives the range limit.
  A factory or play-only preset gives only its own reason. The pointer and the keyboard can still read the help of each control that does not accept edits.
- 3094b74: Each control in the preset browser and in SAVE AS shows its own help. This includes each row, heart, filter chip, playlist control, macro, and the audition piano.
  In the preset browser, the help shows in the mode box. When the pointer leaves the control, the mode box shows the mode values again.
  A factory preset row tells you to use Save As to open an editable copy. A play-only row tells you that Solstice edits format 2.0.11 presets. An unreadable row gives the file error.
  While the VST3 audition engine is not ready, the macros, the piano, and the PRESETS help tell you why they send no sound.
  The help of both Save As buttons and of the SYNTH, ROUTING, EFFECTS, and PRESETS pages tells you why a factory or play-only preset accepts no edits.
  SAVE AS gives the error of a name or a target that it cannot save in the help of the name field and the save button.
- 909abd7: Each control in the Modulation pop-up shows its help in the Info panel, the tooltip, and the screen reader description.
  The destination shows the catalog help of the modulated control. The pop-up itself shows the Modulation topic.
  A disabled control tells you why you cannot use it and what to do next. A disabled DELETE or ADD NEW CONNECTION button keeps a focus stop, so you can read its help with the keyboard.
- 0ee3c0d: Each control on the ROUTING page shows its own help in the Info panel, the tooltip, and the screen reader description.
  The configuration tiles tell you which configuration they show and which configuration is stored.
  When a send or output passes no signal, its help gives the reason and the next action: the Serial configuration, a source that is off, or a filter that is off.
  A factory or play-only preset gives only its own reason. The pointer and the keyboard can still read the help of each configuration tile.
- 874458c: Show control help in the Info panel and a tooltip on the editor canvas. Press F1 to read the help with the keyboard, and press F1 or Escape to go back to the control.
- 249484b: Show help for each top bar control, About Solstice, the app menu, Audio and MIDI Settings, and the New preset chooser. A disabled control tells you why it is disabled and what to do next.
- 9ca261a: Each control on the INSTALL page, in the cover crop dialog, and on the onboarding page shows its own help in the Info panel, the tooltip, and the screen reader description.
  A disabled control gives the reason and the next step in its help. For example, Install Selected tells you to select a pack, and Continue to Editor tells you to patch both files.
  When the pointer is not on a control, the Help strip shows the page topic with the reason that the main action is not available.
  The crop dialog has its own help topic. With no cover art, the crop controls tell you to use Select Image.
- f6663aa: Each control in the lower workspace shows its own help in the Info panel, the tooltip, and the screen reader description. This includes the macros, the X/Y pad, the modulation tabs, the MPE and Standard curves, the Mod Matrix, Note Configuration, Math and Random, the envelopes, the LFOs and Multi-mods, Keytracking, and the piano.
  When a workspace control is unavailable, its help gives the reason and the next action. For example, a live macro tells you to wait for VST3 Ready, and a Mod Matrix row tells you to open the preset in Equator2 to change its connections.
- eca7975: Solstice reloads edited sounds and plays MPE notes on separate MIDI channels.
  The host moves five live macro parameters without changing preset bytes.
- 36f6d15: Add VST3-proven scalar preset edits and exact display values for supported Equator2 2.0.11 fields.
- 0b1305c: `INSTALL` keeps each Soundpack as a saved draft with its own copies of presets and cover art. Drafts stay after a restart.
  Select presets from My presets or with `Add From File`, set MPE or Standard for each preset, and crop the cover in the `Crop Cover Art` editor.
  `INSTALL` edits the Pack ID, version, author, and description of each pack. `Save Pack` marks the draft as saved.
  `Import` reads an installed Soundpack folder, and `Duplicate` makes a copy with a new pack ID and new preset UUIDs.
  `Install Selected` validates the checked packs together and shows one confirmation. Each replacement needs its own approval.
  Solstice installs each pack to `%PUBLIC%\Documents\ROLI\Soundpacks` and keeps a backup of each replaced pack in `ROLI\.solstice-soundpacks`.
  `INSTALL` shows the progress and the result of each pack. If Solstice stops during an install, the next start restores or completes each interrupted pack.
  `Target` shows the Soundpacks folder as read-only text, and onboarding offers `Change` only for the preset folder. `INSTALL` also shows the read-only patch state of the ROLI Studio Player EXE and VST3.
- 52b3fc1: Solstice has a preset browser page with filters, the preset list, playlists, preset details, and an audition piano.
  One click on a preset loads it. If the open preset has edits, the unsaved dialog opens first.
  Up and Down load the previous or next preset in the list or in the open playlist. Escape closes the browser and keeps the loaded preset.
- f8df5a0: Solstice keeps preset favorites in its local data folder and reads Equator2 factory and user playlists.
  Solstice can create, rename, reorder, edit, and delete user playlists without overwriting changed or unknown files.
- 4f5c2cd: Solstice now connects the preset browser to the library scan, favorites, playlists, and hosted preset.
  The top bar steps through presets, and SAVE AS writes presets into My presets.
- cf36d2c: Solstice keeps one preset document for exact edits, saves, and Factory Library protection.
- 85a9d63: A factory preset and a play-only preset show a banner under the top bar. The banner gives the source, the collection, the version, and the reason that the preset is read-only. A factory preset in version 2.0.11 has a Save As button in the banner. For a play-only preset, the top bar SAVE AS is disabled.
- 781d85a: Add a Windows x64 release ZIP with Solstice, the setup helper, license files, a checksum, and corresponding source.
- a1fde99: `ROUTING` uses the Equator2 layout. Sources 1 to 3 are at the left and Sources 4 to 6 at the right. Each row has the source header and the `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry` send knobs. The center shows the four `FILTER CONFIGURATION` diagrams above the `RING MOD` sends. The diagrams show the stored configuration and accept no click. `FILTER 1`, `OUTPUTS (VCAS)`, and `FILTER 2` show their output gains under the three columns. The sends of a source or filter that is off are dimmed and accept no edit. In the `SERIAL` configuration, the sends to `Filter 2` are dimmed and accept no edit, as in Equator2. Filter sends have a bright arc, and FX and dry sends have a grey arc. A dashed ring marks a send with a modulation connection. The source number shows the source that `SYNTH` shows, and the content choice is the same on both pages.
- 36b73c5: `SAVE AS` in the top bar opens the SAVE AS panel. You set the name, the type, the tags, and the description, and you see the target file.
  When a preset with the name exists, the panel shows `Update` and a replacement warning before it replaces the file.
- 62b4021: `SYNTH` shows six compact source rows around one center panel, as in Equator2. Sources 1 to 3 are at the left, and Sources 4 to 6 mirror them at the right. Click a source number or the background of a row to show that source in the center. Click the number of the selected source again to show the `WAVEFORM` and `SPECTRUM` analyzer. A Wavetable source shows the Wavetable, `FM`, `RING MOD`, and filter groups. A Noise source shows the noise type, `Width`, and `Density`. A Sampler or Granular source shows its type, its content, and a `READ-ONLY` badge. A Sampler source also shows its stored `Start Offset` and `Normalisation` as read-only controls. Each source shows its source filter. The filter type selector of `FILTER 1` and `FILTER 2` opens its tile panel over the strip, at the Equator2 position. The content selector and its arrows in each row replace the wavetable slot list. `FILTER 1` and `FILTER 2` run under the three columns.
- a0612bf: The editor top bar has the Equator2 layout on one row: the Solstice mark and wordmark, icon tabs, `GLOBAL`, the preset name, the file buttons, undo and redo, the waveform analyzer toggle, `MASTER`, MIDI reset, the menu, `INSTALL`, and the VST3 status. Undo and redo step through the edits of the open preset. `MASTER` sets the output level of the plugin and stores it in the Solstice settings. The wordmark opens About Solstice. The preset name opens the preset browser. The menu opens `Open…`, `Audio and MIDI Settings…`, the manual, and support. `Audio and MIDI Settings` selects the audio driver, device, sample rate, and buffer size, plays a test tone, turns MIDI inputs on and off, and sets one MPE layout for all inputs. `NEW` opens a chooser for a blank MPE preset, a blank Standard preset, or a template from the Equator2 Factory Library. If a template file does not read, the open preset stays open. When you turn off a MIDI input, its notes stop. `MASTER` shows the level text of the plugin, for example `-6.0 dB`.
- 97dc7ee: Solstice loads the patched ROLI Studio Player VST3 after onboarding.
  It plays the init MPE preset through the default audio output from MIDI input.
  The top bar shows the plugin status.

### Patch Changes

- 54fb69e: Add the Solstice horizon mark. `Solstice.exe` now shows the new app icon in Explorer, the title bar, and the taskbar. The README shows the new wordmark.
- ab838cf: Add the CMake build, presets, and test harness.
- 85bd214: Play older Equator2 presets with read-only controls.
- 300266e: Document the native C++ patch boundary, exact preset and Soundpack formats, architecture decisions, MIT license, and incremental 0.1.0 prerelease plan.
- b9d959b: Show each preset control in its editable, read-only, disabled, or invalid state from the generated field data, and leave out fields that the preset does not have. Routing cells and graph nodes follow the same rules, so a read-only field takes no edit from a graph, and a graph draws no substitute for a missing field. The 5D and keytracking curves stay read-only until the schema confirms their edits. Knobs show their value in place of the label on hover, drag, or focus, and the wheel steps them. The macro knobs and the X/Y pad send live macro actions that do not edit the preset. The top bar shows the preset name with an unsaved `*`, `SAVE`, `SAVE AS`, `NEW`, and an `Open` command in the menu.
- c3bd6f5: Add the editor pages. After setup, use the SYNTH, ROUTING, EFFECTS, and INSTALL tabs to go between pages, and use GLOBAL to open the global preset settings. Each control changes only the fixture state of this version. The top bar shows "Unsaved" after a change. A knob shows a long raw value with a maximum of 3 decimals, and its tooltip shows the full value.
- af4dbdc: Solstice uses the embedded Red Hat Display typeface.
- 60d64d9: Add the first-launch setup flow for ROLI Studio Player and required folders.
- ec2461b: The help text gives the Attack and Decay times, the direction of each envelope slope, and the filter that each mixer input carries. It reports the tested FM, ring mod, and single-note mapping-field render results with their conditions. The Attack and Decay controls show their values in ms and s.
- c6162cf: Each SYNTH page control shows its help on hover and F1: the source rows, the expanded source, the filters, and the analyzer.
  A read-only source and a source or filter that is off say why and what to do next.
  The content selector, the Pitch Bend or Glide switch, and MORE have their own help topics.
  Keyboard and screen reader users can reach the help of an unavailable source or filter button. The button still accepts no edit.
  The tone arrows keep the factory and play-only preset notices.
- 201fdfd: Control help explains what each control does to the sound. It tells you what you hear at the low and high ends of the range and when to use the control. Help for each source, filter, envelope, LFO, Multi-mod, Math, routing, effect, and global control uses the same terms.
- d04b72c: The unsaved dialog shows help in the Info panel and in a tooltip. Point at `Save`, `Discard`, `Cancel`, or the close button to read what it does with your edits. Point at the title or the message to read when the dialog opens. A screen reader reads the same help as the description of each button.
- cd66818: Tabs, list rows, steppers, sliders, toggles, combo boxes, and text fields show their hover state when the mouse enters them.
- 4824f09: The SYNTH page uses almost no CPU when no sound plays. The live feedback tick now updates only the macro pad or the piano when its value changes. The window responds to the mouse, the keyboard, and screen readers again after the VST3 host is ready.
- 6175f05: Solstice opens in the largest canvas-ratio window that fits the monitor.
- 9a29cf5: Solstice and the Component Gallery get their version from `package.json`. The Windows file properties show the `major.minor.patch` part of that version.
- 3cabcba: Onboarding reads the patch state of ROLI Studio Player before it checks if a file is in use.
  A patched pair now opens the editor while ROLI Studio Player runs or a DAW has the VST3 loaded.
  Solstice reports a file in use only when Patch or Recover must write it, and names the app that has it open. The check finds a loaded VST3 and a running EXE before Solstice writes a backup or the journal.
  A file that its permissions do not let Solstice read shows "cannot read" and not "in use".
  The patch button now says "Patch (administrator needed)".
- 9909590: The default Soundpack covers are now 520 × 800 portrait JPEG files. Solstice embeds smaller art and keeps the installed cover output at 1040 × 1600.
- 7c2cc42: Solstice crops each Soundpack cover as a 13:20 portrait and writes a 1040 × 1600 main image, so Studio Player and Equator2 show the crop that you chose.
  The crop editor shows the crop on a Studio Player card and on an Equator2 tile, with the pack name and the dark gradient that each host draws.
  A square crop from an earlier draft becomes the largest portrait crop at its centre.
- ccb2baf: Add exact lossless editing and generation for Equator2 2.0.11 presets.
- 945386a: Solstice keeps preset edits when another app changes the open file.
- 581bdc7: A read-only choice field, for example `Source 1 Type`, `Effect 1 Type`, or `Effect Routing Type`, shows its choice label, such as `Wavetable`. It shows no `-` or `+` buttons. A stored value that matches no known choice shows its raw value.
- c68fe3d: Keep Windows file versions current when a build reuses the same CMake build folder.
- b024f28: Solstice code uses the MIT License. Binary releases link JUCE under the AGPLv3 and offer the complete source of each release.
- b7112ea: `INSTALL` rejects pack names and preset names that Windows reserves.
- b7f9f9a: Allow structural edits for every modulation destination that Equator2 2.5.1 proves.
- 2a119d5: The ROUTING page shows at once after a tab click. The routing grid measures its row and column labels once for each model, not on each paint and each mouse move.
- 7478681: Add checked and recoverable Windows setup for ROLI Studio Player.
- 83e68c6: When you change editor pages, the keyboard focus moves from a control on the old page to the tab of the new page.
- 8d0fe95: `INSTALL` adds a preset one time for one click. It ignores a preset UUID that is already in the pack.
- b91a5a4: `INSTALL` shows the exact planned package files. The preview follows preset type changes and shows the final cover file names.
- a142020: Screen readers and other assistive tools can set the text fields on INSTALL through Windows UI Automation. A new value in Name, Pack ID, Version, Author, or Description changes the draft pack like typed text and Return. A read-only field reports that its value is read-only. A click from an assistive tool gives the field keyboard focus.
