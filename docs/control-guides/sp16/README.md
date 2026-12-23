# hdslave Foundry for SP-16

Foundry is a 16-voice drum machine. Each pad has its own 808, 909 or 606 model. You can mix all three in one kit.

![Bass drum controls and 16 touch pads](voice.png)

## Start playing

1. Extract the SP-16 ZIP at the root of your USB stick. Keep `Plugins/Foundry.clap` in place. The guide and licences live in `PluginDocs/hdslave Foundry-docs/`. The sounds and twelve factory kits are built in.
2. In DriftOS, open **TRACK MENU** on an unused track. Set **TRACK TYPE** to **PLUGIN**, choose **SELECT PLUGIN → hdslave Foundry**, then tap **OPEN UI**. Use the host's preset controls to change kits. Foundry starts on **Default**. Use **808 Kit**, **909 Kit** or **606 Kit** for the original sounds. **Studio 808 Alt**, **Studio 909 Alt** and **Studio 606 Alt** are optional variants. On BD and B2, VOICE → Circuit A includes Punch, and Circuit B has Snap Time and Asymmetry.
3. Tap **BD** at bottom left to select the bass drum silently. Press the selector to hear it. Tap **909** to change that drum alone. Drag **Decay** up to lengthen it. Switch between **BD** and **SD** to compare them without leaving the page.
4. Press **SCALE** and play the hardware pads. DriftOS 0.0.7 or newer sets them up when you choose Foundry on a new track: pad 1 is **BD**, pad 16 is **CG**, in the same order as the screen. Leave **KIT → Mapping → Key Map** on **Pads** and **Keys Voice** off.

