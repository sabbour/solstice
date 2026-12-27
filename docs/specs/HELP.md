# Tooltips and context help

Solstice explains each control where you use it. A tooltip tells you what a control changes and what its current value means. The Info panel at the bottom left of the editor gives you more detail, as it does in Equator2. You can learn how controls work together without leaving the sound you are shaping.

## Background

The Solstice editor matches Equator2's screens, sections, control order, labels, value text, units, and interactions. It uses the [Solstice design system](../../DESIGN.md) for its appearance. The [editor interface spec](EDITOR_UI.md) owns the exact layout and labels. The [field values](FIELD_VALUES.md) give the value formats, units, ranges, and choice labels. Help adds the explanation you need when the control label alone does not tell you what you will hear.

## Behavior

### Get a quick answer

Rest the pointer on a control for 700 ms to show its tooltip. When you reach the control with the keyboard, the tooltip shows after the same delay. The delay keeps bubbles out of the way as you move across a row of controls.

For a sound control, the tooltip gives its effect on the sound, its current value, and its range in display units. It uses the same value text as the editor, including the documented precision and suffix. If the format omits a known unit, the explanation names the unit separately. The tooltip explains what you get at each end of the range.

A switch explains both states. A selector gives the current choice and the available choices. For a long list of choices, the tooltip gives the count and the Info panel gives the full list. For an action such as **Open**, the tooltip explains what happens when you use it.

For example, at a cutoff of `1.0 kHz`, the tooltip shows a range of `20 Hz` to `15.0 kHz`. For a low-pass filter, the low end cuts more high frequencies and the high end lets more of them through. For a high-pass filter, a higher cutoff cuts more low frequencies. The text follows the selected filter type.

