# MPE piano

You can audition a preset on the Keytracking Piano or play several notes by touch on the Seaboard Block page. Both surfaces show the five gestures from the screen and from an MPE instrument. Standalone Solstice and Solstice VST3 use the same surfaces.

## Background

The full piano aligns each key with the Keytracking curve. The Seaboard Block gives each finger more room to move across notes. For example, you can bend one note of a chord and increase pressure on another. Each finger needs an independent MIDI channel because a pitch bend affects every note on its channel.

A narrow strip cannot show the Seaboard Block as an instrument. The hardware is twice as wide as it is high, and its depth comes from the body, the contour of each keywave, and its shadow. Thus the Seaboard Block gets its own page, and the footer keeps the full piano that the Keytracking curve needs.

## Behavior

### Open the Seaboard Block

The [footer](EDITOR_UI.md#footer) always shows the `Keytracking Piano`. Its keys cover `C-2` to `C8`. The `SEABOARD` tab in the top bar opens the [Seaboard Block page](EDITOR_UI.md#seaboard-block-page). The page starts with 25 keywaves from `C2` to `C4`, with `C3` (MIDI note 60) in the middle. The two chevrons on the body, `Octave down` and `Octave up`, move the range by 12 notes. The lowest range starts at `C-2` and the highest ends at `C8`.

The page keeps its range for the life of the editor window. Each window starts with `C2` to `C4`. A page change leaves the preset, its curves, the undo history and the MIDI settings intact. The preset selector above the body loads another preset and keeps the page open, so you can try presets without leaving the instrument. You can play a read-only preset. While the engine loads a preset, both surfaces show the piano status and refuse new notes.

### Choose the Seaboard key appearance

The `Keys` selector at the upper right of the Seaboard page offers `Dark` and `Contrast`.
Each editor window starts with `Dark`, the original rubber surface.
`Contrast` brightens the curved crests of the natural notes.
The accidental ridges keep their highlights and bend into dark grooves.
Both surfaces blend into the same smooth ribbons.
The 25 note cells, glide ribbons, tuning, and gesture response stay the same.
The page keeps the choice through view changes, preset loads, and octave changes for the life of the editor window.

The selector supports Tab and arrow keys and announces its name and selected value.
In Contrast, bright tuning labels and outlined pressure marks stay visible across the crests and grooves.
Pressure changes the size of each mark as it does in Dark.

### Play a note

From the first touch to release, each gesture sends a different MIDI message:

| Gesture | What the player does | MPE message |
| --- | --- | --- |
| Strike | Starts a note with a speed | Note-on velocity |
| Press | Pushes into the key after the strike | Channel pressure on the note channel |
| Glide | Moves the touch to the left or right | Pitch bend on the note channel |
| Slide | Moves the touch up or down on the key | CC 74 on the note channel |
| Lift | Releases the note with a speed | Note-off velocity |

Each touch starts one note on a free MPE member channel. Two fingers can play the same pitch. The lower zone uses master channel 1 and members from channel 2 up. The upper zone uses master channel 16 and members from channel 15 down. The selected count limits the zone to 1 through 15 members. With MPE off, the piano uses the [Standard layout](SOLSTICE_VST3.md#play-midi-and-mpe) across channels 1 through 16.

The [gesture connections](EDITOR_UI.md#connect-an-mpe-gesture) in the shared editor set how each gesture changes the sound. For example, pressure on one key can change its level and cutoff together. The same connections apply to the piano and an external MPE instrument.

### Play the Seaboard Block

A touch on a keywave or either ribbon starts the nearest note. Strike uses the initial pressure as a velocity from 1 to 127. Without pressure, Strike is 100. A mouse or pen plays one contact in the same way as a finger.

Glide starts at zero. The distance between two adjacent keywave centers gives one semitone. Motion to the right raises the pitch and motion to the left lowers it. The bend stops at the member bend range. A finger can cross a ridge, enter either ribbon and return without another Strike. Outside the surface, the gesture continues at the nearest edge until release.

Slide sends the vertical position as CC 74, from 0 at the lower ribbon to 127 at the upper ribbon. In `Absolute` mode, two fingers at the same height give the same Slide value. In `Relative` mode, each note uses its own first position as the origin. A strike at the upper limit starts at full positive Slide, as the [synth rule](SYNTH_ENGINE.md#route-and-modulate-sound) specifies. The light on the surface shows the position before the preset applies its response curve.

Press follows the pressure of each finger from 0 to 127. If the device supplies contact area instead of pressure, a larger contact gives more Press. Without either measurement, Press rises from 0 to 127 over the first 250 ms of the hold. A release ends the original note. Lift uses the speed over the last 80 ms, from 0 at rest to 127 at four keywave widths per second.

While [Quarter-tone keys](QUARTER_TONE.md#play-quarter-tones-on-screen) is selected, a `+50¢` strip under the body plays each keywave 50 cents higher. A strip touch uses the same gestures as a keywave touch. One cell width is one semitone of Glide, and the height in the cell gives Slide.

Windows 11 uses three- and four-finger touches for its own gestures, such as a swipe to switch apps or desktops. While the Windows setting `Three and four-finger touch gestures` is on, Windows keeps these touches, and [an app cannot receive them](https://learn.microsoft.com/en-us/troubleshoot/windows/win32/finger3or4-touch-interaction-no-longer-works). Thus a three- or four-note chord on the Seaboard Block can switch the window and end the chord. Windows gives an app no way to keep these touches for one window, so Solstice cannot suppress the gestures on the playing surface. The Windows-wide setting stays under the control of the player. The help of the Seaboard Block and of the `SEABOARD` tab tells the player to go to **Settings > Bluetooth & devices > Touch** and turn off `Three and four-finger touch gestures`. The touch screen stays on. When Windows reports a touch screen, the app menu has `Touch Settings`. A click on it opens that Settings page through `ms-settings:devices-touch`. Solstice opens the page only after this click, in the standalone app and in Solstice VST3.

### See gestures on the keys

Both surfaces show the notes that the engine accepts. A physical Seaboard, another MPE controller and on-screen input use the same [gesture colors](../../DESIGN.md#semantic-colors). Separate marks distinguish two voices on one pitch. The Keytracking Piano keeps its velocity bar, pressure fill, bend line, Slide diamond and Lift arrow.

On the Seaboard Block, each mark is soft, and each change fades out. Strike opens as a red bloom at the first position and fades out over 700 ms. A harder strike gives a brighter bloom. The Press circle grows with pressure and shrinks as pressure falls. A vertical light trail ends at the Slide position on the keywave. A horizontal Glide trail on the ribbons connects the original note to a tick at the current pitch. Each mark glows in its own hue on the dark body, so each touch reads as a lit trace.

At release, the keytracking piano shows a Lift mark at the key for 200 ms. The Seaboard Block shows a Lift ripple that grows from the Press circle at the last position and fades out over 900 ms, while the Press circle and the light dissolve. A faster release gives a larger mark.

The display samples both inputs 30 times per second. It shows an attack and release even for a short tap between samples. A held note with steady values stays still after the bloom fades. A note outside the visible range points to the nearer edge. The page keeps its octave so that the keys under your fingers stay in place.

### Audition in the preset browser

The [browser](EDITOR_UI.md#preset-browser) plays the same preset through the same engine as `SYNTH` with its own Keytracking Piano. When the browser replaces the workspace or the Seaboard Block page, or closes, the outgoing surface releases its local notes. The new surface shows the releases and the notes that a MIDI instrument still holds.

## Rules

A canceled touch or lost pointer capture ends that contact once. If the surface loses focus, hides or becomes unavailable, it ends all its local notes. A page change, an octave change or a preset choice on the Seaboard Block page ends them before the note map or the sound changes. A later drag or release from an ended contact has no effect. The next note needs a new press. These releases leave hardware and DAW notes alone.

If all eligible channels or local voice slots are busy, Solstice ignores the new contact until release. It never borrows a channel from a held note. When a channel becomes free, a new touch can use it. If the synth replaces a voice at its polyphony limit, the old contact cannot control the replacement. Each accepted note must stop even if the MIDI queue fills.

## Acceptance

These results apply in standalone Solstice and Solstice VST3:

1. For two notes from the on-screen piano, each note has a separate MPE member channel. The five gestures send the messages in the table to the channel for that note.
2. The display shows all five gestures in their dimension hues for notes from the on-screen piano and from MPE MIDI input.
3. The same gesture in the browser and on `SYNTH` gives the same MIDI, native audio and feedback for the same preset.
4. Two fingers start on `C3`. One moves two keywaves to the right across a ribbon. Its pitch rises two semitones without a second note-on. Pressure on the other note changes independently.
5. Two notes start at CC 74 values 32 and 96, then move to 64. Absolute Slide agrees. Relative Slide moves up for the first note and down for the second.
6. With one member, a second contact stays silent through the first release. A fresh touch reuses the free member. This works in both zones and with the member occupied by a MIDI instrument.
7. Cancel one of two touches. The other note continues. Start a new pair for each interruption: focus loss, page change, octave change and VST3 window close. Each interruption ends both local notes once and leaves a held external note active.
8. A short tap shows Strike and Lift. After 200 ms the piano release mark disappears, and after 900 ms the Seaboard ripple has faded out. A new Strike on the same key remains visible. With steady input and no active bloom or ripple, the surface requests zero repaints.
9. On a computer with a touch screen, open the app menu. `Touch Settings` shows, and its help gives the Windows Settings path. Click it. Windows Settings opens the Touch page, and no Windows setting changes. On a computer without a touch screen, the menu has no `Touch Settings`.
10. In both editor profiles at the minimum size, select `Contrast` with the keyboard. The natural crests brighten along their curves. Select another view and return. The choice remains `Contrast`.
11. Change the appearance during a held gesture. The note, pitch, pressure, Slide position, and release remain unchanged. Tuning labels and pressure marks remain visible on the crests and in the grooves.

## Delivery

The two surfaces share the Phase 4 gesture path:

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | [Phase 4](../design/phase-4-preset-wiring.md#play-and-show-mpe-on-the-piano) | Pointer gestures, MPE messages, and per-note feedback |
| Seaboard Block | [#381](https://github.com/sabbour/solstice/issues/381) | [Seaboard Block view](../design/seaboard-block-view.md) | Windows multi-touch, channel ownership and live gesture effects |
| Seaboard Block page | [#393](https://github.com/sabbour/solstice/issues/393) | [Seaboard Block page](../design/seaboard-block-page.md) | The `SEABOARD` page, the instrument rendering and the glowing marks |

## Related documents

[Editor interface](EDITOR_UI.md#lower-workspace) places the piano in the bottom workspace and the [Seaboard Block page](EDITOR_UI.md#seaboard-block-page) under the `SEABOARD` tab. [DESIGN.md](../../DESIGN.md) owns the visual system.
