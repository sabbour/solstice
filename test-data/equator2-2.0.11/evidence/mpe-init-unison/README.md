# Wavetable Unison

This batch proves `Source 1 Wavetable Unison` and `Source 2 Wavetable Unison` in Equator2. ROLI Studio Player divides a loaded Unison value by 2.25, so the Studio Player VST3 proof fails for this field. Equator2 is the owner of the value, so the proof comes from Equator2. Issue [#120](https://github.com/sabbour/solstice/issues/120) explains the decision.

The Unison knob stores `0.0` to `1.0`. Equator2 shows `round(9 × v + 1)` voices, from 1 to 10. At the knob maximum, Equator2 stores `1.0` for Source 1 and for Source 2.

Equator2 keeps each Unison value that it loads. Two input presets set both Unison fields to `1.0` and to `0.5`. Equator2 loaded each input and saved it again with no change. In each save, only the root `uuid` changes. For the minimum, the `mpe-init` batch gives two saves of `init MPE`, which stores `0.0`. These two saves also differ only in the root `uuid`.

| File | What it shows |
| --- | --- |
| `02-source-1-unison-max` | Source 1 Unison at the knob maximum stores `1.0`. |
| `03-source-2-unison-max` | Source 2 Unison at the knob maximum stores `1.0`. The export also stores `Source 2 Enabled` as `1.0`, because the operator turned on Source 2 first. |
| `10-unison-max-input` | Input with both Unison fields at `1.0`. |
| `11-unison-max-saveback` | Equator2 save of `10-unison-max-input`. |
| `12-unison-interior-input` | Input with both Unison fields at `0.5`. |
| `13-unison-interior-saveback` | Equator2 save of `12-unison-interior-input`. |

## How the batch was made

The operator used Equator2 2.5.1 on Windows through UI automation. Equator2 shows no value text for a knob. The operator set the Unison knob through its accessibility slider value. The slider value is equal to the raw token.

The Source 1 export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The Source 2 export starts from a copy of the same file. The Source 2 slider is available only while Source 2 is on.

The inputs come from `mpe-init/00-baseline.equatorpreset`. Each input changes only the two Unison value tokens and the root `uuid`. The operator copied the inputs to the My presets folder, loaded each one in Equator2, and used Save As with no change. Then the operator moved the exports out of the My presets folder and removed the inputs from it.

`confirmed.json` gives one record for each Unison field. `changes` gives the spans of the knob export against `mpe-init/00-baseline`. `saveBack` gives one entry for each value. Each entry names the file that Equator2 loaded, the reference file, the export, and the written value. `bytesOutsideSpansMatch` is true when all bytes outside the changed spans are the same.

The files come from the user preset `init MPE`. They contain no samples, wavetables, or factory presets.