ROLI Studio Player plays some values in a smaller range than Equator2. For such a control, the tooltip gives the Studio Player limit on its own line, and the Info panel gives the same line. For example, the `Unison` tooltip says `ROLI Studio Player plays a maximum of 5 unison voices.` The saved preset keeps the value that you set, and Equator2 plays it in full. [Field values](FIELD_VALUES.md#display-and-write-permission) names the fields that have a limit.

Solstice places one tooltip beside its control. The tooltip scales with the editor, as menus do. It stays inside the editor and never covers its own control, the control with keyboard focus, or the Info panel. The editor rows are dense, so the tooltip can cover a nearby control. The tooltip does not take a click, and a click on the covered control reaches it. If no position fits, Solstice leaves the tooltip hidden. The Info panel still shows the topic.

The tooltip hides when you press the pointer button, leave the target, lose focus on a keyboard target, or press Escape. During a drag it stays hidden, even when the pointer crosses another control. On release or cancel, a new delay starts for the current target.

### Learn how the control fits

When you point at a control, the Info panel at the bottom left of the editor shows its help at once. When the pointer leaves the control, the Info panel shows `VOICE MODE` and `PRESET SLIDE MODE` again, as in Equator2. When you reach a control with Tab, Shift+Tab, or the arrow keys, the Info panel shows its help too. After a click, the Info panel follows the pointer, not the clicked control. If the pointer leaves a control, the Info panel shows the help of the control that you reached with the keyboard, or the mode values if there is none. While you drag, the Info panel keeps the topic for the control you started on.

The Info panel stays in its Equator2 place and size, so help never moves or covers a panel. Help is always on. There is no Help toggle and no setting to remember.

Press F1 to read the full topic. F1 moves keyboard focus into the Info panel and holds the current topic there. With no control under the pointer or in keyboard focus, F1 shows the help of the current page or dialog. Use the arrow keys, Page Up, and Page Down to scroll a long topic. Press F1 or Escape to go back to the control you came from. While the pointer is on the Info panel, the topic stays in place and the mouse wheel scrolls it. The text stays inside the panel padding. When a topic is taller than the panel, a thin scroll bar shows at the right edge.

A Solstice dialog in the editor keeps the Info panel visible above its dim background, so the help of a dialog control stays readable. Tab and Shift+Tab stay inside the dialog. F1 moves into the Info panel and back. In the preset browser, the mode box under `PRESET INFO` takes the role of the Info panel. **SAVE AS** uses the Info panel. `INSTALL` and onboarding show help in a Help strip at the bottom of the page. With no control under the pointer or in keyboard focus, the strip explains the page.
Control help explains what you change, which related controls matter, and a practical way to hear the change. For example, cutoff help explains how the filter type changes the effect of the same cutoff value. It suggests holding a note and moving the cutoff control with the filter on. Page help explains the active page or dialog and the main tasks there. For example, Routing help shows how to send a source to a filter, an effect bus, or the dry path.

### Understand why an action is unavailable

Help identifies the reason a control is read-only or disabled and gives the next action when one exists. These states need different explanations because making a copy does not solve every problem:

| State | What help tells you |
| --- | --- |
| Factory preset in preset format 2.0.11 | The preset is editable. **Save** replaces the factory file. Use **Save As** to keep the original and save a copy in My presets. |
| Preset in a format before 2.0.6 or after 2.0.11 | The preset is play-only. Open a preset in format 2.0.6 to 2.0.11 to edit. |
| Field that Solstice does not edit yet | Solstice keeps the stored setting. You can still edit the supported fields in an editable preset. |
| Disabled control | The text names the condition that blocks it. For example, wait for the audio engine to be ready to use a live macro during loading. |
| Invalid entry | The text explains the error and what value the control accepts, when that range or choice is known. |

If a preset has a format that Solstice cannot edit, help gives the play-only reason and does not offer **Save As**. If a field stays read-only in an editable copy, help gives the field reason too. The help text remains available even when the control cannot accept an edit.

### See what PRISM changed

When a [PRISM](PRISM.md#play-and-refine-the-candidate) candidate is open in the editor, each control that PRISM changed shows a small diamond before its label. Its tooltip and the Help strip start with "PRISM." and give the old value, the new value, the reason, and the strength of the evidence. This is the same text as the line in the PRISM **CHANGES** list. When you set a control of the open candidate, a pin replaces the diamond, and the help reads "You set this. PRISM keeps it." The PRISM line uses the information color, because it explains a change and does not block an edit.

### Play live controls

The macro knobs and X/Y pad show their live values. Their help explains that these controls change the sound you hear through the modulation connections in the preset. Moving them leaves the saved preset and the unsaved marker unchanged.

The Keytracking piano explains each MPE gesture and how to produce it on screen. The gestures differ in when you use them and what they send:

| Gesture | On-screen action and effect |
| --- | --- |
| Strike | Press a key to start a note. Initial touch pressure sets the strike strength on a touch device. A mouse uses a fixed strength. |
| Press | Increase pressure while you hold the key. With a mouse, pressure increases while you hold it. |
| Glide | Move left or right while you hold the key to bend the pitch of that note. |
| Slide | Move up or down along the key to change Slide for that note. |
| Lift | Release the key to end the note. The pointer speed just before release sets the lift strength. |

The piano Help topic also explains the **Space** keyboard action and its fixed values in plain language. It tells you that the preset determines which sound changes the gestures produce. The [MPE piano spec](MPE_PIANO.md) owns the gestures and their messages. The Seaboard Block help also tells you how to turn off the Windows three- and four-finger touch gestures, so that Windows does not take a chord. The `Touch Settings` menu item opens that Windows Settings page. The [MPE piano spec](MPE_PIANO.md#play-the-seaboard-block) owns this behavior.

### Find your way through a workflow

Onboarding help explains each step from the first checks to **Continue to Synth Editor**. If Continue is disabled, help names what remains, such as a missing preset folder. The engine badge explains whether the audition engine is loading, ready, or in error. In the error state, it gives the current error and points to **Select VST3**. These answers tell you whether you can hear the preset while you work.

Preset library help explains **Equator2 Factory** and **My presets**, search, and keyboard audition. It tells you that Enter keeps your choice and Escape returns to the preset you had when you opened the library. **Save As** help explains where the copy goes and when Solstice asks before it replaces a file. The unsaved marker explains that the current preset has changes that **Save** has not written.

### Read help with the keyboard or a screen reader

Help is available through the keyboard without a pointer. Screen readers read each control's explanation and state, including the reason for an unavailable action. They skip the visual tooltip so they do not repeat the control description.

The Info panel and the Help strip are a named `Help` region. F1 moves keyboard focus into it and back. A screen reader announces its topic once when you press F1. Changes to the topic while you move between controls do not trigger another announcement. Labels and state text carry the meaning, so color is never the only cue.

## Rules

Help uses the exact Equator2 labels and terms from the [editor interface spec](EDITOR_UI.md) and [Field values](FIELD_VALUES.md). This applies to topic titles, related controls, and choice labels. Help uses the visible Solstice label for actions specific to Solstice. This lets you find a control by the same name in the editor and in its help.

Parameter help takes numeric facts and choice labels from the same schema that supplies the editor. That schema uses the facts documented in [Field values](FIELD_VALUES.md). One description file holds the short explanations for each control family and field. It does not define a second set of labels or numeric facts.

For an [open fact](FIELD_VALUES.md#open-facts), help shows the parts that are known. If the schema supplies a stored value but no display conversion, help labels it as a stored value. It omits unconfirmed units, display ranges, and endpoint meanings. Help uses the preset format 2.0.11 range and display formula for format 2.0.11 presets.

Reading help does not edit a preset, start an audio reload, or run the action it describes.

## Layout contract

The [editor layout contract](EDITOR_UI.md#layout-contract) has the `Control help` row of the editor Info panel. These rows add the other places that show help. In the `Control help` state, a control is under the pointer or in keyboard focus. The help text is one read-only control in each place. The tooltip is not a control and has no row.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Preset browser | Control help | Info | Right | — | Control help | Read-only text |
| INSTALL + Onboarding | All | Help strip | Bottom | — | Help | Read-only text |

## Acceptance

These results cover the same help from a pointer, the keyboard, and a screen reader:

1. Open every page and app dialog, including the advanced controls. Each visible control has meaningful help. With no control targeted, press F1. The Info panel or Help strip names the current page or dialog and explains its main tasks.
2. Where the tooltip has room, hover over the cutoff control, then reach it with Tab. In both cases the tooltip appears after 700 ms. It shows the editor value and unit, the range, and the effect at each end. Change from low-pass to high-pass. The explanation changes to match.
3. Start a drag while a tooltip is visible. The tooltip hides, the Info panel keeps the same topic, and the gesture completes normally. The tooltip stays hidden until a new delay ends.
4. Use F1 at 100% and 75% scale. With a dialog open, Tab and Shift+Tab reach only the dialog controls. F1 moves into the Info panel and back without reaching the page behind the dialog. Close the dialog. Focus returns to the control that opened it.
5. Compare a preset format 2.0.11 factory preset with a factory preset in another format. Then compare a read-only field with a disabled live macro. Each gives its own reason and the actions that apply.
6. Compare a known value and an advanced value with an unknown display conversion. The first matches the editor. The second shows a labeled stored value without a display unit or range.
7. Read help for the five piano gestures, the library, **Save As**, the unsaved marker, the VST3 badge, and onboarding. A screen reader conveys the same meanings. Showing the help leaves the preset, its unsaved state, and the audition unchanged.
8. Compare a topic title and a related control name with the captured Equator2 labels. Then compare a choice label with Field values. Each label matches exactly. Compare a frequency value and a value without a suffix. Each value uses the documented format.
9. Target a control in a dense row at 75% scale. The tooltip stays inside the editor and covers neither its control nor the Info panel. Click a control under the tooltip. The click reaches that control.
10. Point at Source 1 `Level`. The Info panel shows its help. Move the pointer to an empty area. The Info panel shows `VOICE MODE` and `PRESET SLIDE MODE`. Click a knob, then move the pointer away. The Info panel shows the mode values again.
11. With a screen reader, focus a control and wait for the tooltip. The control description is read without a second announcement from the tooltip or the Info panel. Press F1. The screen reader reads the topic once.

## Delivery

Issue #63 ships with the [Equator2 layout replica](../design/equator2-replica.md) (#66) in milestone 0.1.0. Help uses the Info panel and canvas that #66 builds. The [help design](../design/help-and-tooltips.md#build-order) gives the order of the slices of the two issues.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Context help | [#63](https://github.com/sabbour/solstice/issues/63) | [Help and tooltips](../design/help-and-tooltips.md) | Tooltips, control and page help, and accessible explanations of current states |

## Related documents

[Editor interface](EDITOR_UI.md) describes the controls and workspaces. [Preset editing](PRESET_EDITING.md) and the [preset library](PRESET_LIBRARY.md) define what you can edit and save. [Onboarding](ONBOARDING.md) and [VST3 auditioning](VST3_HOST.md) own their status and recovery actions.
