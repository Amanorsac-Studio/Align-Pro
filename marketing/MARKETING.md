# Align Pro marketing kit

Version 1.1.0 · 21 December 2026 · Amanorsac Studio

> **Status: not on sale.** Align Pro has been hidden in the store catalogue since 17 September 2026, and the
> catalogue still lists version 1.0.0. The copy below is ready to use. Section 9 lists what has to happen
> before launch.

## 1. The message

**Tagline (already on the site):** Align every mic. Hear exactly how much.

**One line:** Align Pro lines up every microphone on a source in time, polarity and phase, then lets you choose
how much phase correction to keep.

**The three points to repeat everywhere**

1. **One button.** Press ALIGN ALL in any instance and the whole session is grouped and aligned.
2. **You set the amount.** A 0 to 100 % dial controls the phase correction, because full correction can make a kit sound smaller.
3. **You can hear the difference.** Before / After switches every track at once.

## 2. Who it is for

| Audience | What to lead with |
| --- | --- |
| Mix engineers with multi-mic drums | Kick in/out/sub, snare top/bottom, overheads and room aligned in one pass |
| Home and project studios | Three steps, no phase knowledge needed. Advanced controls stay hidden until wanted |
| Worship and live recording teams | Choir arrays, spot mics and drums from the same service recording |
| Guitar and bass producers | Cab mic and DI, or two mics on one cab, summed without losing body |

## 3. The problem

Two microphones at different distances hear the same hit at different times. Mixed together, some frequencies
cancel. One millisecond is enough to cancel around 500 Hz. The kick goes hollow, the snare thins out and the
guitar loses body, and EQ cannot bring back what has cancelled.

Moving clips by hand fixes the time but not a flipped polarity, or phase that drifts with frequency. Align Pro
corrects all three.

## 4. How it works

1. **Insert** Align Pro on every microphone track.
2. **Play** the loudest section for 10 seconds. With ARA, skip this step.
3. **Press ALIGN ALL.** Tracks are grouped, each group gets a reference mic, and the rest are aligned to it.

## 5. What to show, in this order

**Hero: the result**

![Aligned session](shots/01-aligned.png)

*Four sources, grouped and aligned. Grey is the microphone as recorded, blue is after alignment.*

**First open: three steps**

![First open](shots/06-start.png)

*The first screen tells you what to do.*

**Advanced: full control when you want it**

![Advanced view](shots/03-advanced.png)

*Exact delay, polarity, reference mic and the amount of phase correction.*

**Phase: corrected across the spectrum**

![Phase view](shots/04-phase.png)

*Phase difference by frequency, before and after.*

**Matrix: every mic against every other mic**

![Matrix view](shots/05-matrix.png)

*See which microphones belong together and which pair is fighting.*

`shots/02-before.png` is the same screen as the hero with Before selected. Use the two as a comparison pair.

**The screenshots show the built-in demo session, not a customer recording.** Do not quote the numbers in them
(such as 0.19 to 0.94) as results. For a real figure, align one of your own sessions and capture that.

## 6. Copy, ready to paste

**Store, short**

> Align every mic on a source in time, polarity and phase with one button. Then set how much phase correction to keep.

**Store, medium**

> Multi-mic recordings lose punch when the microphones disagree. Align Pro finds the delay, the polarity and the
> phase difference between them, groups the tracks by source and aligns each group to its own reference mic.
> Press ALIGN ALL once. Switch between Before and After to hear every track change together. Then use the Amount
> dial to keep the size of the kit. VST3 and Audio Unit, with ARA2 for alignment without playback.

**Website, long**

> **One button for the whole kit**
> Insert Align Pro on every mic, play ten seconds and press ALIGN ALL. The plug-in works out which microphones
> belong together, picks a reference for each group and aligns the rest.
>
> **Time, polarity and phase**
> Delay is corrected to a fraction of a sample. Flipped polarity is found and fixed. What remains is phase that
> changes with frequency, and Align Pro corrects that too.
>
> **Keep the size of the kit**
> Perfect alignment is not always the best sound. The Amount dial runs from 0 to 100 %, so you stop where the
> punch is back and the room still sounds like a room.
>
> **Nothing to play with ARA**
> In a DAW that supports ARA2, Align Pro reads the audio straight from the session. No playback pass, and no added latency.
>
> **Simple first, detailed when you need it**
> The main view shows groups, waveforms and the result. Press Advanced for exact delays, polarity, reference
> mics, the phase view and the correlation matrix.

