# AlignPro UI Brief

## Current layout (simple by default, 1280 x 800)

The window answers three questions: which mics belong together, did it work, how does it sound.
- Left: track groups, and the one main button, ALIGN ALL.
- Top centre: result panel. Before the first run it says what to do next; afterwards it states what
  happened in plain words, with the session phase match before and after.
- Centre: waveforms of the selected group (three-step guide while empty). Bottom: Before / After
  for the whole session.
- **Advanced** (header toggle, remembered per computer) adds the Phase and Matrix views, the
  selected-track inspector (delay, polarity, reference), the correction amount and "Add group".
- Presets, analysis settings, start over and the license live in the gear menu.
Text: written like a manual. Status, then action. No conversational copy. One term per concept.
Rule: a control appears once. Anything not needed for a normal run belongs in Advanced or the gear.

The colours below still apply. The layout sections describe the original mockup and are history.

# Original brief (from the "ALIGN PRO" mockup)

Target look: dark, modern, dense but calm. Near-black navy background (#0B1220-ish), slightly
lighter panels (#111A2B) with 1 px borders (#1E2A3D), rounded corners (6-8 px). Primary accent
cyan-blue (#3AA0FF / #2F8BE6) for "after"/active states; green (#4CD964) for good correlation and
success; amber (#F0A63A) and red (#E5484D) at the low end of the correlation gradient. Text: white
for values, grey (#9AA7B8) for labels, small caps labels ("TRACK GROUPS", "WAVEFORM ALIGNMENT").
Typography: a clean sans (JUCE default sans is fine; use bold for values). Default window
1536 x 1024, resizable with a fixed aspect ratio.

## Layout (three columns under a two-row header)

### Header row 1 (top bar, full width)
- Left: circular target/crosshair logo, "ALIGN PRO" (PRO in cyan), tiny subtitle "MIC PHASE & TIME ALIGNMENT".
- Centre: preset navigator: "<" button, preset combo ("Kick Drum - Tight Punch"), "A / B" toggle,
  "A > B" copy button, reset (circular arrow) button.
- Right: "Save" (disk icon), "Presets" (folder icon), settings gear, help "?".

### Header row 2
- Left-centre: two large mode tabs side by side: "AUTO - One-click alignment" (target icon,
  selected: cyan text on a lighter panel with cyan underline) and "MANUAL - Fine-tune controls"
  (sliders icon).
- Right: "GLOBAL CORRELATION" panel: "BEFORE 0.32" with a small amber/yellow bar-graph, an arrow,
  "AFTER 0.96" with a green bar-graph. Values large, labels tiny.

### Left column (~330 px): TRACK GROUPS
- Header "TRACK GROUPS" with a "+" button.
- Collapsible group cards, each with a coloured left edge (group 1 cyan, 2 purple, 3 teal, 4 amber):
  - Group header: number + name ("1 KICK"), subtitle "Reference: Kick In", chevron.
  - Track rows: waveform glyph icon, track name, "REF" badge (cyan pill) on the reference,
    delay in ms ("+0.73 ms", reference shows "0.00 ms"), correlation value in green ("0.98"),
    and a polarity symbol (phi/"O with slash") at the far right, lit when inverted.
  - Example content: KICK (Kick In REF 0.00 ms 0.98, Kick Out +0.73 ms 0.95, Sub Kick +1.25 ms 0.92),
    SNARE (Top REF, Bottom +0.28 ms 0.93), OH (OH L REF, OH R +0.19 ms 0.94), ROOM (collapsed).
- Bottom of column: "+ Add Group" outlined button.
- Below the column (bottom-left of window): a large solid-blue "ALIGN ALL" button with target icon.

### Centre column (~850 px), three stacked panels
1. WAVEFORM ALIGNMENT (tallest). Legend top-right: "— BEFORE" (grey) "— AFTER" (cyan).
   One lane per track of the selected group; lane label on the left ("Kick In (REF)",
   "Kick Out +0.73 ms", "Sub Kick +1.25 ms" with the delay in cyan). Each lane draws the before
   waveform in grey and the after waveform in cyan, both centred on a vertical hairline at time 0.
   Time axis at the bottom: -2 ms, -1 ms, 0, +1 ms, +2 ms.
2. PHASE CORRECTION. Same legend. Log-frequency axis 20 Hz - 20 kHz (ticks 20, 100, 1k, 10k, 20k),
   y axis +180 / 0 / -180 degrees with a faint grid. Grey "before" phase-difference curve
   wandering +/-, cyan "after" curve hugging 0.
3. CORRELATION. A horizontal gradient bar (red -> amber -> green), scale -1 / 0 / +1. Two rows:
   "BEFORE 0.32" (amber marker at 0.32) and "AFTER 0.96" (green marker at 0.96).
- Below the centre column (bottom bar): status "Alignment complete / All groups aligned" with a
  green check circle, and a "BYPASS" outlined button on the right.

### Right column (~300 px)
1. PHASE CORRECTION panel: large arc gauge (270 degrees, cyan arc on a dark track) with "80 %"
   and "Amount" in the middle, "0 %" / "100 %" at the ends. Under it a two-segment toggle
   "Auto | Manual" (Auto selected, blue).
2. DELAY OVERRIDE: selected track name ("Kick Out"), a value box "+0.73 ms" with "<" ">" nudge
   buttons, a units combo ("Samples" / "ms"), a small diamond icon, and a link icon.
3. REFERENCE TRACK: combo "Kick In (REF)".
4. POLARITY: outlined "Invert Polarity" button with the phi symbol.
- Bottom-right: "LISTEN - Before / After" panel with a sliders icon button (auditions the
  un-aligned vs aligned signal).

Every panel title has a small "i" info circle. Everything is drawn with JUCE Graphics (no images).
Keep the editor reading the `SessionAnalysis` model only; it must never touch DSP objects directly.
