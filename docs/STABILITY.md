# Stability audit (Agent S)

Real-time and lifetime hazards found in the plugin layer (`plugin/Source/**`), the fixes, and
the stress tools that guard them. Scope: the JUCE wrapper, SessionBus, TrackProcessor, editor
and ARA renderer. The DSP core (`dsp/**`) was not touched.

## Hazards found and fixed

| # | Hazard | Fix |
|---|--------|-----|
| 1 | `SessionBus::get()` was a function-local static owning a `juce::Thread` and posting `callAsync` lambdas that capture `this`. During DAW shutdown static destruction can run after the `MessageManager` is gone, and a queued lambda could reach a destroyed bus. | The singleton is now a leaked heap object that is never destroyed (`SessionBus.cpp: get()`). The analysis thread is stopped by the last `unregisterInstance()` (`stopAnalysisThread()`, waits for the engine instead of killing the thread). All notifications go through `postToMessageThread()`, which drops the post when no `MessageManager` exists instead of creating one on demand. |
| 2 | `listeners_` was a plain `juce::ListenerList`; hosts may construct / destroy processors on a non-message thread while the message thread is dispatching a notification. | `ListenerList<Listener, Array<Listener*, CriticalSection>>` (`SessionBus.h`): add / remove / call are serialised. Both `AlignProProcessor` and `AlignProEditor` remove themselves in their destructors (verified). |
| 3 | `AlignProProcessor::parameterChanged` ran `setLatencySamples()` (host restart callback) and the SessionBus setters (mutex + `callAsync`) on the thread that changed the parameter, i.e. the audio thread under automation. | `parameterChanged` only calls `triggerAsyncUpdate()` (pre-allocated message, RT-safe); `handleAsyncUpdate()` re-reads the atomics and updates latency / bus on the message thread (`PluginProcessor.cpp`). `cancelPendingUpdate()` in the destructor. |
| 4 | `snapshotCapture()` (message thread) read `capture_` while `prepareToPlay()` could reallocate it, and the write index was used unchecked. | `captureLock_` (SpinLock) is held by `prepareToPlay` around the (re)allocation and by `snapshotCapture` around the copy; the index is clamped. The ring is only reallocated when the sample rate changes the required size (7.7 MB at 192 kHz, once). Never taken on the audio thread. |
| 5 | `processBlock` trusted the prepared block size; a host sending a larger block than announced would overrun the delay line's scratch space. No `processBlockBypassed`: host bypass changed the effective latency. | `render()` processes in chunks of the prepared block size, returns untouched audio when not prepared, handles 0 / 1 / 2 / >2 channels and `numSamples == 0`. `processBlockBypassed()` runs the same lookahead delay with alignment / polarity / all-pass off, so PDC stays correct. Audit result: the audio path contains no allocation, blocking lock, `juce::String` or SessionBus call (atomics, `SpinLock` try-lock and POD copies only). |
| 6 | `pullOwnResult` / `setStateInformation` / `getStateInformation` held `sectionLock_` (try-locked by the audio thread) while copying a `std::vector` / building `ValueTree`s (allocations). | Sections are staged into a local `std::array` first; the lock covers a fixed-size POD copy only. |
| 7 | `prepareToPlay` used host values unchecked (sample rate 0, negative or huge block sizes). | Sample rate outside 1 kHz..768 kHz falls back to 48 kHz, the block size is clamped to 1..65536; `prepared_` gates rendering during re-preparation. |
| 8 | `setStateInformation` can be called before `prepareToPlay` and from a non-message thread; it must not touch the UI or assume an editor. | Null / empty data rejected; parameter and name restores go through the mutex-protected bus and the deferred async update; no direct UI access (verified). |
| 9 | Editor timer could tick during destruction of the child panels. | `stopTimer()` first thing in `~AlignProEditor` (Toast / StatusBar / ClickLabel timers stop in their own `juce::Timer` destructors). The editor already copies the `SessionAnalysis` (with its N x N matrices) only when the bus version changed, not on every tick. |
| 10 | An abandoned analysis (thread told to exit) left the "Analysing..." status text behind. | `run()` clears the status when it bails out. |

Verified, no change needed:
- ARA renderer: `readBuffer_` is `maxBlock + 3` and `processBlock` rejects `n > maxBlock_`, so
  `num + 3 <= maxBlock + 3`. `juce::AudioFormatReader::read` zero-fills negative and past-the-end
  read positions, so reads before the source start / after its end are silent, not out of range.
  `willDestroyAudioSource` drops the slot and the listener under `slotLock_`, and
  `cancelPendingUpdate()` runs in the renderer destructor, so `didUpdateAudioSourceProperties`
  cannot rebuild from a dangling source. `~AlignProProcessor` clears its `WeakReference` master
  before any member dies, so the renderer's `onHostNameChanged` callback cannot reach it.
