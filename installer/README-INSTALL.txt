AlignPro 0.1.0 (Windows x64) - multi-mic time & phase alignment
================================================================

INSTALL
  Right-click install.cmd -> "Run as administrator".
  It copies:
    VST3 plugin   -> C:\Program Files\Common Files\VST3\AlignPro.vst3
    Standalone    -> C:\Program Files\AlignPro\AlignPro.exe
    aligncli.exe  -> C:\Program Files\AlignPro\aligncli.exe
  Then rescan plugins in your DAW.

HOW TO USE IN A DAW (VST3)
  1. Insert AlignPro on EVERY microphone track of a multi-mic source
     (e.g. Kick In, Kick Out, Sub Kick, Snare Top, Snare Bottom, OH L, OH R, Room).
     Each instance shows the whole session; they talk to each other inside the DAW.
  2. Play the loudest, most representative section for at least 10 seconds
     (the plugin listens and keeps the last 10 s).
  3. Press ALIGN ALL in any instance. Tracks are auto-grouped by correlation
     (and track names), each group is aligned to its earliest-arriving mic,
     polarity is flipped where needed, and residual phase is rotated with
     all-pass filters.
  4. Use the Amount gauge (default 80 %) to dial the spectral correction back if
     the kit starts to sound smaller; use LISTEN Before/After and BYPASS to A/B.
  5. Right-click a track row to change the group reference or move it to another
     group; use DELAY OVERRIDE / INVERT POLARITY for manual nudges.

  Latency: the plugin reports 20 ms of lookahead (adjustable via the Lookahead
  parameter) so that tracks can be advanced as well as delayed. Your DAW's
  plugin delay compensation keeps everything in time.

OFFLINE / TESTING WITH FILES (aligncli)
  Analyse and align WAV files without a DAW (mono or first channel is used):

    aligncli analyze "Kick In.wav" "Kick Out.wav" "Sub.wav" --out aligned --json report.json

  Prints per-track delay (samples/ms), polarity, correlation before/after and
  the all-pass sections, writes report.json and 32-bit float aligned WAVs to
  the "aligned" folder (the reference is untouched, others delayed/advanced,
  polarity-fixed and phase-corrected). Options:
    --ref               first file is the reference, no auto-grouping
    --max-delay <ms>    search window (default 20; use 50-100 for room mics)
    --sensitivity <x>   grouping threshold 0.1-0.9 (default 0.45)
    --amount <0..1>     spectral correction amount for the written files
    --no-spectral       time + polarity only
    --seconds <s>       analyse only the first s seconds

  To hear the result: import the "_aligned" files on new tracks alongside the
  originals at the same position and compare in mono.

UNINSTALL
  Run C:\Program Files\AlignPro\uninstall.cmd as administrator.

ARA2 (capture-free, zero latency) IN ARA HOSTS
  The same AlignPro.vst3 also registers as an ARA2 plug-in. When a host loads it as
  ARA, the plug-in reads each track's audio directly from the session: no
  "listening" pass is needed, and advancing a track adds NO latency at all.
  Insert it as an ARA plug-in on every mic track, press ALIGN ALL once, play.

  Studio One 5/6/7:
    - Insert AlignPro on the track. Studio One shows an "ARA" badge on the
      insert when it bound the plug-in (Options > Advanced > Services must have
      ARA enabled, which is the default). Then select the events on the tracks
      and press ALIGN ALL in any instance. With ARA, results are also saved in
      the song and restored on reopen.
    - If the badge is missing, remove the insert and re-add it after the events
      exist on the track; Studio One binds ARA at insert time.
  Reaper 6/7:
    - FX browser > right-click AlignPro (VST3) > "Add as ARA plug-in".
  Cubase / Nuendo 11+:
    - Select the events > Audio > Extensions > AlignPro (or set the ARA extension
      on the track in the Inspector).
  Pro Tools:
    - Needs the AAX build (not included in this package yet).
  Logic:
    - Needs the AU build (macOS, not included in this package yet).

NOTES
  - This is a development build (unsigned). SmartScreen may warn, and the very
    first launch of the Standalone can take 30-60 s while Windows scans it.
