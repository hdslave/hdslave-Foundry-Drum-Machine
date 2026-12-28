# Foundry controls on MPC Sample

Select one of 16 drum voices, shape its circuit and send the hit through the kit effects.

Interface version **0.8.1**. Turn the wheel to select a pad. Minus and Plus move through the drum controls, kit controls and two Wave banks. Push the wheel to audition the drum. On a Wave bank, Push opens the file browser instead.

## Layer a WAV on a drum

1. Put WAV files in `Melodee/Samples` on the card. Subfolders work too.
2. On **PANEL**, turn the wheel to select a drum. From its first bank, press **Minus** once and **push the wheel**. Check the pad and drum name at the top.
3. Turn to a folder and push to open it. Turn to a file and press **Plus** to preview up to two seconds. Turn to stop the preview, or press Plus to replay. **Shift + turn** jumps five rows. **Minus** goes up a folder and closes the browser at the top.
4. **Push** to load. Hit the pad to hear the result through the kit. **K1** sets Wave Mix, **K2** sets file level and **K3** tunes the file. Press Plus for decay, start position and reverse.
5. **Turn to the next drum** and push to keep building the kit. An empty drum starts on the last file you loaded. A drum with a file opens on its own selection, marked with an asterisk.

![Preview Metal.wav for A04 Closed Hat](wave-preview.png) ![A04 after loading, with Wave Mix on K1](wave-load.png)

**Mix and replace**

At 0% the circuit plays alone. At 50% both layers play at full level. At 100% only the WAV plays. The first load starts at 100% if Mix was zero. Replacing a WAV keeps your mix. If the browser cannot read the new file, the previous drum stays intact.

**Remove a WAV**

Push on a Wave bank and turn left past the first entry to **CLEAR WAV**. Push once to review the file and again to confirm. Turn away or press Minus to cancel. Clearing removes the assignment from just that drum. The original file stays on the card.

**Save your kit**

The kit holds up to 8 MB of decoded samples and uses the first ten seconds of each file. Split folders with more than 2,000 entries. Save the project after editing and keep the files at their saved locations. If a file is missing, Foundry shows its name and plays the circuit. Restore the file and reopen the project, or choose a replacement.

Turn on **Overlap** in the last kit bank to let separate strikes ring together on drums with Choke off. Older projects open with Overlap off. Flams and rolls keep their original articulation.

[![Foundry on MPC Sample with labeled controls](overview.webp)](overview.webp)

<details>
<summary>Read the image labels as text</summary>

**Choose a drum and shape its hit**

| Control | What it does |
| --- | --- |
| Selected voice | Turn the wheel to select the pad whose controls you want to edit. |
| Pad grid | The highlighted pad identifies the drum in focus. Push to audition it. |
| Level | K1 sets the selected voice’s level on its opening bank. |
| Model | The model readout identifies the synthesis circuit for the selected voice. |
| Hit history | The lanes show recent drum hits against a two-second timeline. |
| Tune and decay | On the first bank, K2 transposes the drum and K3 sets its tail. |

</details>

## Parameter sheets