**Feature list**

- Aligns every track from any instance with ALIGN ALL
- Groups microphones by source automatically; drag a track to change its group
- Sub-sample delay, polarity and frequency-dependent phase correction
- Phase correction amount from 0 to 100 %
- Before / After for all tracks at once
- Correlation shown before and after, per track and for the session
- Correlation matrix of every mic against every other mic
- Manual delay, polarity and reference mic for each track
- ARA2: no playback pass and no added latency
- Undo, factory presets and your own presets
- One key, two computers, no dongle

**Social captions**

1. Your kick mics are arguing. Align Pro settles it with one button.
2. One millisecond between two mics is enough to cancel around 500 Hz. That is where your kick went.
3. Fully aligned can sound smaller. So we put a dial on it.
4. Insert. Play ten seconds. ALIGN ALL.

**Email to existing owners**

> **Subject:** Align Pro 1.1.0: a simpler screen and better grouping
>
> Align Pro 1.1.0 has a new, simpler main view. The detailed controls are still there under Advanced. Grouping
> now listens to the busiest part of your recording, so a quiet start no longer confuses it, and track groups
> are saved with your project. Download it from My Apps at amanorsac.studio.

**20-second video**

| Time | Picture | Text on screen |
| --- | --- | --- |
| 0–4 s | `02-before`, kit playing, Before selected | Every mic hears the hit at a different time. |
| 4–8 s | Cursor presses ALIGN ALL | ALIGN ALL |
| 8–13 s | `01-aligned`, switch Before to After on the beat | Before / After |
| 13–17 s | Amount dial moves from 100 % to 80 % | Choose how much. |
| 17–20 s | Logo | Align Pro. amanorsac.studio |

Use a real session and leave the audio unprocessed apart from Align Pro. The Before / After is the advert.

## 7. What is new in 1.1.0

- New, simpler main view. Detailed controls are under Advanced
- Grouping uses the busiest part of the recording instead of the first few seconds
- Track groups are saved and restored with the project
- Changes to delay and phase correction no longer click
- ARA handles sessions where the audio file and the project use different sample rates
- Windows: a proper installer, and no separate Visual C++ runtime needed

## 8. Facts for the listing

| | |
| --- | --- |
| **Price** | $39 one time (list price $78), as in the current catalogue. Your call to confirm |
| **Windows** | 64-bit. VST3 with ARA2, standalone |
| **macOS** | Apple silicon and Intel. VST3 with ARA2, Audio Unit, standalone. Signed and notarised |
| **Latency** | 20 ms by default, adjustable from 5 to 100 ms, compensated by the DAW. None with ARA |
| **Licence** | One key, two computers. Works 30 days without internet |
| **Without a key** | Audio passes through, but nothing is aligned |
| **Files** | `AlignPro-1.1.0-Windows.exe`, `AlignPro-1.1.0-macOS.pkg` |

**Do not claim**

- **Pro Tools.** There is no AAX version.
- **Logic.** The Audio Unit is built but has not been tested in Logic.
- **Moving microphones.** Align Pro applies one fixed correction per track. It does not follow a moving mic.
- **"Fixes any recording."** It aligns microphones on the same source. It does not remove bleed or room sound.
- **Reviews, users or studio names** you do not have in writing.

## 9. Before launch

| To do | Why |
| --- | --- |
| Test 1.1.0 in your DAW on a real kit, including ARA and reopening the project | The new version has passed automated tests only |
| Run the licence test (A1 to A10) with a real key | Required by the licence standard, and not yet recorded for Align Pro |
| Record 30 to 90 seconds of the app and make the `/brag` video | Required in every release package |
| Update the website page | It shows the old screens, says version 1.0.0 and quotes 0.32 to 0.96 from the demo session |
| Recheck the Auto-Align 2 comparison on the page | Competitor features change. Check each row against Sound Radix's current page |
| Windows code-signing certificate | Without it Windows may warn "unknown publisher" |
| Confirm the price and put the app back on sale | Only the studio sets these |
