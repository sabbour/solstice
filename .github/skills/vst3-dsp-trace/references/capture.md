# Render selection

The isolated Model/Grain and Simple Delay doctests render the empty rack twice. They then render the selected reference setting twice. For one selected fixture, ordinals 1 and 2 mean dry repeats. Ordinals 3 and 4 mean reference repeats 1 and 2.

The generic `compare Equator2 and Solstice effects` doctest renders one selected reference fixture twice. Ordinals 1 and 2 are reference repeats. Its manifest contains the current 556 Equator effect fixtures across all supported effect families.

Use `--mode inventory` with a broad filter to discover exact fixture IDs. Inventory does not launch CDB or render audio. Use the exact `case` from the inventory for `plan`, `proof`, or `writer`.

The unit for `--sample-position` is a project sample frame, not a byte offset. Supply the start of a complete processing block. The helper uses the worktree block size, pre-roll, latency, and WAV identity. For this runner, a block contains 512 frames and pre-roll contains 4096 frames.

At the pinned 2.5.2 `process` entry, `Equator2+0x2b8e0`, the helper reads the VST3 `ProcessData`. `ProcessContext+0x10` supplies the live project sample position. The selected output bus must have two distinct float32 channel pointers. The helper requires all four position hits and a single selected stereo output.

The aligned WAV frame is `project frame - pre-roll - latency`. The helper reads each channel after the render. The index binds the output to the same executable and version. The selected sample offsets identify positions in the output blocks.

`writer` mode uses software breakpoints at the pinned 2.5.2 audio routine. It breaks on engine method `Equator2+0x6d58b0`, derives the stereo block pointers from its route table, and stops on `Equator2+0x87fb2`. That instruction stores one four-sample `xmm1` sum with `movups`. The handler records `rdx` and `r8` input vectors, register state, and the stack. It resumes to the next instruction, records the selected scalar output, then repeats for the other channel. This mode does not depend on x64 hardware data breakpoints, which do not fire reliably through x64 emulation on ARM64.

The three RVAs can be overridden after a static or live check. This supports another Equator build when the VST3 process, engine, and final writer addresses change. The fixture inventory and campaign selection remain automatic.

# CDB

The helper checks the PE machine type of CDB and the runner. It searches the Windows SDK and the WinDbg package. On an ARM64 host, select the package's `amd64\cdb.exe`, not `arm64\cdb.exe`. Use `--cdb` to select an installed AMD64 copy.

The startup command installs the load-event handler. Separate local `.cmd` files handle module load, process entry, engine entry, the writer, and post-store capture. Resuming the target ends the event handler. Commands after an inline resume can disappear from the original CDB command stream. The helper deletes its command files after the run. It keeps the CDB log under the private output directory.

# Native x64 Windows 365 fallback

Use a native x64 Windows 365 machine with the delay worktree, x64 runner, local reference installation, and WinDbg. Keep the local evidence on that machine. Do not transfer a licensed plugin, trace, or WAV from another host.

1. Run the `plan` command on that machine.
2. Set `SOLSTICE_DIFFERENTIAL_FILTER` to the same single-case filter.
3. Set `SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT` to a new private directory outside Git.
4. In WinDbg, select **Launch executable (advanced)**. Select the local runner and enable **Record with Time Travel Debugging**.
5. Enter `"--test-case=run isolated Model and Grain Delay transfer campaign"` as one argument. Use a private local trace directory.
6. Let the new runner exit. Read its new `index.json` for the selected case, repeats, and returned output.

Native x64 recording avoids the AMD64-on-ARM64 recorder failure. A `.run` file is a private process recording. Keep it outside the skill and the repository.