[Kit and effects](#controls-01) · [Shared voice controls through Bass Drum, Bass Drum 2](#controls-02) · [Snare Drum through Closed Hat, Open Hat](#controls-03) · [Rim Shot through Low Tom, Mid Tom, High Tom, Conga](#controls-04) · [Cowbell through Claves, Maracas](#controls-05)

<a id="controls-01"></a>

## Kit and effects

[![Foundry control assignments for Kit and effects](controls-01.webp)](controls-01.webp)

<details>
<summary>Read the image labels as text</summary>

**Kit and effects**

| Control | What it does |
| --- | --- |
| How to use it | Cycle past the drum’s last bank to reach controls for the whole kit, its sends, sidechain and master processing. |
| K1 · Volume | Set the final level of the complete kit. |
| K2 · Kit Tune | Transpose all drum voices together. |
| K3 · Kit Decay | Scale the decay times of the entire kit. |
| K1 · Accent | Set the boost for accented hits across the kit. |
| K2 · Accent Vel | Set the velocity threshold at which a hit is accented. |
| K3 · Choke Time | Set the default fade time when a voice is cut short. |
| K1 · Reverb Level | Set the return level of the kit reverb. |
| K2 · Reverb Time | Set how long the reverb decays. |
| K3 · Reverb Pre-Delay | Set the gap before the reverb arrives. |
| K1 · Reverb Tone | Set the brightness of the reverb tail. |
| K2 · Reverb Low Cut | Remove low frequencies from the reverb. |
| K3 · Reverb Mod | Add movement to the reverb tail. |
| K1 · Delay Level | Set the return level of the kit delay. |
| K2 · Delay Time | Choose the beat division between echoes. |
| K3 · Delay Feedback | Return echoes to the delay input for more repeats. |
| K1 · Delay Tone | Set the brightness of the delay repeats. |
| K2 · Delay Mode | Choose how the delay repeats are distributed and colored. |
| K3 · Delay > Reverb | Send part of the delay output into the reverb. |
| K1 · SC Source | Select the drum that triggers sidechain ducking. |
| K2 · SC Release | Set how fast ducked voices recover. |
| K3 · Comp | Set how strongly the kit compressor reduces peaks. |
| K1 · Comp Attack | Set how quickly the compressor responds to a hit. |
| K2 · Comp Release | Set how quickly the compressor restores gain. |
| K3 · Comp Mix | Blend the compressed kit with its dry signal. |
| K1 · Analog Filter | Sweep the master low-pass or high-pass filter. |
| K2 · Analog Reso | Emphasize frequencies at the master cutoff. |
| K3 · Analog Drive | Drive the master filter into saturation. |
| K1 · Clip | Choose soft clipping, limiting or an untreated master output. |
| K2 · Key Map | Select the pad assignment or General MIDI note map. |
| K3 · Keys Voice | Choose one drum to pitch across the keyboard. |
| K1 · Step | Set the beat division that Sub-Step divides. |
| K2 · Vel Curve | Shape the response to incoming note velocity. |
| K3 · Humanize | Introduce small variations in hit timing and level. |
| K1 · Comp Key | Choose whether the mix or the sidechain source drives compression. |

</details>

<a id="controls-02"></a>

## Shared voice controls through Bass Drum, Bass Drum 2

[![Foundry control assignments for Shared voice controls, Bass Drum, Bass Drum 2](controls-02.webp)](controls-02.webp)

<details>
<summary>Read the image labels as text</summary>

**Shared voice controls**

| Control | What it does |
| --- | --- |
| How to use it | Bass Drum is the example. Each pad has its own level, tuning, decay, model, processing, sends and timing controls. |
| K1 · Level | Set this drum’s level in the kit. |
| K2 · Tune | Transpose this drum up or down. |
| K3 · Decay | Set how long this drum rings after a hit. |
| K3 · Model | Choose the 808, 909 or 606 version of this drum. |
| K1 · Pan | Position the sound in the stereo field. |
| K2 · Phase | Invert the drum’s polarity for layering. |
| K3 · Bend Type | Morph between folding, rectification, crushing and decimation. |
| K1 · Bend | Set the depth of the selected waveshaping effect. |
| K2 · Bend Mix | Blend the waveshaped sound with the dry drum. |
| K3 · Drive | Push the signal into saturation. |
| K1 · Flt Type | Choose the drum’s filter mode or bypass it. |
| K2 · Cutoff | Move the filter’s cutoff frequency. |
| K3 · Reso | Emphasize frequencies around this drum’s cutoff. |
| K1 · Flt Env | Set the amount and direction of the filter sweep on a hit. |
| K2 · Flt Decay | Set how long the filter sweep falls back toward cutoff. |
| K3 · Attack Time | Fade in the start of the drum hit. |
| K1 · Gate | Set the time before a sustained drum hit is cut short. |
| K2 · Vel Sens | Set how strongly note velocity affects this drum. |
| K3 · Accent | Set the boost this drum receives on accented hits. |
| K1 · Reverb | Send this drum to the kit reverb. |
| K2 · Delay | Send this drum to the kit delay. |
| K3 · Duck | Set how far the sidechain source lowers this drum. |
| K1 · Choke | Assign the drum to a group whose voices cut one another off. |
| K2 · Mute Decay | Set the fade when this drum is choked or gated. |
| K3 · Link | Layer another drum on the same hit. |
| K1 · Nudge | Delay the hit relative to the incoming note. |
| K2 · Prob | Set the chance that an incoming hit plays. |
| K3 · Flam | Add a softer grace hit before the main stroke. |
| K1 · Sub-Step | Split a hit into repeated strokes within one Step. |
| K2 · Cycle | Play this drum on the selected bars of a repeating cycle. |
| K3 · LFO Target | Choose the drum parameter that the LFO moves. |
| K1 · LFO Wave | Choose the modulation waveform. |
| K2 · LFO Rate | Choose the musical length of the LFO cycle. |
| K3 · LFO Depth | Set the amount and direction of modulation. |

**Bass Drum, Bass Drum 2**

| Control | What it does |
| --- | --- |
| How to use it | Bass Drum supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Attack | Change the initial strike or click of the drum. |
| K2 · Tone | Change the balance of high and low frequencies in this drum. |
| K3 · Body Depth | Set the depth of the kick’s initial pitch sweep. |
| K1 · Body Decay | Set the duration of the kick’s initial pitch sweep. |
| K2 · Excite | Strengthen upper harmonics in the kick body. |

</details>

<a id="controls-03"></a>

## Snare Drum through Closed Hat, Open Hat

[![Foundry control assignments for Snare Drum, Hand Clap, Closed Hat, Open Hat](controls-03.webp)](controls-03.webp)

<details>
<summary>Read the image labels as text</summary>

**Snare Drum**

| Control | What it does |
| --- | --- |
| How to use it | Snare Drum supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Tone | Change the balance of high and low frequencies in this drum. |
| K2 · Snappy | Set how much snare-wire noise joins the body. |
| K3 · Snappy Decay | Set how long the snare-wire noise rings. |
| K1 · Detune | Spread the tuning of the drum’s sound sources. |
| K2 · Osc Mix | Balance the drum’s oscillator components. |
| K3 · Pitch Env | Set the depth of the drum’s pitch sweep. |
| K1 · Pitch Decay | Set how long the pitch envelope lasts. |
| K2 · Freq Mod | Set how strongly the oscillators frequency-modulate one another. |

**Hand Clap**

| Control | What it does |
| --- | --- |
| How to use it | Hand Clap supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Claps | Set the number of bursts in a handclap. |
| K2 · Speed | Change the spacing between clap bursts. |
| K3 · Clap Decay | Set how long the clap bursts ring. |
| K1 · Mix | Balance the clap’s bursts with its tail. |
| K2 · Filter | Change the drum’s tonal filtering. |
| K3 · Nuance | Vary the character of the clap attack. |
| K1 · Size | Make the clap thicker or thinner. |
| K2 · Tail Tone | Change the brightness of the clap tail. |

**Closed Hat, Open Hat**

| Control | What it does |
| --- | --- |
| How to use it | Closed Hat supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Tone | Change the balance of high and low frequencies in this drum. |
| K2 · Sculpt | Reshape the metallic drum spectrum. |
| K3 · XMod | Set the amount of cross-modulation between oscillators. |
| K1 · Blend | Change the balance of the drum’s sound components. |
| K2 · Detune | Spread the tuning of the drum’s sound sources. |
| K3 · Amp Mod | Set the amount of amplitude modulation in the metal sound. |
| K1 · Error | Introduce grit or reduce the resolution of the 909-style sound. |
| K2 · Noise | Mix noise into the drum sound. |

</details>

<a id="controls-04"></a>

## Rim Shot through Low Tom, Mid Tom, High Tom, Conga

[![Foundry control assignments for Rim Shot, Crash, Ride, Low Tom, Mid Tom, High Tom, Conga](controls-04.webp)](controls-04.webp)

<details>
<summary>Read the image labels as text</summary>

**Rim Shot**

| Control | What it does |
| --- | --- |
| How to use it | Rim Shot supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Tone | Change the balance of high and low frequencies in this drum. |
| K2 · Body | Set the contribution of the rim’s resonant body. |
| K3 · Noise | Mix noise into the drum sound. |
| K1 · Freq Mod | Set how strongly the oscillators frequency-modulate one another. |
| K2 · Click | Change the level of the rim’s initial click. |
| K3 · O1 Tune | Tune rim resonator 1. |
| K1 · O2 Tune | Tune rim resonator 2. |
| K2 · O3 Tune | Tune rim resonator 3. |
| K3 · O1 Decay | Set the ringing time of rim resonator 1. |
| K1 · O2 Decay | Set the ringing time of rim resonator 2. |
| K2 · O3 Decay | Set the ringing time of rim resonator 3. |

**Crash, Ride**

| Control | What it does |
| --- | --- |
| How to use it | Crash supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Tone | Change the balance of high and low frequencies in this drum. |
| K2 · Sculpt | Reshape the metallic drum spectrum. |
| K3 · Filter | Change the drum’s tonal filtering. |
| K1 · Blend | Change the balance of the drum’s sound components. |
| K2 · Detune | Spread the tuning of the drum’s sound sources. |
| K3 · Amp Mod | Set the amount of amplitude modulation in the metal sound. |
| K1 · Error | Introduce grit or reduce the resolution of the 909-style sound. |
| K2 · Noise | Mix noise into the drum sound. |

**Low Tom, Mid Tom, High Tom, Conga**

| Control | What it does |
| --- | --- |
| How to use it | Low Tom supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Color | Set the strength of the tom or conga’s color component. |
| K2 · Color Tone | Set the tonal color of that component. |
| K3 · Color Decay | Set how long the color component rings. |
| K1 · Pitch Env | Set the depth of the drum’s pitch sweep. |
| K2 · Pitch Decay | Set how long the pitch envelope lasts. |
| K3 · Detune | Spread the tuning of the drum’s sound sources. |
| K1 · Osc Mix | Balance the drum’s oscillator components. |
| K2 · Shape | Change the waveform of the drum body. |
| K3 · Detail | Bring out the high-frequency detail of the drum. |
| K1 · Attack | Change the initial strike or click of the drum. |
| K2 · Tone | Change the balance of high and low frequencies in this drum. |

</details>

<a id="controls-05"></a>

## Cowbell through Claves, Maracas

[![Foundry control assignments for Cowbell, Claves, Maracas](controls-05.webp)](controls-05.webp)

<details>
<summary>Read the image labels as text</summary>

**Cowbell**

| Control | What it does |
| --- | --- |
| How to use it | Cowbell supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Detune | Spread the tuning of the drum’s sound sources. |
| K2 · Osc Mix | Balance the drum’s oscillator components. |
| K3 · XMod | Set the amount of cross-modulation between oscillators. |
| K1 · Ratio | Set the tuning ratio of the cowbell oscillators. |
| K2 · Noise | Mix noise into the drum sound. |
| K3 · Shape | Change the waveform of the drum body. |
| K1 · Unison | Add a transposed layer to the cowbell. |
| K2 · Tone | Change the balance of high and low frequencies in this drum. |

**Claves, Maracas**

| Control | What it does |
| --- | --- |
| How to use it | Claves supplies the pictured controls. Select the pad with the wheel, then use Minus or Plus to reach the displayed bank. |
| K1 · Attack | Change the initial strike or click of the drum. |
| K2 · Tone | Change the balance of high and low frequencies in this drum. |

</details>

[Back to the project README](../../../README.md)
