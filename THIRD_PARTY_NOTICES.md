# Third-party notices

## JUCE 8.0.10

Solstice uses JUCE 8.0.10 under the GNU Affero General Public License version 3. JUCE is also available under a commercial license.
The release ZIP and installer contain the full AGPLv3 text and the JUCE license notice in the `licenses` folder.

## VST3 SDK

JUCE 8.0.10 bundles the VST3 SDK under `modules/juce_audio_processors/format_types/VST3_SDK`.
Solstice uses the GPLv3 option for the VST3 SDK.
The release ZIP and installer contain the VST3 SDK license notice and the full GPLv3 text in the `licenses` folder.

## JUCE image and text libraries

The Solstice application and VST3 include JUCE's bundled jpeglib, libpng, zlib, HarfBuzz, and SheenBidi code.
The release ZIP and installer contain each library's license text in the `licenses` folder.

This software is based in part on the work of the Independent JPEG Group.

## doctest 2.4.11

Solstice uses doctest 2.4.11 for tests. Doctest uses the MIT License.
The Stable source archive contains the pinned doctest source and its license. Dev lists the exact doctest revision in its release notes and installed notices.

## ONNX Runtime 1.32.0

Solstice includes the Windows x64 ONNX Runtime 1.32.0 binary for CPU inference.
Microsoft provides ONNX Runtime under the MIT License.
The release contains the full license and the official third-party notices in the `licenses` folder.

## Visual C++ runtime

The ONNX Runtime binary uses the Microsoft Visual C++ runtime.
Solstice includes the redistributable Windows x64 runtime files for that binary.
The Microsoft Visual Studio 2022 redistribution terms apply to those files.

## HTDemucs 6s

PRISM downloads the pinned `htdemucs_6s_fp16weights.onnx` model on first separation.
The model uses the MIT License. The release and installer contain the full model license in the `licenses` folder.
The model stays in the local Solstice cache. Solstice does not upload audio or stems.

## DeFormer

When you first select DeFormer as the PRISM separator, PRISM downloads the pinned DeFormer-S checkpoint and DeFormer source files from Meta, a private Python 3.12 runtime from python.org, and PyTorch with its dependencies.
`prism/deformer-runtime.json` lists each file with its source, version, license, and hash.
Meta provides DeFormer and its weights under the [Creative Commons Attribution-NonCommercial 4.0 license](https://huggingface.co/facebook/DeFormer/blob/5e8783ca563f997dc697bc10c0241a1e42d63ee7/LICENSE). Use them only for noncommercial work.
Python uses the PSF License. PyTorch, NumPy, and the other packages use permissive licenses that the manifest names.
Solstice does not include these files in the release or the installer. They stay in the local Solstice cache. Solstice does not upload audio or stems.
`prism/deformer_worker.py` is Solstice code under the MIT License.

## MuScriptor

Before the first analysis, accept the terms for the selected model: [Large](https://huggingface.co/MuScriptor/muscriptor-large), [Medium](https://huggingface.co/MuScriptor/muscriptor-medium), or [Small](https://huggingface.co/MuScriptor/muscriptor-small).
PRISM downloads the official checkpoint, [inference code](https://github.com/muscriptor/muscriptor/tree/7f213afecf23bd6a1b8672aa223690ee9807cefb), Python 3.12, PyTorch CPU, and their dependencies.
The files stay in the Solstice cache. `prism/muscriptor_worker.py` is Solstice code under the MIT License.

## Red Hat Display

The files under `assets/fonts/RedHatDisplay` use the SIL Open Font License version 1.1.
Copyright 2021 The Red Hat Project Authors.
The release ZIP and installer contain the full OFL text in the `licenses` folder.

## Binary releases

The Solstice application and VST3 include JUCE under the AGPLv3.
A person who redistributes these binaries must meet the AGPLv3 terms, including the complete corresponding source requirement.
Stable includes a source archive. Dev provides build-specific source links in the release notes and installed notices.