- `SessionBus::requestAlignAll` runs the snapshot functions under `registryMutex_`, so an
  instance cannot be unregistered (destroyed) while its capture is being copied.

## Stress tools

Build (release, ARA build tree):

    cmake --build build\ara --target AlignPro_VST3 AlignPro_Standalone vst3check sessionbus_test

1. **vst3check --stress** hosts the built VST3 through JUCE's VST3 hosting code:

       build\ara\tools\vst3check\vst3check_artefacts\Release\vst3check.exe ^
           build\ara\plugin\AlignPro_artefacts\Release\VST3\AlignPro.vst3 --stress

   20 x (instantiate -> prepare at 44.1 / 48 / 96 kHz with blocks of 32 / 256 / 2048, mono on
   every fifth run, state restored before prepare on odd runs -> 200 blocks incl.
   `processBlockBypassed`, empty and 1-sample buffers, with random `setValueNotifyingHost`
   automation from another thread -> editor open / close twice -> state round-trip -> release
   -> destroy), then 6 instances processed in 6 parallel threads for 500 blocks with automation
   on one of them, two editors open at once, destroyed in random order. Exit code 0 = clean.
   In a Debug build JUCE's `LeakedObjectDetector` reports leaks on exit.

2. **sessionbus_test** (`tools/sessionbus_test`, registered with CTest) compiles the plugin's
   shared code into a console app and runs six `AlignProProcessor` instances in-process:
   odd buffers (0 samples, 0 / 1 / 4 channels, 8192-sample blocks against a 512 prepare,
   re-prepare at 96 kHz), 10 s of synthetic correlated drum audio (`tests/SyntheticSignals.h`)
   from six threads with message-thread automation, `alignAll()`, an editor with the analysis
   present, every manual override (reference, move / add / remove / rename group, delay and
   polarity override, user rename beating a host rename, out-of-range arguments), 5 x undo, state
   round-trips, deleting two instances mid-way, regrouping without their captures, a second
   `alignAll()`, `resetSession()`, a late mono instance, and destroying every instance while a
   third analysis is running. Asserts that `tracks == registered instances`, matrices are N x N
   and every group member exists after each step.

       cd build\ara && ctest -R sessionbus_test --output-on-failure

3. **Existing CTest suite** (`ctest` in `build\ara`) and the Standalone screenshot self-check:

       set ALIGNPRO_SCREENSHOT=%CD%\build\ara\alignpro-editor.png
       build\ara\plugin\AlignPro_artefacts\Release\Standalone\AlignPro.exe

## Rule: no JUCE objects in statics

A static `PropertiesFile` in the editor made the host process hang on exit (it was destroyed while
the DLL was being unloaded; found with vst3check). Open such objects when needed instead.

## Results (2026-09-03, Release, build\ara with ARA SDK 2.3.0, JUCE 9.0.0, MSVC 14.51)

- Builds: `build\ara` (ARA, all targets incl. vst3check + sessionbus_test) and `build\Release`
  (non-ARA `AlignPro_VST3`) compile with zero compiler warnings (`/W4`).
- `vst3check AlignPro.vst3 --stress`: phase 1, 20 lifecycle iterations at 44.1 / 48 / 96 kHz,
  blocks 32 / 256 / 2048, mono and stereo, 10..28 cross-thread automation changes per run, the
  reported latency followed the automated lookahead (265..8928 samples); phase 2, 6 instances
  processed in parallel for 500 blocks, two editors open, destroyed in random order
  (1, 2, 5, 0, 4, 3). Output ends with `[stress] OK`, exit code 0, no assertion, no crash.
- `ctest --output-on-failure` in `build\ara`: 8 / 8 passed (7 DSP tests + `sessionbus_test`,
  10.3 s). sessionbus_test log: `tracks 6 groups 3 before 0.409 after 0.999` after the first
  ALIGN ALL; every consistency check passed through overrides, 5 x undo, deleting two instances
  (4 tracks / 4 x 4 matrices), the second analysis, `resetSession`, and the teardown while the
  third analysis was running (bus left with 0 instances, not analysing, empty analysis).
- Standalone screenshot self-check (`ALIGNPRO_SCREENSHOT`): exit 0, 167 kB PNG written
  (`build\ara\alignpro-editor-stability.png`).
- One test-side fix during the run: the consistency check first rejected empty groups, but an
  empty group is a legal session state ("add group" before a track is moved in), so the check
  now only requires that every group member is a registered track.
