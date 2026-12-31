# Solstice synth engine

Solstice can play and edit a complete Equator2 preset with its own synth engine. The engine gives Solstice a sound path that the application controls from the preset parser through the audio output.

## Background

The desktop application starts the Solstice engine. The patched ROLI Studio Player VST3 plays a preset after the user selects it with `Select VST3`, and it remains the compatibility reference. Its source state, readback behavior, and limits come from the [VST3 state contract](PRESET_FORMAT.md#vst3-state-contract).

The independent engine follows the documented preset model. It reads Wavetable and sample assets from the local computer. It does not ship ROLI binaries, factory presets, samples, wavetables, or other extracted assets.

Binary analysis gives format and parameter facts for the ROLI software. Controlled Equator2 exports and fixed-MIDI audio comparisons prove the product behavior. The engine implementation stays original C++ in the Solstice repository.

## Behavior

### Select an engine

The backend can select `Solstice` or `ROLI Studio Player VST3`. It starts a candidate for that engine. The active engine keeps playing until the candidate is ready. Solstice then swaps processors at an audio-block boundary and replays held notes and MPE expression into the new state generation.

Both engines accept the same `.equatorpreset` document and the same MPE layout. The VST3 path keeps its plugin selection, hash check, and state readback. The Solstice path keeps no plugin state and needs no ROLI VST3 patch for its own DSP.

`MASTER` sets the output level of the active engine without changing the preset. Native startup uses the stored level or unity when no level is stored. A switch to VST3 applies the same level to the candidate before it becomes active.

### Load a preset

The Solstice engine compiles the immutable preset document before audio starts. The worker-thread compiler uses `LocalAssetResolver` for the six source types, each source asset, the route graph, filters, modulation curves, MPE configuration, and effect chain.

The engine uses the audio device sample rate from the first preset. A device that runs at 44.1, 48, or 96 kHz plays notes at the correct pitch and timing without another compile.

Sampler and Granular presets can store the instrument UUID with hyphens or as 32 hexadecimal digits. Both spellings select the same catalog entry. The resolver checks the instrument header and keeps the original spelling in the preset.

The compiler reports a blocked preset when it cannot resolve a required asset or a required sound rule. The active audio engine keeps the last sound until a new compiled preset is ready. The application then swaps the completed runtime state at a safe audio boundary.

After an upgrade, Solstice plays supported connections from Keytracking, Note On Randomise, Multi-mod and Note On Flip Flop. The [live connection matrix](MODULATION_SOURCES.md#live-connection-matrix) distinguishes source support from support for a particular destination. The [native coverage table](MODULATION_CONNECTIONS.md#native-coverage) separates pairs that compile from pairs that read the source during playback. The [Amp Envelope inputs](#live-amp-envelope-inputs) show which pairs control the rise, tail and level of each note.

An inherited pair outside live support can keep a known destination at its stored setting. It adds no offset and leaves other live connections intact. A setting of an inactive source or effect type receives no write. The [empty endpoint and curve rules](#empty-endpoints-and-curves) define which slots make no connection. Unknown endpoints, invalid curves and new unsupported connections stop compilation.

Unknown bytes remain part of the saved preset, but they do not enter the runtime graph. A missing optional rule cannot change the saved bytes. The UI marks the affected control or asset as read-only and names the blocked rule.

### Play a source

Each preset has six source slots. A source type can be Wavetable, Sampler, Noise, or Granular. Every type accepts the common source controls and the routes that the route index evidence supports.

Mute removes a source from the direct mix. If an enabled, unmuted source is soloed, the direct mix includes only soloed sources. If Pitch Keytracking is off, Wavetable and Sampler use middle C for playback. Granular uses the region root. The engine adds Octave Shift, Transpose and Fine Tune to each source's pitch before it applies Glide.

For Equator 1 oscillators and samplers, Solstice rounds `48 × Coarse` to the nearest semitone before it applies Fine and live pitch changes. A sampler uses the same semitone for region selection and playback. This keeps layered sounds in tune when their stored Coarse values differ slightly within one step.

Voice Mode `Mono Retrigger` and `Mono Legato` play one voice, as in Equator2. The voice plays the last key that is down. Keys that arrive at the same time play in event order, so the last of them sounds. When the sounding key goes up, the voice returns to the most recent key that is still down. Equator 1 presets keep polyphonic playback. Portamento Duration glides between notes in both mono modes.

When a held key changes in Mono Retrigger, the old voice fades linearly for 1 ms (48 frames at 48 kHz). Then the envelopes start again for the last key still down. If all keys went up during the fade, the voice stops. Keys on the same frame do not wait for a fade.

When the pitch glides, the oscillator starts after the fade while the routed Amp Envelope waits. At 48 kHz, the shortest attack starts 64 frames after the key change for a glide of up to 64 frames. For longer glides it starts at frame 128. A longer routed attack that normally waits one tick starts at frame 256 on those longer glides. A repeated pitch or zero glide time skips the extra wait.

Mono Legato keeps the envelopes and changes only the pitch, the filter note and the note modulation key. A key after all keys are up starts the same voice again and cuts its release tail. In Mono Legato, if that voice is still in its release, Equator2 fades it for 48 frames at 48 kHz before the new key starts. A legato key change in those 48 frames does not move the voice, and the key only stays in the held list.

Duration sets the speed of the straight part of a glide. In both mono modes, the pitch starts to move slowly, reaches that speed and stops at the target key. The [measured pitch curves](https://github.com/sabbour/solstice/issues/692) explain why the glide reaches the target later than the selected duration. A new key during a glide starts from the current pitch. Zero Duration skips the glide.

With Portamento Sync on, Duration selects the nearest of 29 beat divisions at the selected tempo. The zero-based index is `28 × Duration`, rounded to the even index at a tie. The index 0 gives an instant pitch change. The index 28 gives 16 beats. Duration `0.25` selects 1/8 beat, or 0.125 seconds at 60 BPM. Duration `0.5` selects 2/3 beat, or 2/3 second at 60 BPM. The ties `0.125` and `0.625` select the upper even indexes 4 and 18, or 1/16 and 3/2 beats. The ties `0.375` and `0.875` select the lower even indexes 10 and 24, or 1/4 and 6 beats. At Duration zero, Sync on and off produce byte-identical WAVs. With Sync off, Duration gives `10 × Duration³` seconds. The [VST3](SOLSTICE_VST3.md#play-midi-and-mpe) supplies the internal tempo or the last valid DAW tempo.

The Wavetable source reads the exact `id` of its `WAVETABlE` slot. The built-in IDs are `sine`, `sawtooth`, `square`, `triangle`, `pulse`, `digital_3`, `digital_4`, `digital_8`, `digital_9`, `digital_12`, `digital_19`, `digital_21`, `digital_22`, `digital_23`, and `digital_29`. Each selects a measured Solstice waveform without a catalog file. A 32-digit hexadecimal ID selects an installed wavetable by its exact identity. The exact legacy IDs `digital_1` and `digital_11` select the installed `Digital` wavetable. The numeric Equator 1 oscillator codes select the cycles and levels that Studio Player plays for those codes. The content browser offers the 44 Equator1 cycles as `digital_1` to `digital_44`. An ID in that range with no built-in formula and no installed file plays the digital cycle with the same number from the installed Equator2 or Studio Player VST3, as the numeric codes do. The resolver also reads user wavetables from `Documents\ROLI\Equator2\Samples\Wavetables` and user sample sets from `Documents\ROLI\Equator2\Samples`. The installed content keeps priority for an ID that both have. The [Equator 1 translation design](../design/equator1-translation.md#find-the-assets) lists them. The older IDs `Analog - Pro-1 Hard Sync`, `Cyberentix`, and `Hard-to-Comb` select silent compatibility tables. The optional `name` never selects a table. Solstice does not trim IDs or change case.

Both kinds of table use the same position, symmetry, unison, detune, stereo spread, and FM controls. The stored Unison value selects 1 to 10 voices for the editor. The playback engine scales this value to 1 to 5 oscillators. Each oscillator scales the stored amplitude by `0.5`. A stack without FM pans each oscillator with the source pan curve at its stereo spread angle and then multiplies the stack by `√2`. At the center angle, this gives `0.992025`. It rounds phase to single precision before it wraps. Wavetable converts its pitch offset in octaves to a frequency ratio with the Equator2 approximation `((128 + x) / (128 - x))^64`, where `x` is ln 2 times the offset. An offset of +12 semitones gives a ratio 6.8 ppm above 2. For 2,048-sample cycles, it blends between harmonic bands as pitch rises. Each band keeps the DC of its cycle, as in Equator2, so a cycle with an offset keeps that offset at every pitch.

The built-in `pulse` waveform uses Pulse Width as its duty cycle. The high part ends at the cycle boundary. At 25% width, the pulse starts low and rises three quarters of the way through the cycle. Before band limiting, the engine subtracts the offset from the unequal high and low times of the built-in `pulse`. At 25% width, a unit pulse runs from −0.5 to +1.5. At 50%, it runs from −1 to +1. Installed wavetable cycles keep their stored shape and offset.

The built-in `square` table and Equator 1 waveform `2` start low and switch high halfway through the cycle. This polarity makes Square reinforce Sawtooth when both start together at the same pitch.

Equator 1 oscillator waveform `0` starts low and ends high. Its high time ranges from 0.5% to 99.5% of the cycle as Pulse Width increases from 0 to 1. Solstice removes the cycle offset before band limiting.

An FM input adds the first channel of the selected source to the Wavetable phase. The input is taken after Source Level and before Pan and the Amp Envelope. One unit of input moves the phase by 16 cycles at full FM amount. When a routed Amp Envelope starts with its shortest attack, the source output follows the square of a linear ramp, and the FM input follows the ramp itself. When an FM modulator is selected and its amount is above zero, the carrier stack renders in mono without the stereo spread gain, even if the modulator is silent. An FM source renders even when it has no direct mixer send. If an FM input has zero amount and no route can raise it, the input does not affect source order.

Ring modulation takes both sources after Source Level and filtering but before Pan. It multiplies the two left channels together and the two right channels together. At full amount, the Ring Mod buses receive 1.4 times each product. The shortest routed attack applies the linear ramp once to each product. A source selected as its own ring modulator has no ring effect.

The Sampler adds Octave Shift, Transpose and rounded Coarse to the played key before it selects a region. For example, key 72 with Coarse at −12 semitones selects the same sample as key 60 with Coarse at zero. Fine and live pitch changes do not select another region.

Pitch Keytracking changes playback pitch without changing region selection. With Pitch Keytracking off, each layer plays at middle C plus the tuning offsets. In the example above, key 72 with Coarse at −12 plays the selected sample one octave below middle C.

The Sampler source reads its local sample set and applies start offset and level. Some instruments have velocity layers with overlapping ranges, such as 53 to 102 and 79 to 122. Equator2 then plays every region that holds the note key and velocity, each at full gain. For Attack - Mallets, Solstice now matches Equator2 within 0.2 dB at velocity 40, 64, 90, 100, 110 and 127. One note plays up to four regions.

The Granular source also reads a local sample set. It measures grain size as a multiple of the interval between launches. Position selects a start in the sample after the engine reserves one nominal grain length, up to 99.9% of the sample. A reverse grain starts that length farther into the sample. Pitch changes the read speed, not the start range.

The two grains share a random offset of up to 0.1% of the distance from Position to the last start. Each grain adds up to 99.9% of that distance times Start Position Random Depth. The offset goes backward for a negative scan and forward for a positive or zero scan. Each voice slot keeps separate random sequences for direction and for the other grain settings. A change to direction leaves the pitch and start sequences intact.

Scan Rate moves the start before each grain. A negative scan that crosses below the start of the range wraps before the grain plays. A positive scan that crosses above the end skips that grain and wraps for the next one. For example, Position 1 with Scan Rate above the center plays no first grain, and the next grains start near the beginning of the sample.

Each grain window rises to a peak at the Tilt position and falls to the end of the grain. The window is one frame longer than the grain size. As in Equator2, each side of the window lasts at least 1 ms (48 frames at 48 kHz), so Tilt 0 still rises over 1 ms and Tilt 1 adds a 1 ms fall after the grain size. Shape bends both sides with the expression curve of bend `1 − 2 × Shape`: Shape 0 is close to a rectangle, 0.5 is a triangle, and 1 is a narrow spike. As in Equator2, the engine divides the window by its area, with a gain of at most 3, so Shape changes the timbre but not the level until the window is very narrow. When more than two grains overlap, the engine divides each grain by half the number of grains in one window, so two grains at a time play at full level as in Equator2.

As in Equator2, each launch starts two grains at half level. Each grain of the pair takes its own random pitch, start position and direction. The first grain reads the left channel of the sample and the second grain reads the right channel. Stereo Width moves the first grain to the left and the second grain to the right: one side gets `1 + Width` times the grain and the other side gets `1 − Width` times, so the mid level stays the same. With both random depths at 0, a mono sample and a fixed direction, the two grains are equal. A stereo sample then plays with its own stereo image at Stereo Width 1.

Pitch Random Depth `d` selects a uniform speed ratio from `1 / (1 + d)` to `1 + d`. The pitch limits are 3.9 semitones at 0.25, 7 semitones at 0.5 and 12 semitones at 1. The Equator2 knob shows `24 × d` semitones, but Equator2 2.0.11 renders of a steady sawtooth sample reach 3.83, 6.97 and 11.93 semitones at these depths. Each grain reads the sample without filters, at the sample level times the window. The reader keeps double precision for phase and uses single precision for each sample position before linear interpolation.

With BPM Sync on, Rate selects a musical launch interval and Grain Size keeps the same interval multiplier. A valid host tempo changes the launch rate and the window duration together. Invalid tempo uses 120 BPM. Rate selects one of 22 envelope divisions, from 1/32 beat at the top of the range to 4 beats at the bottom. The step is the nearest whole number to `21 × (1 − Rate)`, and a half step goes to the even number. For example, Rate 0.5 launches a grain every 1/3 beat. Equator2 does not stop grain launches at the top of the range. The first grain sounds one frame after note-on. Without BPM Sync, Equator2 launches the next grains a whole number of frames apart: the sample rate divided by the Rate in Hz, rounded down, minus one frame. For example, 16 Hz at 48 kHz launches a grain every 2999 frames.

At Position 1, a grain with no scan movement or accumulated scan offset starts at the end of its start range. Start Position Random Depth does not move it beyond the end.

In Note mode, Granular selects the first region that includes the played key and velocity 127. It keeps this region for later grains. The stored `Granular Sampler Index` does not select a velocity layer in Note mode. Strike routes still use the played velocity.

In Index mode, Granular selects the nearest region in instrument order. `Granular Sampler Index` runs from 0 for the first region to 1 for the last. Index mode plays a region of a Granular instrument as if its root were middle C. Equator2 plays note 60 at the recorded pitch of the region and note 72 one octave higher. A Granular instrument has kind 1 in its version 2 header. A region of a Sampler instrument keeps its root note in Index mode. When a route moves `Granular Sampler Index` after note-on, each new grain plays its region at the same note pitch as the note-on region. The engine applies the root note, sample rate, tune, and transpose of the grain region.

Each Noise source slot uses a different seed. Each voice slot keeps its own generator across notes, and all voice slots of a source start from the same seed. Thus Noise notes that start together play the same stream and add in phase, as in Equator2, where a chord of three notes has three times the RMS of one note. At zero Width, both channels receive the sum of the two draws times `1/√2`. Intermediate values blend the mono sum and the separate draws.

The source parity matrix accepts scalar close behavior. It does not compare complete sample streams. A close pass limits each dB residual to 4 dB and onset residual to 2,048 frames. A mismatch without metrics stays a mismatch. Solstice still needs an exact repeat for every source case. A blocked or unexpectedly silent reference, missing asset, or invalid control direction fails the matrix. Ten documented silence checks stay separate from audible field evidence. A silent case or control never earns an audible field pass. A field with only one audible value has no audible field proof.

White Noise discards draws with a magnitude of `1 − Density^4` or less. Pink Noise uses the Equator2 generator: the LCG `x × 1103515245 + 12345` read as a signed 32-bit value, into a third-order pinking filter with a gain of 2. Equator2 renders a voice in segments. A segment ends at an event and every 109 frames at 48 kHz after the note-on. With 512-frame host blocks, Equator2 also ends a segment every 512 frames. Solstice ignores host block edges, so its output is the same for any host block size. In each segment, the left channel takes the next part of the stream and the right channel takes the part after it. The two channels thus share some bass, and the Width 1 channel correlation is about `0.23`. Pink Noise discards filtered samples with a magnitude of `0.2976 × (1 − Density)` or less before the Width mix. Zero Density keeps rare Pink Noise peaks. Crackle plays sparse clicks even at zero Density. A higher Density adds more clicks.

The engine resolves each asset on an active signal path before it prepares voices. An inactive source can keep an unresolved reference because it produces no signal. A missing active Wavetable or sample never falls back to a different asset. The UI shows `Asset unavailable`, and the previous compiled sound stays active.

The local resolver tries instrument copies with the same UUID in catalog order. It uses the first copy with a complete region map and readable samples. It never selects another UUID or substitutes a different sound.

Some Glitch files contain two or three copies of one wavetable with different IDs. Solstice keeps the first ID and plays the cycles once. It rejects a second table with different audio. If an instrument specifies an end beyond its sample, playback stops at the end of the sample. Solstice keeps spaces at the end of instrument folder names to find the samples in `Double Bass - Dark Mono`.

### Route and modulate sound

The engine applies the same source sends, filter sends, FX sends, Dry sends, and feedback values as the preset routing graph. The amp envelope and the five LFO sources, Multi-mod, Math, Random, macros, MPE Expression, and Keytracking can drive the proven destinations in the route matrix. A stored route with an inactive destination stays in the preset and produces no runtime write.

[Note and Multi-mod sources](MODULATION_SOURCES.md) defines Keytracking, Note On Randomise, Multi-mod and Note On Flip Flop playback. Each source shapes its value before the connection applies its own transfer curve.

Source Level and Pan apply before the source filter. Source Pan uses the reference pan curve `g(a) = 1 - (0.510187924 - 0.0425156616 a²) a²`. The left channel uses `a = (Pan + 1) π/4` and the right channel uses `π/2 - a`. At center, each channel has a gain of `0.701467`. Each source send uses its stored value as a linear gain. The source filter affects direct sends and sends to the shared filters. A new voice starts with empty filter history.

Wavefolder Drive adds 0 to 40 dB before the filter folds the signal with a sine curve. At zero Drive, small signals have unity gain in the passband. At high Drive, the strongest harmonic depends on the input waveform and level.

Shared filters process the mix of source sends for each voice. When a filter is off, audio passes through it unchanged. In Serial, Filter 1 feeds Filter 2 and the result goes to Input 1. In Parallel, each filter feeds its own mixer input. In Summed, both filters feed Input 1. In Mixed, Filter 1 feeds Input 1 and adds its signal to Filter 2, which feeds Input 2.

The shared filters accept all 15 types in the [filter table](FIELD_VALUES.md#filters-and-keytracking). Cutoff and Tone use the frequency ranges in that table. At full positive keytracking, each octave above MIDI note 60 doubles cutoff. Filter 1 and Filter 2 of an Equator2 preset add Octave Shift and Transpose to the played note before keytracking, as Equator2 does. Source Coarse and Fine Tune do not move the filter note. Negative keytracking moves cutoff in the opposite direction. Tone applies its high-pass and low-pass filters before or after the main filter, as set by PRE or POST. The low-pass, notch and state-variable low-pass filters fade in from the first note frame without a silent startup hold.

At high cutoff settings, SV LP12 increases the treble in both source and shared filters. The [filter response](FIELD_VALUES.md#filters-and-keytracking) applies to each stage, so two SV LP12 filters in series increase the treble twice.

Shared filters and source filters add the Comb return to the dry signal in both Equator 1 and Equator2 presets. Comb Mix sets the signed return level. At zero Mix, the dry signal stays unchanged even when Feedback is active. A negative Mix reverses the polarity of the return.

The delay increases linearly from 0.2 to 20 ms, plus one sample for the return path. At 48 kHz, a stored delay of 0.25 gives the first echo at frame 248. A Macro offset of 0.5 moves it to frame 723, as does a stored delay of 0.75.

When modulation moves the delay between samples, the Comb filter reads the two samples around the new delay. It uses the previous return on each channel to calculate the fractional delay. This keeps a steady input steady as the delay moves and prevents high-frequency noise.

Drive acts only on the LP12, LP24, HP12 and HP24 filters. In Equator2 renders of noise, Drive from 0 to 1 does not change the level of the BP, NOTCH, COMB or state-variable filters, so the engine leaves them unchanged. All four types use one Drive stage before the filter: a gain from the measured curve, then a cubic soft clip. Equator2 sine sweeps through LP12 and LP24 give the same level within 0.1 dB at each Drive and input level. The small-signal gain is 2.75 at Drive 0.5, 6.23 at 0.75, 9.94 at 0.9 and 13.28 at 1. The clip is `c × (z − z³/3)` with `z = x / c`, limited to ±1, and `c = 0.659`, so the output stops at 0.439. This model fits the Equator2 sine waveforms within 2 percent RMS residual at three input levels. In a low-level wavetable test, HP24 at Drive `0.2012` increased RMS by a factor of `1.148`. LP24 at Drive `0.232` increased RMS by a factor of `1.244`. Each comparison uses the same filter at zero Drive.

Equator 1 has no Drive control. Its LP12, LP24, HP12 and HP24 source and shared filters still apply the cubic soft clip before the filter. They use unity gain and `c = 0.9`, so the peak input to the filter stays within ±0.6.

A modulation connection has an amount and an ordered transfer curve. The current source value moves through that curve. The amount moves the destination around its base value by the proven range for that destination. A destination knob shows its base value, the active movement span, and the current modulated value.

The native engine evaluates slow source and effect modulation every 16 samples and smooths the result between updates. MIDI changes apply at their sample offset. Amp Envelope routes and note envelopes keep their sample timing. Unchanged filter coefficients stay active until the control moves enough to change the sound.

If a modulation route blocks compilation, the desktop engine and Solstice VST3 name its position in `MODMATRIX` and both stored endpoint IDs. The message distinguishes an unsupported route, a duplicate route, an unsupported curve or amount, and the route limit. Solstice retains the preset bytes and the accepted processor.

The preset parser exposes each Keytracking mode and point list. It also exposes both Multi-mod point lists and both `MULTI_MOD` references. Open and save preserve these blocks byte for byte. The runtime compiler copies [route and Expression curves](#route-and-expression-curves) into fixed storage.

The runtime compiler accepts Keytracking, Note On Randomise, Multi-mod and Note On Flip Flop as note-owned or global modulation sources. It keeps 128-point Multi-mod shapes separate from 16-point route curves. The same compiler serves the desktop engine and the Solstice VST3. Preset state contains no random sequence, flip side, clock phase or note value.

The compiler keeps a valid 2.0.11 sound path when a 2.0.6 preset has no Multi-mod blocks. The preset upgrade supplies the existing triangle defaults. The runtime asset resolver also reads the legacy `digital_11` and `sawtooth` wavetable IDs without changing preset bytes. The native gates in [Modulation sources](MODULATION_SOURCES.md#native-implementation-gates) name the unmeasured source rules that stop compilation.

The six source slots share the Amp Envelope settings. The compiler accepts `Amp Envelope:0` routes to `Output Mixer Gain:0`, `Output Mixer Gain:1`, and `Output Mixer Gain:2`. The processor evaluates the curve for each voice. It adds the result to the linear base gain of the bus, then clamps the sum to 0 to 1. The filter sends and direct source sends join before these gains apply.

A route can use a positive or negative amount. Duplicate connections and unknown source or destination IDs stop compilation. [Amp Envelope playback](#amp-envelope-playback) defines the signal that feeds these routes.

An Amp Envelope output route gives short nonzero attacks a minimum ramp of 2.25 ms. A longer attack starts with a hold of 109 frames at 48 kHz, which is one voice segment. The first attack step plays 109 frames after note-on. The hold uses the Attack value at note-on after routes, so a Macro route to Attack and the same fixed Attack play identically. A base gain on an output bus does not remove the hold. Routed release follows a voice timing grid of 109 frames at 48 kHz. A routed Decay shorter than one tick ramps from the peak to Sustain over one whole tick. Without BPM sync, a routed Attack or Decay of one tick or more rounds down to whole ticks, as Release does. In ADADR, Attack and Decay keep their full times. A routed Pluck starts at the same tick as a routed release would, and its time rounds down to whole ticks. At each tick, the gain ramps to the Pluck value at the end of the tick. A Release that follows Pluck, or Decay in ADR, starts at the tick where that stage ends. If the last Pluck tick holds, the first Release tick catches up. Only a Release after note-off waits for the second tick.

The routed Amp Envelope gain moves on the same ticks in every stage. In Decay, Sustain, and Release, the gain ramps along a straight line to the envelope value at the end of each tick. In Attack, the gain follows the Attack curve. When a tick passes the end of a 512-frame host block, the gain holds from that tick to the end of the block. The gain then continues along the ramp of that tick, and the next tick ramps to the envelope value again. Equator2 renders with 512-frame blocks show these holds in every envelope stage. Solstice uses a fixed 512-frame grid from the processor start for these holds and for the Pluck and LFO level holds, so the same input gives the same output at any host block size. The first tick of a note does not hold. Without them, the bands below and above the note are up to 18 dB quieter than in Equator2.

An LFO route to Source Level uses the same 109-frame grid. At each tick from note-on, the voice reads the routed level and ramps its gain to that value over the tick. The first ramp starts from the unmodulated Source Level gain, so a note that starts in a silent part of the LFO cycle plays a short fade. An LFO with Fade at 0 has its full depth at note-on, so this first ramp already goes to the LFO value. When a tick passes the end of the audio block, the gain holds from that tick to the end of the block, and the next tick catches up. Equator2 renders show these steps at the edges of each LFO lobe. Without them, the level falls to zero along a straight line and the low and high frequency bands differ from Equator2.

An Envelope 2 to 5 route to Source Level uses the same grid, but each tick ramps the gain to the envelope value at the end of that tick. Thus an Envelope 5 with Attack 0 fades the note in along a straight line over the first tick, and a release ends with the gain exactly at zero on a tick. As for a routed Amp Envelope, an Envelope 2 to 5 attack longer than 2.3 ms starts one tick after note-on, and the first tick stays silent. In the #398 Envelope pairs, Equator2 renders show both the first-tick fade and the one-tick delay. With these rules, the native renders of the Envelope 3 and Envelope 5 pairs match Equator2 to within 0.0005 of full scale.

The Triangle LFO is 65/64 as deep as a unit triangle and starts 1/256 cycle into its rise. In bipolar mode it reads −1 at note-on and peaks at 65/64. Unipolar mode is the bipolar value shifted to the 0 to 1 range in the same way as the other shapes. Equator2 renders at 4 Hz and 8 Hz, with LFO Level and route amount exchanged, give the same depth and the same phase offset.

The first note on each voice after the engine loads the built-in `sine` Wavetable plays at 1/4 gain for one tick. The gain then rises by 1/4 per tick to full gain at four ticks (436 frames at 48 kHz). If a tick crosses a block boundary, the gain holds until the next block. The next tick makes up the difference. Later notes on the same voice start at full gain. A note that starts while another note holds uses a new voice, so it also ramps the first time.

If the engine processes a silent block and then loads the same Sine table again, unused voices start at full gain. Silence alone does not remove the ramp. Two loads without audio processing between them also keep the ramp. Other wavetable assets start at full gain.

The five MPE curve families use the native `STRIKE`, `GLIDE`, `SLIDE`, `PRESS`, and `LIFT` blocks. Each family stores four ordered curves in fixed runtime storage. An empty stored curve gives the identity transfer. Each expression point can bend the next segment with a coefficient from −1 to 1. The engine applies the observed Slide absolute or relative coordinate mode before the modulation calculation.

The processor accepts channel-aware Note-on, Note-off, Pitch Bend, CC 74, Channel Pressure, and Reset events with sample offsets. Each voice keeps Strike, Glide, Slide, Press, and Lift values. Note-on and Note-off keep the note velocity. Glide, Slide, and Press messages update only voices on the message channel.

Each MPE member channel keeps its latest CC 74 value, including values before Note-on. The default value is 64. The processor resets the value to 64 after the last held note ends on that channel. A CC 74 at the same sample frame as Note-on sets the origin in either event order. A later CC 74 moves Slide from that fixed origin.

At Note-on, a voice copies the channel value as its origin and current Slide value. In absolute mode, the engine maps the copied value through `cc / 127`. In relative mode, the engine first expands 7-bit values to 14-bit with integer math:

```text
x = cc <= 64 ? cc × 128 : 8192 + (cc - 64) × 8191 / 63
```

For a strike origin `s` and current value `x`, relative Slide is `+1` when `x = 16383`, `0` when `x = s`, and `(x - s) / (x < s ? s : 16383 - s)` otherwise. Thus a note that starts at CC 74 value 127 starts at `+1`. The engine applies the selected Slide Expression curve after this calculation for each lane.

Glide (`Glidetracking:0` to `Source N:1`) bends source pitch over the member range in [Note Configuration](EDITOR_UI.md#first-row). The default is 48 semitones. The global wheel adds a separate pitch change to each member. In Standard mode the wheel uses the Standard range on the input channel. A range of zero disables that pitch change. A change to the channel layout stops held notes so the new filter cannot drop a release.

Strike 1 changes the level of the Amp Envelope (`Amp Envelope:4`) or Envelope 2 (`Envelope 2:4`). Each note starts its own Envelope 2 through 5. The envelopes use their stored repeat, sync and slopes. At note-off, Release starts from the current value and does not stop the voice.

Envelope 2 through 5 accept live Attack, Decay, Sustain, Release, Level, Pluck Off Level and Pluck Off Width inputs. Each numbered envelope owns its settings and stage. A route leaves the other envelopes unchanged. The native compiler accepts independent gesture, macro and note-source inputs for these controls.

Strike 1 and Envelope 2 can both move Filter 1 Cutoff (`Filter 1:0`), Wavetable Position (`Source N:4`), and Granular Grain Tilt (`Source N:18`). The engine applies the Strike expression curve before the route curve. It adds the weighted route values to the normalized base setting and limits the sum to 0 through 1. Cutoff then follows the logarithmic frequency scale. Each voice reads the current wavetable cycles or grain window without a change to other notes. If a preset omits Wavetable Position, the engine reads the older Oscillator Wavetable Position field.

Filter 2 Cutoff combines the macro and note routes for each voice. Each note keeps its own Wavetable Symmetry, Unison, Detune and Stereo Spread. For cycle phase `x` and Symmetry `s`, Symmetry uses two lines through `(0, 0)`, `(0.5 + 0.3s, 0.5 - 0.3s)`, and `(1, 1)`.

The engine adds the modulation to the stored Unison value before it rounds the result to an oscillator count. The oscillators start in phase and use equal-power pan. From left to right, the frequency ratios for Detune `d` are `1`, `1 + 0.05d`, `1 / (1 + 0.05d)`, `1 + 0.10d` and `1 / (1 + 0.10d)`. A smaller stack uses the first ratios in this order. A change to the oscillator settings keeps the phase of each active oscillator.

### Route and Expression curves

The native engine plays bends and vertical steps in both upgraded presets and current `2.0.11` presets. The [preset format](PRESET_FORMAT.md#modulation-and-curves) defines the stored tokens. Expression curves and route curves use the same point order but different bend rules.

#### Empty endpoints and curves

An inherited connection with exactly one `No Modulation:0` endpoint reserves an empty slot. The other endpoint must be a known source or destination in its own role. For example, `Lift 1:0` to `No Modulation:0` and `No Modulation:0` to `Source 1:15` produce no runtime route. An empty slot never reads a source, writes a destination, or changes another route. This holds even with a nonzero weight and a constant nonzero curve.

This exception follows the [inherited endpoint pair](PRESET_FORMAT.md#imported-preset-path), not the position of the route. A new pair or a reopened `2.0.11` file has no such exception. The compiler rejects a placeholder in a current route, two empty endpoints, and variants such as `No Modulation:1`. Unknown endpoints never become empty slots.

An empty Expression curve passes its input unchanged. With zero weight, including signed zero, an empty route curve produces no runtime route. A nonzero weight requires a populated route curve. Zero weight does not excuse an unsupported pair or an invalid populated curve.

Some older factory presets connect `Amp Envelope:0` to itself with zero weight. This pair keeps the stored attack and adds no modulation. The same rule applies after **Save As** and reopen in `2.0.11`. The compiler still checks the curve and rejects duplicate pairs.

Each stored connection counts toward the limit of 256, including empty slots. The compiler rejects a repeated source and destination pair. It checks the endpoints, weight, and curve even for a connection that makes no runtime write. The weight must be finite and fit in a runtime float. The coefficient limits do not limit the weight.

#### Point ranges and order

A populated curve has 2 through 16 points. Each coordinate and coefficient must be finite. Both coordinates use the inclusive range in this table:

| Curve | Minimum | Maximum |
| --- | ---: | ---: |
| Route, Strike, Press, Lift, absolute Slide | 0 | 1 |
| Glide, relative Slide | −1 | 1 |

For Slide, the first stored X selects the stored range: `0` means absolute and `−1` means relative. A different first X fails compilation. The [Slide conversion](PRESET_FORMAT.md#load-time-changes) maps both coordinates into the selected mode before evaluation. It keeps the order and coefficients, so equal X values remain equal.

X can stay equal or increase. Y can rise or fall. Each `coef` must be in `[-1, 1]`, including the final coefficient and those on vertical segments. The compiler rejects a decrease in X, an invalid count, or a value outside its range. It never repairs a curve by sorting or clipping. A bad Expression curve blocks the candidate even without a live route. A failed compile leaves the accepted sound and the document intact.

#### Transfer rule

For an input below the first X, the result is the first Y. For an input above the last X, the result is the last Y. At an exact X, the first point at that X supplies the result. This rule includes repeated first and last coordinates and a curve with all X values equal.

Between distinct X values, the left point is the last point at the lower X. The right point is the first point at the higher X. Thus the curve approaches the first Y of a step and leaves from its last Y. No calculation divides by a vertical segment's width.

For left point `(x0, y0)` and right point `(x1, y1)`, the left coefficient `c` bends the segment. A positive Expression coefficient raises the output. A negative coefficient lowers it. The change has the same direction on rising and falling segments.

```text
t = (input - x0) / (x1 - x0)
r = (1 - 0.9 * abs(c)) / (1 + abs(c))
k = r if c * (y1 - y0) >= 0 else 1 / r
f = t / (t + (1 - t) * k)    for Expression
f = t ^ (2 ^ (2 * c))         for a route
output = y0 + (y1 - y0) * f
```

Here `^` means exponentiation. Zero gives a straight line. A vertical segment and the final point have no outgoing interval of positive width, so their coefficients add no bend.

For example, velocity 82 gives a Strike input of `10532 / 16383`. With endpoints `(0, 0)` and `(1, 1)` and `c = −2/3`, the output is `0.30168`. A single Strike curve can set the note level, the filter cutoff and the envelope that moves Wavetable Position.

For an MPE source, the Expression output feeds the route curve. The engine multiplies the route output by the signed stored `weight` once. The destination then applies its existing range and sum rules. The amount scale of the MOD MATRIX display does not rescale the stored weight.

### Amp Envelope playback

In [AMP ENV](EDITOR_UI.md#lower-workspace), you can change how fast a note rises, how it repeats and how it ends. Each note follows its own envelope, even when two MPE channels play the same pitch. The six sources of that note follow the same shape. Each output route receives the envelope with Level and Strike applied once.

Attack Slope changes the shape of the rise without changing its duration. A negative slope starts slowly. A positive slope starts quickly. Zero keeps the original ramp, including the short routed attack. The graph and the sound must bend in the same direction.

Repeat Type controls what follows Decay and what happens when you release a key:

| Value | Mode | While you hold the key | At note-off |
| --- | --- | --- | --- |
| 0 | ADS-R | Attack and Decay lead to a steady Sustain level. | Release starts at the current level. |
| 1 | ADR | Release follows Decay without a hold. | An early note-off starts Release. A later note-off cannot restart it. |
| 2 | ADADR | Attack and Decay repeat until note-off. Each Decay falls to zero, and Sustain has no effect. | The loop stops and Release starts at the current level. |
| 3 | ADS-PR | Attack and Decay lead to Sustain. | One Pluck stage precedes Release. Pluck Off Level sets its peak and Pluck Off Width sets its duration. |

Each new note starts a fresh Attack. A repeat changes the envelope without restarting the source or triggering a new note. A stolen voice loses its old loop and release. Reset stops all envelopes immediately.

When Strike drives Amp Envelope Level, Lift at or above the Strike value ends the direct output of a pitch-keytracked source without a tail. The source still supplies FM and Ring Mod inputs during Release. Thus a Noise modulator keeps moving the carrier while the carrier releases. Wavetable, Sampler, Granular, and fixed-pitch sources keep the normal Release stage after note-off.

With **SYNC** off, Attack and Decay use the [free times](FIELD_VALUES.md#envelopes). With **SYNC** on, Attack and Decay use musical divisions. One quarter note lasts 500 ms at 120 BPM and 1 s at 60 BPM. Release and Pluck Off Width keep their free times in both states. A tempo change keeps the stage position and changes the time left. The standalone Solstice engine uses the [GLOBAL internal tempo](EDITOR_UI.md#global-preset-settings), which starts at 120 BPM. The plug-in uses the [selected clock](SOLSTICE_VST3.md#play-midi-and-mpe).

The [editor](PRESET_LIBRARY.md#edit-and-save) keeps the same field permissions for supported older presets and format 2.0.11. A mode change preserves inactive values. An unsupported value names the field and leaves the previous sound active. Opening and playing a preset preserve its bytes. A no-edit save preserves unknown bytes, including during an explicit format upgrade.

The [Amp Envelope design](../design/amp-envelope-compatibility.md) covers [#297](https://github.com/sabbour/solstice/issues/297), [#298](https://github.com/sabbour/solstice/issues/298) and [#299](https://github.com/sabbour/solstice/issues/299). Acceptance requires an audible comparison for each control, a clock change during a note and a clean restart after voice theft. Each installed case must compile, resolve its active assets and render audio through the common audit.

### Live Amp Envelope inputs

You can use a macro to change the rise and tail of a chord. Press can shorten the rise of one note while Strike sets its level. These are playback targets for [#274](https://github.com/sabbour/solstice/issues/274) in both native players. [#314](https://github.com/sabbour/solstice/pull/314) added slope, repeat and sync behavior to the envelope itself.

The [audit](../../test-data/equator2-2.0.11/evidence/preset-audit.md#existing-route-work) counted ten Macro to Attack failures, four Macro to Release failures and four Press to Attack failures. It counted the first error per file. Dark Tunnels has both Macro routes. The two Macro to Envelope Sustain failures concern `Envelope 4:2` in Complex Ambience. They give no evidence for Amp Sustain.

#### Which pairs play

The columns give the [destination indexes](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) after `Amp Envelope`. In the [native compiler at `c4a391ea`](https://github.com/sabbour/solstice/blob/c4a391ea2115989c6c61a770d9b721fa568003c9/src/synth/RuntimePreset.cpp#L1483-L1668), **Live** means that the pair drives the destination for supported source settings. **Missing** means that the compiler rejects a current pair. Neither a recognized ID nor an inherited fallback proves playback.

| Stored source | Attack `:0` | Release `:3` | Sustain `:2` | Level `:4` |
| --- | --- | --- | --- | --- |
| `Macro:2` (Macro 3) | Live | Missing | Missing | Missing |
| `Macro:0`, `Macro:1`, `Macro:3`, `Macro:4` | Missing | Missing | Missing | Missing |
| `Press N:0` (1–4) | Missing | Missing | Missing | Missing |
| `Strike 1:0` | Missing | Missing | Missing | Live |
| `Strike N:0` (2–4) | Missing | Missing | Missing | Missing |
| `Keytracking N:0` (1–4), `Note On Randomise N:0` (1–4), `Multi-mod N:0` (1–2), `Note On Flip Flop 1:0` | Missing | Missing | Missing | Live |
| `Slide N:0` (1–4), `Glide N:0` (1–4), `Lift N:0` (1–4), `Glidetracking:0` | Missing | Missing | Missing | Missing |
| `Envelope N:0` (2–5), `LFO N:0` (1–5), `Math N:0` (1–4) | Missing | Missing | Missing | Missing |
| `Amp Envelope:0` (feedback) | Missing | Missing | Missing | Missing |

All five macros and all four Press and Strike lanes must drive each of the four destinations. The same rules apply to the other independent sources in the table. Each pair needs a valid source mode and its own audio proof. The [source limits](MODULATION_SOURCES.md#native-implementation-gates) still apply. An unknown mode cannot use a default waveform or another lane.

As a source, `Amp Envelope:0` supplies the finished envelope. As a destination, it means Attack. A direct or indirect return to the same envelope needs a measured feedback rule. Until then, the pair stays unsupported. Decay `:1` and Pluck controls `:5` and `:6` also play live.

#### How the inputs combine

At each frame, the engine processes events in input order before it reads the sources. The five [macro values](SOLSTICE_VST3.md#automate-performance-controls) apply to all voices from the start of the host block. `Macro:0` through `Macro:4` select Macro 1, Macro 2, Macro 3, X and Y in that order. Each voice reads its own note sources once for all six slots. A numbered gesture uses its own Expression curve before the route curve. `Glidetracking:0` stays distinct from the numbered Glide lanes.

For each destination, the engine sums [signed offsets](MODULATION_SOURCES.md#apply-a-connection) in `MODMATRIX` order. Each nonzero route uses its unipolar or bipolar transfer and stored weight once. [Keytracking Scale and limits](MODULATION_SOURCES.md#keytracking) act on the sum before addition to the stored base. The engine then clamps once to `[0,1]`. A base of `0.8` with offsets `+0.4` and `−0.3` gives `0.9` on every frame.

These rules also apply to controls that shape a modulation source. For example, Keytracking Limit MAX can cap the Strike offset on Envelope 2 Decay before that envelope moves Filter 1 Cutoff.

The resulting value `v` controls one part of the note:

| Destination | Response |
| --- | --- |
| Attack | Free time is `0.0001 + 31.9999 × v²` seconds. With Sync on, the nearest integer to `28 × v` selects the [beat division](../../test-data/equator2-2.0.11/evidence/amp-envelope-compatibility/README.md#bpm-sync). Ties round up. Index zero takes one frame. Other divisions take `60 × beats / BPM` seconds. |
| Decay | Free time is `0.0001 + 31.9999 × v²` seconds. With Sync on, it uses the same beat divisions as Attack. |
| Release | Time is `0.005 + 31.995 × v²` seconds in both Sync states. A change during Release changes the remaining time. |
| Sustain | Decay moves from one toward the current `v` at its current curve position. A held plateau follows `v` directly. |
| Level | The unscaled envelope times `v` feeds the routes from the Amp Envelope, including output routes, Equator 1 source level routes and Granular Scan Rate. Level stays live through Pluck and Release. |
| Pluck Off Level | The Pluck peak moves from the note-off value toward one by `v`. |
| Pluck Off Width | Time is `0.0001 + 1.9999 × v²` seconds in both Sync states. |

When a duration changes, the engine keeps the slope, fractional progress and any remaining hold or delay. It emits the current level before the next increment. A tempo change affects synced Attack and Decay from the first frame of the block. The [output timing rules](#route-and-modulate-sound) apply after conversion. An input alone never adds a minimum ramp, onset hold or release grid.

An output route uses its own curve instead of a second envelope gain. On the direct path, a live Strike to Level route replaces the default velocity multiplier. Installed Wavetable assets and the Sine source use unity note-on velocity. Every source in a preset uses unity velocity unless Strike routes to the Amp Envelope. Equator2 plays a Sampler and a Granular source at the same level at velocity 40, 100 and 127 without that route. It also plays an Equator 1 Sampler or Noise source at the same level at velocity 50 and 100. The direct path applies only to an Equator 1 preset, which has no output routes. On this path, the Amp Envelope does not change the output gain. Only its routes to the source levels set the level, so Amp Envelope Level 0.5 has the same effect as a route weight of 0.5. The Amp Envelope still ends the voice. A current-format preset with no output route plays at full level, as [output connections](MODULATION_CONNECTIONS.md#combine-routes-and-notes) define. Saw and the other sources use velocity directly. Strike to Attack alone keeps that multiplier. A zero base Level still needs the source assets because a route can raise it.

#### Which note changes

Strike keeps the note-on velocity. Press follows channel pressure on held notes of that channel. At note-off, the voice retains the last pressure and takes Lift from the release velocity. Each of these three inputs uses the MIDI value divided by 127 before Expression. A new note on that channel cannot change the old tail. Lift cannot move a completed Attack.

At note-off, ADS-R captures the current unscaled envelope for Release. Later Sustain changes cannot move the tail. ADS-PR returns from one Pluck to the captured value before Release. The Pluck rises to its peak in the first half of its time and falls back in the second half. ADR uses the Decay endpoint for automatic Release. A later Lift can change the remaining time but cannot restart Release.

Envelope 2 through 5 move on the voice timing grid of 109 frames at 48 kHz, as in Equator2. Release and Pluck start at the second tick after note-off, and their times round down to whole ticks. A time shorter than one tick stays as it is. Equator2 renders show this: with an Envelope 5 route to Source Level, the level holds for about two ticks after note-off. Without the grid, the tail ends earlier and is 3.5 to 3.9 dB quieter than in Equator2.

ADADR starts each repeat at the current Decay endpoint with the latest Attack and no new onset hold. A zero Sustain or Level never frees a held looping voice. Note-off stops the loop even at a boundary. The voice starts Release at its current unscaled value.

A new strike first selects a held voice with the same origin, channel and key. Otherwise it takes a free slot or steals the oldest serial. The new serial starts with fresh expression, offsets, stage, loop and delays. A note-off for a different identity cannot end the replacement. The latest strike owns the next matching note-off, including a zero-velocity note-on.

[All Notes Off and All Sound Off](SOLSTICE_VST3.md#play-midi-and-mpe) release and clear the affected voices, respectively. Reset clears all voices. A compatible live edit keeps each continuing voice and its progress without another strike. A mode change applies to the next note.

#### Edit and save

The [matrix, pop-up and ring](EDITOR_UI.md#right-click-modulation-pop-up) share the same routes. In an editable preset, you can add or remove a supported pair and edit its amount or curve. The four knobs keep their base values and show live movement. Amount shows `100 × weight`. Read-only presets disable edits. An unavailable pair shows the reason and offers no new connection.

The [upgrade](PRESET_FORMAT.md#imported-preset-path) from `2.0.6` through `2.0.10` plays supported pairs exactly like `2.0.11`. An unsupported inherited pair between known endpoints contributes nothing to the sum. An amount or curve edit retains the pair. Replacing an endpoint or reopening a saved current copy requires current validation.

The [curve and endpoint rules](#empty-endpoints-and-curves) still apply. A rejection names the route number and both endpoints and keeps the accepted sound. Undo to the opened state and a no-edit save preserve the original bytes. Playback never writes voice state or live values to the preset.

#### Audio proof for each pair

1. A steady Dry tone uses the same preset, assets, events and tempo in Equator2 and Solstice. Each pair needs an [audible-pass](../design/differential-parity.md#decide-the-case-outcome) against a zero-weight control. Scalar results include readback, onset, quarter-stage levels, Sustain RMS, peak, loop periods, Pluck timing, tail end and the first failed metric.
2. Positive, negative, bent and stepped routes give the expected movement. Opposing routes test both clamps and cancellation. Zero weight matches removal. Direct and routed output tests detect double gain. A change during Attack or Release changes the remaining duration without another onset.
3. Two member channels play the same pitch with different velocities and pressure. Each voice matches its isolated render. All four modes cover early release, boundary release, voice theft and reset. A curved loop crosses a division boundary and a 120 to 60 BPM change. Release and Pluck keep their free times.
4. Native repeats match sample for sample across irregular splits at frames 511, 512 and 513 with the same event and clock timeline. Rejected edits keep the held sound. A supported inherited pair and its reopened copy sound alike and preserve unknown bytes.
5. The common audit checks Dark Tunnels, A Billion Light Years and Veridis Quo - Arpeggiator. Balcony (`2.0.9`, route 2) tests `Macro:0` to Sustain. Dreaming of Bali (`2.0.11`, route 1) tests `Lift 2:0` to Release. Creep Bell checks the existing Macro 3 and Strike 1 routes. Each result needs resolved assets, finite audible audio and measured movement. A later blocker stays visible.

### Process voices and effects

The engine honors the preset voice mode, polyphony, portamento, and pitch rules. One voice owns its source phase, envelope state, MPE values, and local modulation values. The engine processes each block in this order:

1. MIDI and MPE values
2. Global and per-voice modulation
3. Six sources
4. Source routing and filters
5. Effect routing and the 12 effect slots
6. Preset Level and live master level

The processor applies Preset Level after it mixes the effect lanes and Dry. The preset gain is the [Source Level curve](FIELD_VALUES.md#sources) times `10^0.3`. The live master level multiplies this gain. With no stored value, the native master starts at unity gain (normalized position `0.66048354`). Position `1.0` doubles the amplitude. Differential proof records the reference readback or an explicit unavailable state.

The effect chain accepts the effect types that the preset schema defines. It uses the stored slot order, power state, settings, and routes. An unsupported effect returns a compile error instead of a silent omission.

Slots 1 to 6 process FX 1, and slots 7 to 12 process FX 2. Empty slots and powered-off slots pass audio unchanged. The output VCAs apply to FX 1, FX 2, and Dry before the lanes. Dry bypasses the effect rack.

Equator 1 presets use Mixed routing. Room Reverb in slot 7 receives the output of the FX chain even when the separate Reverb send is zero.

The Mixed modes add processed FX 1 to FX 2 and clear the direct FX 1 return. The Parallel modes keep both lane returns separate. The feedback modes return the processed FX 1 signal through an independent stereo 2.9 ms delay. Each returned channel has its own level envelope. The signal passes through slots 1 to 6 again before the lane output.

`FX Routing Gain:0` changes feedback live in Mixed Feedback and Parallel Feedback. In Mixed and Parallel, the route keeps the stored gain and adds no offset. Rack bypass also keeps the stored gain.

The runtime effect rack processes Bitcrusher, Simple Distortion, five-band EQ, Chorus, Room Reverb, Big Reverb, Filter, Compressor, Utility Gain, Simple Delay, Model Delay, and Grain Delay. Each active slot uses stored settings and the native defaults for records that the preset omits.

Bitcrusher and Simple Distortion use the [Source Level curve](FIELD_VALUES.md#sources) for Level. Bitcrusher applies Drive, Crush, and Tone at the rate that Reduce sets. It holds each result until the next tick. Level scales the wet signal before the Dry / Wet mix.

Simple Distortion processes each stereo channel separately. Bass and Bite shape the low and middle frequencies before the clipper. Fuzz adds a bias that follows the signal envelope. Drive adds up to 80 dB of gain before soft clipping at eight times the sample rate. The output filters and Tone shape the clipped signal. Level scales the result of the equal-power Dry / Wet mix.

The EQ uses the documented frequency, Q, and gain mappings for its five bands. All three band types use a peak response, as in Equator2. Solstice keeps the stored band type.

The Filter effect runs continuously across notes. It applies Tone before or after the selected filter and then mixes the result with the dry input. The Comb filter adds a delayed signal to the input. Comb Mix controls its level and polarity. At zero, the comb passes the input unchanged. Comb Delay spans 0.2 to 20 ms, plus one sample for the return path.

Compressor measures the absolute value of the stereo average before In Gain. Attack and Release control how fast the detector follows this level down to the Threshold floor. Ratio sets the gain reduction for both channels. The wet signal includes In Gain, gain reduction, Out Gain, and soft clipping. Dry / Wet blends this signal with the original input. Each slot keeps its detector level across blocks. Reset restores the initial level.

Room Reverb maps Delay from 0 to 100 ms. Size controls the feedback time, and Damping controls the loss in each reflection cycle. Both reverbs use a linear Dry / Wet mix: `Y(m) = Y(0) + m × (Y(1) - Y(0))`. The constructor allocates the delay lines before audio starts.

Big Reverb has 16 pairs of early reflections and a separate late tail. Room Size sets the travel times for both paths. Pre Delay adds `0.1 + 119.9 × Pre Delay²` ms to the early reflections. Decay sets the early reflection levels and the feedback in both paths.

Each macro can change Big Reverb Dry / Wet at `Effect N:57`. The rack adds the macro offsets and the Slide offset to the stored mix. It limits the sum to 0 through 1. The largest nonnegative Slide value wins among sounding voices. The rack holds that value through the effect tail.

Per-note routes to shared effects keep the last active voice value through the tail. A new note can replace it. Live setters keep each effect history across control updates. Ring Modulator mixer routes apply per voice before the ring output joins the filters and buses.

The late path mixes the direct signal with four delay stages. Each stage has two modulated allpass filters and a fixed delay. Density sets the allpass gain. Damping Gain and Damping Frequency shape the high frequencies in the feedback between pairs of stages. Early Gain, Late Gain, and Stereo Width change the output mix without a change to the feedback.

Chorus sums three delay taps per channel. Depth sets the delay range and Speed sets the modulation rate. Stereo Width advances the right channel by up to 60 degrees. The phase advance follows the square of Stereo Width. Depth (`:13`) and Stereo Width (`:15`) also accept live routes. At zero Dry / Wet, Chorus passes both channels unchanged.

The wet path filters the input before it enters the delay. Each slot keeps its own delay and modulation state. A processor reset clears the delay and restarts the modulation.

Room Reverb compiles Delay, Size, Damping, and Dry / Wet from the active slot. The control-thread constructor prepares the stereo delay, comb, and allpass state. The audio callback processes the prepared state without allocation. Reset clears the reverb tail.

With [Utility Gain](../design/phase-323-utility-gain.md), you can balance a stereo signal in either lane. Gain at zero mutes the slot output. Its midpoint gives 0 dB before Pan. Width preserves the mid signal and scales the side signal by twice the stored value. Zero gives mono, half preserves the original width, and one doubles the side signal.

Pan changes the level of each channel after Width. Negative values favor the left channel. Positive values favor the right channel. At center, each channel has a gain of about `0.9920253`. At either end, the selected channel has a gain of `√2` and the opposite channel falls to the noise floor. An enabled slot at its defaults thus differs from bypass.

Output Config keeps both channels (0), copies the left channel to both outputs (1), copies the right channel (2), or swaps them (3). Phase Shift L and R then invert the polarity of their respective outputs. For example, with Output Config 1 and Phase Shift R on, the outputs have equal levels and opposite signs. Reset restores the selected settings without a tail.

Simple Delay adds the wet signal to the unchanged dry signal. For Equator2 presets, the reference host returns the right time, feedback, and wet values for both channels. Solstice uses those values with Link on or off. For Equator 1 presets, Link off plays the stored settings for each channel. Link on uses the right settings for both channels. A missing Link value in an Equator 1 preset means Link off. Delay tails continue across blocks. Reset discards the tails without reallocating the delay lines.

The rack caps one Simple Delay ring at 12,288,003 frames. It caps the total ring storage at the same frame count. This range covers 16 beats at 30 BPM and 384 kHz. The compiler and processor preflight the complete rack before delay allocation. The compiler uses the playback sample rate. A rate-independent check uses 384 kHz.
If a live sample-rate change exceeds the cap, Solstice disables only the delay slots that exceed it. The other effects keep playing at the new rate. The top bar names the limit, and its help names the disabled effect. The original preset stays intact, and a lower rate restores those slots.

Model Delay uses the stored Link rule for its times. All three models start with a short delay and move to the selected time. The minimum target is 5 ms. Each model filters the return from earlier blocks. The filters continue to ring after the tap reaches the current block.

Models 0 and 1 keep their fixed return filters when a route updates delay controls. Model 0 does not use Tone.

In Model 1, Tone sets how often the delay samples the input and feedback. Lower Tone values hold each sample longer. The processor blends each held sample with a ramp from the preceding sample. A higher Slew value makes the tap move more slowly toward the selected time. As a result, the first echo arrives earlier after a reset.

Model 2 simulates a tape delay. Slew controls how fast the tape head moves. It approaches a shorter time more slowly than a longer time. Tone sets the low-pass frequency of the return. Solstice uses a fixed 1.25 ms tape offset so that each reset gives the same sound.

Delay tails continue across blocks. Reset discards the tails without allocation or a large buffer clear.

Grain Delay plays pairs of short samples in reverse from the stereo delay line. Time sets the history length from 100 ms to 2 seconds. Rate sets the start frequency from zero to 50 pairs per second. At zero Rate, the effect starts no pairs. With BPM Sync, Time and Rate use note divisions instead.

Density sets the duration from 0.1 to 4 intervals between pairs. Below one pair per second, the duration calculation uses a one-second interval. A grain fits inside the selected history. Tilt moves the peak of its triangular envelope from the start to the end. Longer overlapping grains use less gain.

Pitch shifts playback by up to one octave in either direction. Spread varies the start position, Detune varies the speed, and Width varies the pan of each grain. Reset restarts the same sequence of random values. Feedback returns the grain mix to the input before a 50 Hz high-pass filter and soft clip. Dry and Wet set separate output gains.

Mixed adds the processed FX 1 signal to the FX 2 input before slots 7 to 12. Its output contains the second lane and Dry. A Utility Gain mute in the second lane also cuts the FX 1 path in Mixed. Parallel keeps the lane inputs separate and mixes both outputs with Dry. The two feedback configurations return processed FX 1 through a stereo delay.

### Native Phaser, Model Distortion, and Flanger

The desktop application and Solstice VST3 must play presets with these three effects in either lane. For example, a Phaser before distortion changes which frequencies drive the distortion. A Phaser after distortion also changes the new harmonics. When the user moves or swaps the two effects, Solstice must preserve that difference.

**Phaser (type 14)** moves dips in the spectrum through a series of phase shifts. `Pitch` sets the center of the sweep. At `Depth` 0.5, the dips stay at fixed frequencies. The farther `Depth` moves from 0.5, the wider the sweep. The two halves of the control sweep in opposite directions.

`Stages` values 0 through 3 select 4, 6, 8, and 12 phase shifts. `Resonance` sets the strength of the feedback and `Feedback` selects the `INVERT` state. `Phase Offset` shifts the right sweep by up to one cycle. A half cycle puts the sweeps in opposite directions. A full cycle aligns them again.

The [Phaser comparison](../design/phase-286-effects.md#phaser-acceptance) covers 27 cases through both the isolated rack and the full native signal path. Each of the nine settings must change the sound in the same direction as Equator2. Peak and side RMS errors must each stay within 0.5 dB. For the 26 isolated wet cases, the stereo RMS error limit is the larger of `1/32768` and 3.16% of the reference RMS. At zero mix, the slot must preserve both input channels sample for sample.

The full path can report a close pass for at most two measured native-source
differences. An allowed `onsetFrame` difference is at most 2,048 frames, a
`sideToMidDb` difference is at most 3 dB, and a `softLevelDb` difference is at
most 1.5 dB. The control result still requires the same movement direction as
the reference. All 27 close rows, exact native repeats, finite audio, and all
nine control directions are required.

With `Sync` off, `Rate` sets the speed independently of the host tempo. With `Sync` on, `Rate` selects a beat interval. The sweep follows tempo changes without a restart. The plug-in uses the [selected clock](SOLSTICE_VST3.md#play-midi-and-mpe).

**Model Distortion (type 12)** uses `Kind` 0 through 24 to select a response. `Input Gain` changes how hard the sound drives that response. `Drive` changes its shape, quantization, or sample rate. After distortion, `Low Cut` sets the low-pass cutoff and `High Cut` sets the high-pass cutoff. `Output Gain` changes the wet level alone.

At zero `Dry / Wet`, Model Distortion returns the original stereo samples without filtering or delay. This gives the player the same sound as a powered-off slot. At a positive mix, the dry and wet signals share one oversampling path. A half mix gives each signal equal weight. At full mix, the player hears the wet signal alone. A reset restores the prepared state, so the tube response starts without a transient from a cold filter.

**Flanger (type 13)** combines a fixed delay and a moving delay. `Position` sets the lower target from 0 to 10 ms. `Depth` adds up to 10 ms of travel. Both paths include a two-frame delay. The moving delay approaches its target gradually, even at zero Depth. `Rate` sets a free sweep from 0.1 to 5 Hz, independent of tempo.

`Phase` offsets the right sweep by up to one cycle. `Stereo Width` blends the moving returns between channels. At zero width, both channels receive their average. At full width, each channel receives its own moving return. The fixed returns stay separate.

`Feedback` sends the moving return back into the same channel before the width blend. `Mode` selects `INVERT`, which reverses the moving return in both the feedback and the output. The fixed return keeps its polarity. At full `Dry / Wet`, the output averages the fixed return and the width-adjusted moving return.

Each effect uses its own `Dry / Wet` setting. At zero, both channels pass through unchanged. At intermediate values and full wet, the balance and level must match Equator2 for that effect. In format 2.0.11, `Phaser Mix` stays [opaque](FIELD_VALUES.md#vst3-readback-of-effect-settings). It never replaces `Phaser Dry / Wet`.

Each slot keeps its history across audio blocks and note boundaries. A note release lets the effect tail continue. A processor reset removes the tail and restores the initial sweep phase and filter state. A failed load leaves the previous sound active. Open and Save without edits preserve every source byte, even for an unsupported setting.

#### Acceptance for the three effects

Each family must give these results:

1. In each of the 12 slots, each effect processes its own settings in slot order. Power off and rack bypass preserve the input. Mixed and Parallel keep the Dry path separate.
2. After reset, the same input produces the same samples as a fresh rack. Two copies of an effect keep independent histories.
3. Each family passes its [exact Equator2 case set](../design/phase-286-effects.md#prove-the-sound-of-each-family). Each sound control has an audible reference change. Phaser and Flanger use the documented close limits. A strict result stays as scalar evidence and does not decide the family outcome. A successful load alone gives no sound result.
4. The installed preset audit covers **Big Trance Stack**, **Hybrid Bass**, and **Sychronized**. A compatible file must compile, resolve its required assets, render native audio, and retain its original bytes. A later failure in the same file remains a failure.

For Model Distortion, the [44-case comparison](../design/phase-286-effects.md#model-distortion-proof) separates 43 wet cases from one transparency control. Both the isolated rack and the complete engine must pass three fresh renders per case. Zero mix must match the native empty rack sample for sample, even though Equator2 filters its dry signal.

### Native Noise Gate

The desktop application and Solstice VST3 must play Noise Gate (type 15) in either effect lane. A player can suppress quiet noise between notes without a change to the stereo position of a note.

`Low Pass` and `High Pass` select which frequencies trigger the gate. They filter the detector input, so an open gate still passes the full sound. The louder filtered channel controls one gain for both channels. Opposite channel polarities cannot cancel the trigger.

`Threshold` sets the level that starts an attack. `Hysteresis` sets the lower level that can keep the gate open. At zero, the two levels differ by 12 dB. At one, they coincide. `Attack` controls the rise in gain. After the last trigger or sustained opening, `Hold` keeps the gate open before `Release` reduces the gain.

`Dry / Wet` blends the original slot input with the gated signal. Zero passes the input unchanged. At one, a closed gate suppresses the entire slot input. The rack Dry path stays separate from this blend.

#### Noise Gate acceptance

1. All 12 positions honor slot order, power, rack bypass, and the [lane rules](#process-voices-and-effects). A move or swap carries the settings and power to the new slot.
2. Two gates keep independent histories. Notes, note releases, and block splits do not restart a gate. Reset gives the same output as a fresh rack.
3. A failed load preserves the previous sound. Open and Save without edits preserve the original bytes, including inactive settings.
4. All 25 [frozen comparisons](../design/phase-320-noise-gate.md#prove-the-sound) meet the close limits. Each of the eight settings has a separate audible result. The report keeps strict results distinct from close results.

### Show source playback

Each source display shows a static shape for the current asset while no note plays. During playback, the row of each powered-on source and the expanded source show a live trace of that source only, at a bounded UI rate. The trace is the output of the source before the filters for the most recent voice that the source renders. Thus a sine in Source 1 and a saw in Source 2 show a sine and a saw. A source that renders no voice shows its static shape. The display uses audio feedback snapshots. It does not read the preset or the audio buffer on the message-thread paint path.

The Solstice audio callback writes fixed-size, allocation-free snapshots with the source traces and the destination values of the selected voice. The UI timer copies the latest snapshots and updates only the source displays and the modulation markers. The VST3 path shows the static route span and no live destination marker because that plugin does not expose the internal value. A powered-off source stays dim and shows no moving trace.

## Rules

The audio callback must not parse a preset, open a file, allocate memory, or read a VST3 state blob. The compiler and asset loader run before processing. The native adapter splits each host block into 512-frame chunks and keeps every MIDI event at its original sample offset.

The application preserves the last compiled sound until the next compile completes. A failed compile, rejected VST3 state, missing asset, or engine switch must not tear down the active audio output.

The independent engine must not read an external ROLI implementation library. It uses original Solstice DSP and the documented local asset formats.

The repository must not contain ROLI binaries, factory presets, samples, wavetables, or other extracted assets. Render proof files contain scalar metrics and generated reference plots, not proprietary audio.

Each local differential run exports an aligned 32-bit float WAV pair for each completed render of a case or anchor. Each pair has one file from the actual reference and one Solstice file. Both files use the same trim, latency compensation, sample rate, channel order, and MIDI timeline. The harness exports a completed pair before a later repeat or readback check can block the case.

The source matrix writes one bounded diagnostic checkpoint after each completed case and anchor. It keeps scalar judgement inputs, provenance, route and anchor identity, source fingerprint, and completed WAV paths. After a source-only watchdog timeout, a fresh C++ worker reloads the exact same run. The tool starts another worker after each timeout until three workers in a row complete no new case. The stage limit does not change. `--resume <run ID>` continues a run folder that stopped for another reason. It rejects malformed, missing, wrong-fingerprint, wrong-runner, wrong-reference, wrong-shard, wrong-anchor, foreign, or canonical input. It verifies each WAV payload and renders only missing positions. The original batch judge then produces every outcome, control proof, metric, and load-history result once. Python does not synthesize evidence or judgement. The checkpoints do not pass a gate. The completed matrix must contain all 150 cases and all 16 anchors.

The index records run numbers 1 through N and the pair count for each row. Each full-render hash stays separate from each trimmed WAV payload hash. The report tool checks those hashes and counts. Each run builds the runner and records the source revision, manifest hash, runner hash, and dirty state. The [foundation sweep](#foundation-sweep) checks the fixed cases and anchors.

Each run also writes an HTML report with one row for each case and anchor. Each row shows the A/B audio controls, waveform and spectrum graphs, case outcome, and first failed metric. The graphs come from the float WAV files. The audio controls play a 320 kbps MP3 copy of each validated WAV file because a web page loads MP3 files quickly. ffmpeg makes the MP3 copies.

The run writes a public-safe bundle for explicitly allowlisted generated noise rows with empty asset metadata and valid campaign provenance and row identities. Missing or invalid provenance, reference identities, or runner identities stop public output. The tool keeps the local report and every aligned WAV pair. If proof validation fails, the local player uses the WAV files.

The bundle has the MP3 and analysis files of included rows and no WAV files. Its page gives the number of rows that it leaves out and the reasons. The local path is `<run folder>\report.html`, and the public path is `<run folder>\public\index.html`. Each run writes a new folder outside Git. A run never overwrites an earlier folder. The files and bundle stay local and are not published.

## Acceptance

1. The user can select `Solstice` or `ROLI Studio Player VST3` in the audio settings. The top bar names the active engine.
2. The Solstice engine plays one complete MPE Wavetable preset, one Sampler preset, one Noise preset, and one Granular preset with local assets.
3. One preset that uses all six source slots, routing, filters, modulation, MPE, and effects produces stable output without allocation on the audio callback.
4. Each proven scalar field and structural edit gives the expected state and a measured audio response in the relevant preset context.
5. The differential campaign compares Equator2 and Solstice with fixed presets, assets, MIDI, and audio. It covers every implemented source, filter, route, effect, modulation source, MPE route, and global control. Each case writes scalar evidence and the first failed stage or metric. A failed or blocked case does not stop the batch.
6. The comparison records repeat-run noise. Independent noise renders use one value per render for a standard-error calculation. Repeated fingerprints use deterministic window distributions and observed ranges as descriptive values. Spectral, envelope, timing, and modulation metrics use a tolerance larger than the measured noise. Phase differences use these features instead of sample difference.
7. A missing asset or unsupported effect leaves the previous sound active and gives one visible error.
8. The independent engine renders the same preset with the same MIDI twice and returns the same samples on the same sample rate and block size.
9. The Solstice engine does not require ROLI Studio Player to be installed.
10. The VST3 engine keeps all current state readback and real-host acceptance behavior.
11. Each real-host differential campaign run creates an HTML report with one row for each case and anchor. Each row shows the outcome, the first failed metric or the exact blocker, and the A and B audio links of each completed render. A case without aligned renders shows `No audio`. The report has synchronized A/B audio controls, waveform plots, metric plots, case metadata, and links to the scalar evidence. A validated proof uses MP3 controls. A failed proof uses WAV controls.
12. The exported WAV files stay on the local computer and outside Git. Each run writes a new folder and does not overwrite an earlier run. The local report opens from disk and links to the WAV files. The public-safe bundle has 320 kbps MP3 copies and analysis files only for an explicit generated-source allowlist with empty asset metadata. It requires valid campaign provenance and reference and runner identities for every included row. Missing or invalid proof data creates no MP3 copies or public folder. The local report and all aligned WAV files remain. The bundle has no WAV files and only relative links in its folder. Its page gives the number of rows that it leaves out and the reasons. The WAV files, the MP3 files, and the bundle stay in the local run folder and are not published.

### Foundation sweep

The [foundation sweep](../design/phase-7-foundation.md) compares the same 42 sounds after a change to the engine. Six Wavetable anchors measure the effect of load order. One clean run must produce 48 rows and 136 aligned stereo pairs. The report must match each [reference case](../../test-data/equator2-2.0.11/evidence/equator2-differential-symmetric-42.json) by identity, input and outcome. The 42 cases must give 28 audible passes, 13 metric-only passes, one silence pass, zero mismatches and zero blocks.

The live `MASTER` control changes output without a preset edit. The master case must read back `Volume` at 0.5 from patched Studio Player 1.4.1 on each repeat. The other cases and all anchors use Equator2 2.5.2. Their sound cannot prove a change in Studio Player. Thus the master case requires a metric-only pass. `Preset Level` remains a separate preset edit.

The report distinguishes a close sound from exact samples. A close sound meets the fixed metric limits. Exact output requires equal samples in both channels at every frame. Solstice must repeat exactly.

An isolated effect comparison must use the same input samples on both sides. A zero `Dry / Wet` control checks the dry path. The wet transfer needs a separate comparison. Neither an isolated comparison nor a filtered run replaces the full sweep.

### Modulation rejection evidence

The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) records `LFO 1:0` to `Source 1:1` as an Equator2 route to coarse pitch. The native compiler supports this pair for a [specific Granular configuration](MODULATION_CONNECTIONS.md#native-coverage). It rejects the current pair on Noise.

The desktop regression adds the route after a supported Glide route in a generated Noise preset. It expects `Modulation route 2 (LFO 1:0 to Source 1:1) is unsupported.` The plug-in regression adds the same LFO route to its Noise preset. It expects the route 1 message and confirms that the plug-in retains the requested and accepted bytes. The rendered output shows that a held note continues to play.

Run the diagnostic tests after the x64 Release build:

```powershell
ctest --preset x64-release -R '^solstice_tests_(synth|host|plugin)$'
```

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Full synthesis and feedback](../design/full-synthesis.md) | Complete source editing, Expression curves, source feedback, and the independent Solstice engine. |
| Native effect compatibility | [#287](https://github.com/sabbour/solstice/issues/287), [#288](https://github.com/sabbour/solstice/issues/288), [#289](https://github.com/sabbour/solstice/issues/289) | [Three native effects](../design/phase-286-effects.md) | Phaser, Model Distortion, and Flanger in both lanes. |
| Noise Gate | [#320](https://github.com/sabbour/solstice/issues/320) | [Noise Gate](../design/phase-320-noise-gate.md) | Stereo gating in both lanes. |
| Sampler and Granular | [#232](https://github.com/sabbour/solstice/issues/232) | [Full synthesis and feedback](../design/full-synthesis.md) | Asset discovery and all source transition and edit paths. |
| MPE curves | [#231](https://github.com/sabbour/solstice/issues/231) | [Full synthesis and feedback](../design/full-synthesis.md) | Editable MPE Expression curves and VST3 proof. |
| Route compatibility | [#294](https://github.com/sabbour/solstice/issues/294), [#295](https://github.com/sabbour/solstice/issues/295), [#296](https://github.com/sabbour/solstice/issues/296) | [Route and Expression compatibility](../design/route-curve-compatibility.md) | Empty endpoints, bends, and vertical steps. |
| Real-host render contexts | [#219](https://github.com/sabbour/solstice/issues/219) | [Full synthesis and feedback](../design/full-synthesis.md) | Stable render contexts for every editable control. |

## Related documents

- [Preset editing](PRESET_EDITING.md): File ownership, lossless edits, and undo behavior.
- [Preset format](PRESET_FORMAT.md): Format grammar, field proof, state conversion, and asset references.
- [VST3 auditioning](VST3_HOST.md): Compatibility engine and state readback.
- [Editor interface](EDITOR_UI.md): Source, modulation, graph, animation, and disabled-state behavior.
- [Architecture](../ARCHITECTURE.md): Module direction, threading, and ownership.