If the pads play the wrong drums, the track kept an older layout. That happens in a project made with an earlier DriftOS, and on a track that held another plug-in first. Press **SHIFT + SCALE** to open SET SCALE and choose **DRUM MAP**. Tap **MAP** and pick **FOUNDRY PADS** if your DriftOS lists it. On any other version or host, choose **CHROMATIC**, set **AREA** to its centre and **ROOT NOTE** to MIDI **36** (two octaves below 60). Both give the layout [below](#pad-and-midi-layout).

The host supplies the sequence. Use the physical pads, MIDI or the host sequencer for recording. Auditions play inside Foundry without sending a note to the recorder. A drum rings out after note release unless its gate, choke group or the host cuts it.

On DriftOS, separate hits on a drum with Choke off can ring together. Foundry has sixteen drum voices and a shared pool of sixteen extra tails. Consecutive strokes within a flam or sub-step roll keep their original articulation.

## Live rolls with the touchstrip

Use the physical pads in **SCALE** mode with the [pad layout](#pad-and-midi-layout) below. The touchscreen stays available for selection and editing. Independent rolls on several drums need DriftOS 0.0.6-alpha or newer, which repeats each held plug-in pad on its own. The host supplies the timing.

1. Press **MODE** beside the strip until **REPEAT** lights. In **UTILITY → PADS → TOUCH STRIP**, set **STRIP ACTS ON** and **REPEAT PRIORITY** to **HELD PADS**. Release any XFADER or XY FX assignment that owns the strip.
2. Hold pad **4** (closed hat). Touch low on the strip and slide up to speed up or down to slow down. You can touch the strip first, too.
3. Add pad **2** (snare) and lift it again. The hat keeps its place on the grid. Tap a pad for a single hit or keep it down to roll.
4. Lift your strip finger to end repeats. **HOLD** keeps the chosen rate after you lift off the strip. Release the pads to stop the roll, or turn **HOLD** off to play normally.

With transport running, hits follow the pattern grid. With transport stopped, the first strike plays immediately and the roll follows the current tempo. Use **REPEAT ZONES** to choose the rates, from bottom to top.

| Zones | Rates |
| --- | --- |
| 4 | 1/4, 1/8, 1/16, 1/32 |
| 6 | 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 |
| 8 | 1/2, 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/64 |

**T** marks a triplet. For a straight roll, start with the initial kit. Foundry’s per-drum repeats and flam still apply to each incoming hit.

## Touch and encoders

- **SELECT** is the default every time you open the editor. Tap any drum or turn the selector to change focus silently. The encoders follow your selection. Playback continues uninterrupted.
- Press the selector to audition the selected drum once. For repeated auditions, tap **SELECT** to switch to **PLAY**. Pad taps now play the drum as you select it. Tap **PLAY** to return to silent selection.
- The drum you are editing has a cyan outline. The small number at top left is its pad number. At top right, the model badge reads **808** in cyan, **909** in orange or **606** in lilac. The segmented bar shows the drum’s level. Tap a model above the hit history to change the selected drum.
- Touch anywhere on a silver card, including the name, value or dial. Drag **up or right** to increase the value, **down or left** to decrease it. The first movement sets the axis. You keep editing the highlighted parameter even if you slide across another card. Lift to keep the value. Tap a choice to step through its options.
- The silver cards map **K1–K3** to the top row and **K4–K6** to the bottom row. The dial shows where the value sits in its range. For Tune and Pan the arc starts at the centre.
- Watch the chrome face as you play. Kicks push it forward, snares split its outline and hats light up the rays. The four lanes show the selected drum and recent hits over two seconds. Taller marks mean harder strikes.

## Mix a kit

![The level mixer with pads 1 through 4 on the encoders](mix.png)

Choose **MIX** and tap **Level**, **Pan**, **Tune**, **Decay**, **Reverb** or **Delay**. The right grid follows the same pad order as the left. Drag a value directly to edit it. Tapping a mixer cell selects that drum silently, even in PLAY mode. A tap sends no parameter gesture. Drag to edit or press the selector to hear the drum.

The selected cell has a cyan outline. The other three cells in its row turn silver. The four controls in that row run from **K1** on the left to **K4** on the right. Use the selector or touch a different row to move the encoders there.

| MIX page | K5 | K6 |
| --- | --- | --- |
| Level or Pan | Master volume | Bus compression |
| Tune or Decay | Kit tune | Kit decay |
| Reverb or Delay | Reverb return level | Delay return level |

## Perform with LIVE

![Live XY control, animated face and hit history during playback](live.png)

Select a drum, tap **LIVE** and choose a pair. Drag either name or number above the pad to edit that parameter alone, just like a silver card. For example, drag **Decay** right to lengthen a kick without changing **Tune**. These edits stay in place even in **RETURN** mode.

On the XY pad itself, slide right to raise the first value and up to raise the second. The six encoders follow the page in the last column.

| LIVE mode | Horizontal | Vertical | Encoder page |
| --- | --- | --- | --- |
| Pitch | Tune, ±24 semitones with a centre snap | Decay | Voice → Main |
| Filter | Cutoff | Resonance | Shape → Filter |
| Sends | Reverb send | Delay send | Shape → Sends |
| Drive | Bend amount | Drive | Shape → Bend |

On the XY pad, **LATCH** leaves both values where you lift your finger. Tap it to switch to **RETURN** and try a short throw on **Sends**. Both values return to their starting positions when you let go, switch drums or close the editor. A preset change takes precedence. These modes affect the touchscreen only.

For a filter sweep, choose a filter type under **SHAPE → Filter** first. To hear circuit bending on **Drive**, turn up **Bend Mix** under **SHAPE → Bend**. For a delay throw, turn up the delay level under **FX → Delay**.

## Other pages

| Tab | What it changes |
| --- | --- |
| **VOICE** | Main puts level, tuning, decay, two circuit controls and pan together. Circuit shows the drum's own controls, split into A and B when needed. Amp covers the envelope, velocity, accent, mute decay and phase. |
| **SHAPE** | Filter and Bend colour the drum. Sends controls its reverb, delay, ducking, links and choke group. |
| **RHYTHM** | Steps changes probability, cycle, repeats, flam, nudge and accent on incoming notes. LFO modulates the selected drum. |
| **KIT** | Master affects the whole kit. Mapping selects Pads or GM and sets the pitched Keys Voice, step length, velocity curve, humanize and clipping. |
| **FX** | Shared reverb, delay, compression and bus controls. Raise the drum's send under SHAPE as well as the effect's level under FX. The extra SC Key output is optional. Hosts using only the main stereo pair hear the complete mix. |

## Pad and MIDI layout

The bottom row starts at note 36. The numbers below are MIDI notes in Pads mode. GM uses a different map.

| Left | | | Right |
| --- | --- | --- | --- |
| 48 RD Ride | 49 CL Claves | 50 MA Maracas | 51 CG Conga |
| 44 LT Low Tom | 45 MT Mid Tom | 46 HT High Tom | 47 CB Cowbell |
| 40 B2 Bass Drum 2 | 41 RS Rim Shot | 42 CY Crash | 43 OH Open Hat |
| 36 BD Bass Drum | 37 SD Snare Drum | 38 CP Clap | 39 CH Closed Hat |

The images are 780 × 285 renders from the ARM plug-in. The host adds the preset header and encoder strip. This build has been tested in software. Physical touch response and audio load on the unit still need a hardware test.
