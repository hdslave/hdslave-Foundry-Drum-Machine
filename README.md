# hdslave Foundry

**MPC 0.8.1** lets you preview a WAV before assigning it to a drum. Select the drum on PANEL, press **Minus** once from the first bank and push the wheel. Press **Plus** on a file to preview it, then **push** to load. The [MPC guide](docs/control-guides/mpc/README.md#layer-a-wav-on-a-drum) covers blending, replacing and clearing files. The kit-wide Overlap switch and original control order from 0.8.0 are unchanged. Hardware testing is pending.

**SP-16 0.8.0-sp16.5** lets the step lights follow the drum you select on Foundry’s page in hosts with step focus.
[Tap a step key](docs/control-guides/sp16/README.md#follow-one-drum-on-the-step-keys) to add or remove that drum.
Close the page to see the whole kit again. DriftOS 0.0.8 and DriftMix 0.1.1 retain the whole-track view.

> **Work in progress.**

**A 16-voice 808 / 909 / 606 drum machine with TR-1000-style per-voice shaping as a CLAP plug-in for the Akai MPC Sample and SP-16.**

<table>
  <tr>
    <th width="34%">MPC Sample</th>
    <th width="66%">macOS and Windows · CLAP</th>
  </tr>
  <tr>
    <td align="center"><a href="docs/foundry-screen.webp"><img src="docs/mpc-loop.webp" alt="Foundry X0X Drum Works screen running in hdslaveOS"></a></td>
    <td align="center"><a href="mac-clap/assets/desktop-preview.webp"><img src="mac-clap/assets/desktop-loop.webp" alt="Foundry drum pads and voice controls during a drum pattern"></a></td>
  </tr>
</table>

## SP-16 touchscreen edition

[![Foundry for the SP-16 with the kit beside six bass drum controls](docs/sp16-loop.webp)](docs/control-guides/sp16/README.md)

The 780 × 285 editor keeps the sixteen pads in reach while you shape a drum, change its model or work on shared effects.
The editor opens in **SELECT**. Tap a pad or mixer cell to select a drum silently. Press the selector to hear it, or tap **SELECT** to enable **PLAY** for pad auditions.
The chrome face reacts to the drum and velocity of each strike. Every pad shows its model in the top right corner.
Touch anywhere on a silver card and drag **up or right** to increase the value, **down or left** to decrease it. The card stays selected until you lift your finger.
The same gesture works on each **MIX** cell and either **LIVE** readout. Drag the XY pad below the readouts to adjust both controls together.
For [live rolls](docs/control-guides/sp16/README.md#live-rolls-with-the-touchstrip), use **SCALE** and set the strip to **REPEAT**. DriftOS supplies the grid and rate changes. Independent rolls on multiple pads need DriftOS 0.0.6-alpha or newer.
In 0.8.0, each drum can also play [a WAV file from the stick](docs/control-guides/sp16/README.md#load-your-own-wav-files), layered with its synth sound or in place of it.
The SP-16 build shares the voice engine, twelve kits, 709 parameter IDs and state format with the other editions. It adds six parameters to each drum for that file, 805 in all. The other editions skip them when they open an SP-16 state.

[Install, pad mapping and controls](docs/control-guides/sp16/README.md) · [Build and verify the SP-16 ZIP](#build-for-sp-16)

**Downloads** · [MPC Sample 0.8.1](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/v0.8.1/hdslave-Foundry-MPC-Sample-v0.8.1.zip) · [SP-16 0.8.0-sp16.5](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/sp16-v0.8.0-sp16.5/Foundry-0.8.0-sp16.5-SP-16.zip)

**Desktop 0.7.3** · Mac [CLAP](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/desktop-v0.7.3/Foundry-0.7.3-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/desktop-v0.7.3/Foundry-0.7.3-Windows-x64-CLAP.zip)

## Annotated control guides

[MPC Sample](docs/control-guides/mpc/README.md)

[![Foundry on MPC Sample with callouts for its controls](docs/control-guides/mpc/overview.webp)](docs/control-guides/mpc/README.md)

> **Desktop CLAP version (macOS & Windows):** The desktop build uses the shared engine and puts all MPC screens on one interactive panel. See [**`mac-clap/`**](mac-clap/) (`cd mac-clap && ./install-macos.sh`). Releases in this repo carry the MPC Sample and SP-16 editions only for now, while the desktop builds are being finalized.

Built for the Akai MPC Sample running [Melodee](https://github.com/keremimo/melodee-sample) / [hdslaveOS](https://github.com/hdslave/hdslaveOS) (64-bit ARM Linux, Cortex-A55). Hosts list it as **hdslave Foundry** (id `com.hdslave.foundry`).

Every pad is a dedicated circuit-modelled drum voice (kick, snare, tom, rim, clap, hat, cymbal, cowbell, claves, maracas) switchable between **808**, **909**, and **606** models — with TR-1000-style analog and circuit-bent (8X/9X) controls, classic hardware-mod controls on the 606 kit (see [The 606 and its mods](#the-606-and-its-mods)), a shared per-voice chain (bend, drive, filter + envelope, amp attack/gate, sends), and per-note performance tools (probability, cycles, flam, sub-steps, nudge), plus reverb, delay, bus compression, and a dedicated kick-only **SC Key** sidechain output for hdslaveOS's master compressor.

Foundry has no internal sequencer — the host plays it directly from the MPC's pads as a kit (carrying the pad map Melodee expects), so Melodee's step sequencer, swing, note repeat, and MOTION drive every voice. Under **hdslaveOS**, it draws the animated **X0X Drum Works** screen with live pad feedback and a 2-second hit timeline.

## Donate

If you'd like to support the work on these plug-ins, you can donate at [ko-fi.com/hdslave](https://ko-fi.com/hdslave).

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](LICENSE.txt).

## The kit

Pads A01-A16 (MIDI notes 36-51), each a voice, from the bottom left along each row and up; **Key Map: GM** moves
them to General MIDI keys instead.

```
  A13 RD   A14 CL   A15 MA   A16 CG
  A09 LT   A10 MT   A11 HT   A12 CB
  A05 B2   A06 RS   A07 CY   A08 OH
  A01 BD   A02 SD   A03 CP   A04 CH
```

| Pad | Note | Voice | Type | Opens as | GM keys |
|---|---|---|---|---|---|
| A01 | 36 | BD Bass Drum | kick | 808 | 36 |
| A02 | 37 | SD Snare Drum | snare | 909 | 38, 40 |
| A03 | 38 | CP Hand Clap | clap | 808 | 39 |
| A04 | 39 | CH Closed Hat | hat | 808 | 42, 44 |
| A05 | 40 | B2 Bass Drum 2 | kick | 909 | 35 |
| A06 | 41 | RS Rim Shot | rim | 808 | 37 |
| A07 | 42 | CY Crash | cymbal | 808 | 49, 52, 55, 57 |
| A08 | 43 | OH Open Hat | hat | 808 | 46 |
| A09 | 44 | LT Low Tom | tom | 808 | 41, 43 |
| A10 | 45 | MT Mid Tom | tom | 808 | 45, 47 |
| A11 | 46 | HT High Tom | tom | 808 | 48, 50 |
| A12 | 47 | CB Cowbell | cowbell | 808 | 56 |
| A13 | 48 | RD Ride | cymbal | 909 | 51, 53, 59 |
| A14 | 49 | CL Claves | clave | 808 | 75, 76, 77 |
| A15 | 50 | MA Maracas | maraca | 808 | 70, 69 |
| A16 | 51 | CG Conga | tom | 808 | 62, 63, 64 |

0.6.0 moved the voices to these pads (before, A01-A16 ran BD, RS, SD, CP, LT, MT, HT, CH, OH, CY, RD, CB, CL, MA, CG,
B2): a pattern recorded on 0.5 or earlier plays other voices now. A saved project's voice settings are kept, as each
voice keeps its parameters.

### Pad banks

The embedded drum map tells hdslaveOS to play Foundry's track as drums: pads A01-A16 send notes 36-51 whatever the
track's octave, key or scale, and the pad names show on the Keys page. On Stage, − / + then move the pad **bank**: bank B
sends 52-67, C 68-83, D 84-99. Since 0.7.0, with **Key Map: Pads** and no Keys Voice, every bank plays the same sixteen
voices at the same sound: a note plays pad (note − 36) mod 16, so 52, 68 and 84 all play the Bass Drum, as do the
notes below 36 (20, 4). Foundry's voices have no pitch per key, so a bank does not transpose them (Tune does that).
Before 0.7.0 every note outside 36-51 was silent. Not yet run on the MPC.

**Keys Voice** (Off, or any voice) keeps its own meaning and wins over the banks: every note outside 36-51 plays that
voice transposed, note 60 being the voice at its own pitch (bank B, notes 52-67, is -8 to +7 semitones; bank C goes on
up). Set it to BD for an 808 bass line (the **808 Bass Keys** preset). **Key Map: GM** is for external MIDI and keeps
the General MIDI keys in the table above (52 is the Crash, 53 the Ride, and keys no list names stay silent); its Keys
Voice plays from 84 up, 96 being its pitch. On the MPC, GM makes pads A01-A16 play GM keys 36-51, not the pads' names.

**Ring prints.** Since 0.7.3 the MPC build tells the host how long the Delay and Reverb can ring after the last hit
(none while no voice sends to them), so hdslaveOS's Ring print waits for the next repeat instead of ending in the gap
before it. It is an upper bound, and endless only where the Tape delay's feedback feeds itself. A Ring print still
renders ten seconds of ringing at the most, and the reported tail does not change when Foundry sleeps. Not yet run on
the MPC.

**Pad lights.** Since 0.7.3, on a host with the screen SDK's `pads()` (hdslaveOS and Melodee 1.1), the sixteen pads
carry Foundry's own colours while its track is in view, a colour a family: the kick red, snare, clap and rim orange,
toms violet, hats light blue, cymbals blue, the rest green. The drum the panel shows is bright, the others dim, and the
host flares a pad as it is hit. With **Key Map: GM** or a **Keys Voice** each bank plays keys of its own, so the host
keeps its own lights. The colours are the **Drums** pad layout's: another layout, picked on the Keys page, plays
other notes under them. Not yet run on the MPC.

## X0X Drum Works screen

Foundry uses the Melodee 0.7 screen SDK for its X0X Drum Works panel on Edit and Stage PANEL. The sixteen pads light in playing order.
A kick pushes the chrome face forward, a snare offsets its blue outline, and the metal voices flare the rays.
The four lanes below show the last two seconds of strikes by velocity, including linked voices, flams and sub-steps.
One lane follows the selected pad and the others follow recent voices.

Turn the wheel to select a pad. Push to audition that drum, even when stopped. K1–K3 start on Level,
Tune and Decay. Minus and Plus cycle through the voice and kit controls and two Wave banks. On either
Wave bank, push to browse the drum’s WAV files. Turn to another drum to keep the same Wave controls.
From any other bank, changing pads returns to Level, Tune and Decay.
Hold Shift for the control guide. Host automation and pad hits leave the edit focus on the pad you selected.

## The models

Each model follows what is documented of that machine's circuits, and then was fitted to recordings of the machines
themselves: the lengths and levels of the kicks' and toms' first half-cycles, and the spectra and decay points of the
snares, hats, cymbals, claps, cowbell and maracas (see [Sources](#sources)). They are simplified to what is heard and
what the MPC's core affords. Voices a machine never had (a 909 or 606 cowbell, a 606 clap or rim) are new ones in
that model's character.

**808 style.** Bridged-T band passes struck by the trigger, answering in their cosine phase: at full swing the
moment they are struck (the snap), and a second hit adds to a ring still going.

- **Kick.** The centre glides down from about 3.5 times its pitch to 53 Hz over about 4 ms (the attack envelope's
  transistor and retrigger pulse), the first cycles louder. On each negative swing the leakage raises the centre by
  the swing's size and that half swings wider (the sigh), so a loud hit starts sharp and settles. Against the
  recordings, the first eight half-cycles' lengths match within a few per cent: 1.6, 4.1, 7.4, 8.3, 9.4 ms against
  1.7, 3.7, 7.0, 8.2, 9.4. Tone is the pot's low pass over the whole output.
- **Snare.** Two networks at 175 and 330 Hz. At the default Tone the second sits far under the first, as recorded,
  and Tone brings it up. Snappy is white noise through its own envelope, a high pass near 1.2 kHz and a low pass
  near 9 kHz; at full Snappy it rivals the body, as recorded.
- **Toms and conga.** One network each (about 90, 132 and 185 Hz, the conga 215 Hz), whose pitch rides on the ring,
  as the 808's diodes make it: a few per cent sharp while the ring is big, settling as it dies. Only the low tom has
  any pink noise (Color), and little.
- **Rim shot.** Networks at 455 and 1667 Hz through a short, saturating swing-type VCA, with a little noise high
  passed near 3 kHz (the strike's highs). **Claves:** one high-Q network at 2.45 kHz.
- **Clap.** Noise through a band near 1.1 kHz (Nuance narrows it) into two VCAs: the sawtooth envelope's bursts
  (three short, the last longer) and the reverb's envelope (about 0.37 s), then a high pass at 450 Hz.
- **Cowbell.** The 800 Hz oscillator over the 540 Hz one through a band near 900 Hz. Both are rectangles, high
  47.98 % of their cycle as the 808's Schmitt triggers run, which adds the even harmonics between the odd ones.
  An abrupt first fall, then a long quiet second stage (about 20 dB down, Decay).
- **Hats.** The six oscillators (205.3, 304.4, 369.6, 522.7, 540, 800 Hz, the same 47.98 % rectangles, free-running,
  mixed unequally) into the band near 7.6 kHz, then a swing-type VCA. Its clipping is the sizzle. Its diode lets go
  below a share of the envelope, so the closed hat holds then bends down to nothing at about 90 ms, and the open hat
  holds then drops. Then a high pass and the output's differentiator: the spectrum peaks at 8 kHz, as recorded.
- **Cymbal.** Three bands as on the 808: a bright, short top band (a third-order high pass ringing near 10.5 kHz)
  over a long tail from the 7.1 kHz band and a little of the 3.44 kHz band, through swing VCAs, differentiated.
  Tone sets the top band's share.
- **Maracas.** Noise high passed near 7 kHz (rolling off over 12 kHz), swelling over about 11 ms, then falling fast.

**909 style.** Oscillators reset by the hit, through shapers and envelopes.

- **Kick.** A triangle VCO shaped toward a sine, its negative half fuller than its positive, as recorded (Excite
  overdrives the shaper). Its pitch is swept down from about six times its pitch: on the machine Tune sets the sweep's
  time, 5 to 20 ms, here Body Decay. Settles at 53 Hz. The VCA's envelope holds before it falls. The attack is a
  pulse that merges with the first half-cycle, plus a burst of filtered noise.
- **Snare.** Two shaped VCOs near 230 and 320 Hz, each through its own envelope. Their noise goes through a low pass
  (Tone) into a high-passed band (Snappy) and an unfiltered share. It swells in over its first milliseconds (the
  recording's attack is the body) and rings on bright for about half a second.
- **Toms.** VCOs swept down by a pitch envelope.
- **Hats and cymbals.** The ROM voices' path. The metal and plenty of noise, steeply high passed (the cymbals keep a
  low-mid body near 500 Hz, as the recorded crash has), band-limited to the ROM's 13 kHz and falling over the sample's
  own length. Then read as 6-bit words at a 30 kHz clock that Tune moves (Error takes bits away), the words joined
  rather than held (the machine's staircase images are ultrasonic and its low pass takes them; held at the host's
  rate they would fold into the mids), the VCA (Decay) and the DAC's low pass (the ride's brighter). The crash's VCA
  envelope swells and holds before it falls, as recorded. The 909 plays recorded samples here; Foundry synthesizes
  the source.

**606 style.**

- **Kick.** Two networks: the body at 62 Hz with a lighter glide, and a higher, short one for the click (Attack its
  level).
- **Snare.** One main network near 205 Hz, a weak second, strong snappy noise, the whole high passed.
- **Toms.** Higher than the 808's (about 145 and 205 Hz), and the low tom's pitch falls further, about a quarter, as
  recorded.
- **Hats and cymbal.** Its own six oscillators (245, 306, 365, 415, 437, 619 Hz) through a band pass and a high pass
  in parallel, then a high pass. The closed hat decays plainly, as recorded; the open hat and the cymbal add a short
  burst over a long tail, and the open hat's VCA lets go below 30 % of its peak.

## Controls

Melodee lists them in rows of three: the kit's first, then each voice's block (each starts a row with its Level),
then the effects.

### The kit

| Control | Range | |
|---|---|---|
| Volume | -inf to +6 dB | after everything |
| Kit Tune | ±12 st | every voice |
| Kit Decay | ±100 % | every decay, ×0.35 to ×2.8 |
| Accent | 0 – 100 % | how much an accented hit lifts (the TR's accent level), times each voice's Accent |
| Accent Vel | 1 – 127 | a note at least this hard is accented |
| Choke Time | 1 – 200 ms | how fast a choked or gated voice fades (the TR-1000's MUTE DECAY) |
| Clip | Off / Soft / Limit | the TR-1000's master clip |
| Key Map | Pads / GM | see [Pad banks](#pad-banks) |
| Keys Voice | Off / a voice | see [Pad banks](#pad-banks) |
| Step | 1/8 … 1/32 with triplets | the step Sub-Step divides |
| Vel Curve | Soft / Linear / Hard | |
| Humanize | 0 – 100 % | each note up to 8 ms late and up to 25 % softer, its linked voices with it, the same for the same place in the song |

### Each voice

Every voice has Level, Tune (±24 st), Decay, its type's own controls (below), Model, Pan, Phase, and the shared
chain:

| Control | Range | |
|---|---|---|
| Phase | Normal / Inverse | the TR-1000's PHASE: the voice upside down, for layering against another |
| Bend Type, Bend, Bend Mix | 0 – 100 % | the TR-1000's Reformer (RFM TYP, RFM DEP, REFORMER): four characters in a row (fold, rectify, crush, decimate), Bend Type the place between them, Bend the depth, Bend Mix how much of it is heard |
| Drive | 0 – 100 % | |
| Flt Type, Cutoff, Reso | Off / LP / HP / BP, 20 Hz – 20 kHz | |
| Flt Env, Flt Decay | ±6 octaves, 5 ms – 2 s | the filter's envelope, from each hit |
| Attack Time | 0 – 100 ms | a fade in (from silence only, so a retrigger does not click) |
| Gate | Off, 5 ms – 2 s | the TR-1000's hold: the voice fades (Choke Time) this long after the hit |
| Vel Sens, Accent | 0 – 100 % | |
| Reverb, Delay | 0 – 100 % | sends |
| Duck | 0 – 100 % | how far the side chain (SC Source) pushes it down |
| Choke | Off / 1 – 4 | a voice cuts the others in its group; CH and OH are both in group 1. Hit on the same sample by separate notes, the group's voice that comes first in the Link list (BD, RS, SD … CH, OH …) plays and the others' hits on that sample are dropped: CH beats OH, as on the 808 and 909. Voices hit together never cut each other, so a note's linked layers all sound |
| Mute Decay | Kit, 1 – 200 ms | the TR-1000's MUTE DCY: how fast this voice fades when choked or gated; Kit uses Choke Time |
| Link | Off / a voice | also plays when that voice's pad plays (stack B2 under BD: the TR-1000's layers) |
| Nudge | 0 – 80 ms | later (the TR-1000's DELAY, 0 – 3840 samples at 48 kHz) |
| Prob | 0 – 100 % | how likely each hit plays; the same hits drop when the same part of the song plays again |
| Flam | Off, 1 – 60 ms | a grace hit at 45 % of the velocity, then the hit this much later |
| Sub-Step | 1, 2, 3, 4, 6, 8 | the hit split into this many across one Step at the host's tempo |
| Cycle | Every, n/2, n/3, n/4, n/8, 1st Only | plays in the nth of every m bars counted from the song's top (the TR-1000's step cycle, by bars); 1st Only: the first bar after Play. Stopped, it always plays |
| LFO Target, Wave, Rate, Depth | Tune, Decay, Cutoff, Level, Pan, Bend, Drive; sine, triangle, saw, square, random; 8 bars – 1/32 | in step with the song while it plays |

Melodee gives every note of a 128-frame block (about 2.7 ms) that block's first frame, so notes close together land on
one sample. 0.6.2 plays them as the machines would: a voice hit twice on one sample plays the louder hit once, the
accent counted (an accent and a ghost together keep the accent; before, the later hit replaced it on the voices that
set their level from the hit, and the resonators took both strikes), and the open hat no longer cuts a closed hat hit
with it. Hits on different samples (flams, sub-steps, Nudge) play as before. Humanize now moves a note's linked
voices with it; before, each drew its own lateness and softening, so a stacked kick could land up to 8 ms apart.

A voice hit again while it fades (choked, or past its Gate) starts from silence: its tail is gone, not back at full.
Since 0.6.7 the tail's last sample eases out under the new hit over about 2 ms instead of stepping to nothing, which
clicked when the voice has an Attack Time (the new hit rising from zero). A choke or the Gate after the new hit fades
that easing out with the rest of the voice.

### Each type's own

The TR-1000 names where it has the control; *new* where it does not.

| Type | Controls |
|---|---|
| Kick | Attack (808: how far the attack raises the centre; 909: the click's level, its ATTACK; 606: the click network's level), Tone (808: the TONE pot, a low pass over the output; 909 and 606: the click's brightness), Body Depth (808: the sigh's depth; 909: the sweep's depth, its TUNE, 9X P.AMOUNT; 8X BODY DEPTH), Body Decay (808: the glide's time, 1 – 10 ms; 909: the sweep's time, 4 – 34 ms, the machine's TUNE, 9X P.DECAY; 606: the glide and the click's length), Excite (the 8X EXCITE: odd harmonics; on the 909 it overdrives the shaper), [Punch, Snap Time and Asymmetry](#studio-kits) |
| Snare | Tone (808: the fundamental/harmonic balance; 909: the noise's low pass), Snappy, Snappy Decay, Detune, Osc Mix, Pitch Env, Pitch Decay, Freq Mod |
| Tom, Conga | Color, Color Tone, Color Decay, Pitch Env, Pitch Decay (*new* on toms), Detune, Osc Mix, Shape, Detail (the 9X tom's: its highs brought out), Attack (*new*: the stick's click), Tone (*new*: a low pass below 0, a high pass above) |
| Rim | Tone, Body, Noise, Freq Mod, Click (*new*), O1 – O3 Tune and O1 – O3 Decay (the 9X rim's: each network's pitch, an octave either way, and its ring, ×¼ to ×4; 50 % as it is; O3 is the 909 style's third) |
| Clap | Claps, Speed, Clap Decay, Mix, Filter, Nuance, Size (the 808's CLAP SIZE: thicker or thinner), Tail Tone (*new*) |
| Hat | Tone, Sculpt, XMod, Blend, Detune, Amp Mod, Error (909: bits below 6; 808 and 606: grit added), Noise (*new*) |
| Cymbal | Tone, Sculpt, Filter, Blend, Detune, Amp Mod, Error, Noise (*new*) |
| Cowbell | Detune, Osc Mix, XMod, Ratio, Noise, Shape, Unison (±12 st, 0 off), Tone (*new*) |
| Claves, Maracas | Attack, Tone (*new*) |

Decay (each voice's) runs over that model's range: for example the 808 kick 0.1 – 5 s to fall 60 dB (the bridged-T's
Q from about 2.3 to 84). The 808 hats' Decay sets the envelope their VCA lets go of: the closed hat lasts about 90 ms
at the default, the open hat about 300 ms.

### The effects

| Control | |
|---|---|
| Reverb Level, Time (0.3 – 12 s), Pre-Delay (0 – 200 ms), Tone, Low Cut (20 Hz – 1 kHz), Mod | eight lines in a feedback network, gently modulated |
| Delay Level, Time (1/32 – 1/2, triplets and dotted, at the host's tempo, up to 2.6 s), Feedback, Tone, Mode (Mono / Ping-Pong / Tape), Delay > Reverb | Tape's saturating loop runs away above about 88 % Feedback, as a tape echo does: it then echoes until turned down. A time changed while it echoes glides there; changed while it is silent (or the tempo while stopped), the next echo comes at the new time and pitch (0.6.2: before, it glided from the old one) |
| SC Source, SC Release | the side chain: see below |
| Comp, Comp Attack, Comp Release, Comp Mix, Comp Key | the bus compressor: Comp sets threshold and ratio together, with makeup |
| Analog Filter, Analog Reso, Analog Drive | the TR-1000's analog FX: one knob from a low pass (left) through off to a high pass (right), then drive |

## The kick into a compressor's side chain

**SC Source** (BD unless set otherwise) is the voice that keys the side chain, three ways:

1. **Duck**: each voice's Duck pushes it down by that much each time the source hits, back over SC Release.
2. **Comp Key: SC Source**: the bus compressor's detector hears the source voice alone instead of the mix, so the
   kick pumps the whole kit through the compressor (no makeup gain in this mode: it only ducks).
3. **The SC Key output**: a second stereo output port carrying the source voice alone, for a host's compressor
   side-chain input.

The key is the voice before its Level, so a kick turned down to -inf in the mix still keys (a "ghost kick").

In Melodee: the master COMPRESSOR's Sidechain is keyed by a track (or one pad of a sample kit). In
[hdslaveOS](https://github.com/hdslave/hdslaveOS) (its `hdslave` branch), a Foundry track as the key is heard through
its SC Key port: the SC Source voice alone, the kick by default, so the mix ducks under the kick and not under every
drum (the COMPRESSOR page names the key, for example "6 SC Foundry"). Stock Melodee keys from the whole track, every
Foundry voice; there, use Foundry's own Duck or Comp Key for kick pumping, or a second Foundry on its own track
playing only the kick.

## The 606 and its mods

The stock 606 has a level knob per voice and a global accent; the popular hardware mods add tune, decay, snappy and
tone controls and a stronger accent. Foundry's 606 models have all of those (Tune, Decay, Snappy, Tone, Accent, and
the hats' decays apart), and the **606 Mods** preset dials them in: tuned and longer drums, more snap, a harder
accent, a little drive and crush.

## Presets

Melodee lists all twelve factory kits on the plug-in's PRESETS page. A preset sets every control. Foundry opens with the original **Default** kit.
**808 Kit**, **909 Kit** and **606 Kit** keep their original sound. Choose a kit marked **Alt** for the alternate tuning.

| Preset | What it is |
|---|---|
| Default | The kit as it opens: 808 drums, a 909 snare and ride, a 909 second kick |
| 808 Kit | Every voice 808, the kick longer, the toms single-toned, B2 a long boom |
| 909 Kit | Every voice 909: the kick with attack and sweep, a snappy snare, swept toms, gritty hats |
| 606 Kit | Every voice 606, as it comes |
| 606 Mods | The 606 with the classic mods dialled in |
| Bent 808 | 808 with the Reformer-style bends, cross-modulated metal and excited kick |
| Techno 909 | 909 with the kick keying the ducking, the bus compressor, delay and reverb sends, analog drive |
| 808 Bass Keys | 808 with the kick as the Keys voice: a bass line on bank B and up |
| Big Room | 909 with a gated, reverbed snare, swept toms in the reverb, a longer reverb |
| Studio 808 Alt | A longer kick, higher snare body, tight closed hat and longer open hat |
| Studio 909 Alt | A faster kick release, bright ringing snare and a lower, closer-spaced tom set |
| Studio 606 Alt | A softer kick click, snare with more body, less treble and a much longer open hat |

### Alternate kits

Each alternate kit starts with the corresponding original kit. Dry recordings guided the kick,
snare, hats, cymbal and toms, plus the 808 and 909 claps. The other voices keep their original
settings. All voices are synthesized.

Both kick pads have three extra controls. **Punch** shifts the balance toward the initial
strike on the 808 and 606. On the 909 it reduces the hold at the start of the volume envelope.
**Snap Time** changes the length of the 808 attack boost, the 909 pulse and noise, or the 606
click without changing the glide time. **Asymmetry** makes the negative half of each cycle
stronger relative to the positive half. All three default to zero when loading older projects.

A fit to 251 individual hits used median decay times, pitch, energy by band and the kicks'
first half-cycles. The recordings span multiple hardware settings, so these are three
specific voicings. Here are example results from single notes at velocity 0.91 through the
48 kHz MPC build. The decay figure uses the end of the last 5 ms window within 20 dB of the
loudest window. The snare centroid weights frequency by power over the first 341 ms.

| Measurement | Original kit | Alternate kit | Reference median |
|---|---:|---:|---:|
| 808 kick decay | 255 ms | 335 ms | 330 ms |
| 909 kick decay | 255 ms | 135 ms | 140 ms |
| 606 snare centroid | 5,061 Hz | 2,799 Hz | 2,845 Hz |

These kits still need listening and timing checks on hardware.

## The TR-8S's and TR-1000's drum parameters

Every sound parameter the TR-1000 gives its analog and ACB (8X, 9X) generators and its 606 models is here, by the
names in the table below; the TR-8S's analog-modelled tones have a subset of them (Tune, Decay, BD Attack, SD
Snappy, Tom Color). Effects, sends and routing are left to the host.

| TR-1000 (and TR-8S) | Foundry |
|---|---|
| TUNE, COARSE (every generator) | Tune, ±24 st |
| DECAY; OSC DCY (snares); TAIL DCY (clap) | Decay |
| PHASE; DELAY (0 – 3840 samples) | Phase; Nudge |
| MUTE TRG; MUTE DCY (808 OH) | Choke; Mute Decay |
| 808 BD TONE, 8X BD ATTACK, 909 and 9X BD ATTACK, 606 BD ATTACK | Kick Attack (and Tone, the 808's TONE pot) |
| 8X BD BODY DEP, BODY DCY, EXCITE; 909 BD TUNE, 9X P. AMOUNT, P. DECAY, DRIVE | Kick Body Depth, Body Decay, Excite |
| RFM TYP, REFORMER, RFM DEP (8X BD, SD, toms) | Bend Type, Bend Mix, Bend |
| SD TONE, SNAPPY, SNPY DCY, DETUNE, OSC MIX, P.ENV, P. DECAY, FREQ MOD | Snare Tone, Snappy, Snappy Decay, Detune, Osc Mix, Pitch Env, Pitch Decay, Freq Mod |
| Tom COLOR, COLR TON, COLR DCY, DETUNE, OSC MIX, DETAIL, SHAPE | Tom Color, Color Tone, Color Decay, Detune, Osc Mix, Detail, Shape |
| RS TONE, BODY, NOISE, FREQ MOD, O1 – O3 TUNE, O1 – O3 DECAY | Rim Tone, Body, Noise, Freq Mod, O1 – O3 Tune, O1 – O3 Decay |
| HC CLP SIZE, TAIL LVL, FILTER, CLAPS, SPEED, MIX, CLAP DCY | Clap Size, Mix, Filter, Claps, Speed, Clap Decay |
| CH/OH TONE, SCULPT, XMOD, BLEND, DETUNE, AMP MOD; 9X ERROR | Hat Tone, Sculpt, XMod, Blend, Detune, Amp Mod, Error |
| Crash TONE, SCULPT, FILTER, BLEND, DETUNE, AMP MOD | Cymbal Tone, Sculpt, Filter, Blend, Detune, Amp Mod |
| CB DETUNE, UNISON, OSC MIX, XMOD, NOISE, RATIO, SHAPE | Cowbell Detune, Unison, Osc Mix, XMod, Noise, Ratio, Shape |
| Maracas ATTACK; claves and congas TUNE, DECAY | Maracas Attack; Tune, Decay |
| MODEL (TR-8, TR-08, 8 LONG, TR-09, ATTACK, LOW; LOW/MID/HIGH/FULL) | Model (808 / 909 / 606); the variants are reached with Decay, Attack and Tune |

## Where it differs from the TR-1000, and what is left out

- Hits come from the host: there is no step sequencer, pattern memory, song mode, MOTION or snapshots here (Melodee
  has its own). The TR-1000's step features are applied to notes instead: Prob, Flam, Sub-Step and Nudge per voice;
  Cycle counts bars; Nudge only delays (going early would need latency).
- Per-voice compressors and the eighteen instrument effect types are not there (Bend, Drive, the filter and the bus
  compressor cover the commonest); nor the sampler, PCM, FM and virtual analog engines; nor individual outputs (only
  the SC Key port).
- Layers: the TR-1000's layer tracks (two generators on BD, SD, LT, HT) are done with Link: any voice can sound with
  another's pad.
- The models follow the documented circuits but are not circuit simulations: each is the few parts that make its
  sound (see [Sources](#sources), and the estimates listed there). The 909's hats and cymbals are samples in the
  machine; here they are synthesized and then put through its 6-bit, 30 kHz path.

## Sources

The models were built from the documents below, then fitted to multisampled recordings of a TR-606, a TR-808 and a
TR-909. What was measured:

- **Kicks and toms:** their first half-cycles' lengths and levels, which give the pitch glides, the sighs and the
  asymmetries.
- **Snares, hats, cymbals, claps, cowbell and maracas:** third-octave spectra early and late, and the times to fall
  6, 12, 20, 30 and 40 dB.

Where a recording and a document disagree, the recording won: the 808 snare is at 175/330 Hz, as later 808s are after
Roland's capacitor change, not at the 1981 chart's 238/476 Hz.

- K. J. Werner, J. S. Abel, J. O. Smith III: *A Physically-Informed, Circuit-Bendable, Digital Model of the Roland
  TR-808 Bass Drum Circuit*, DAFx-14. Gives the bridged-T and its Decay feedback, the 1 ms trigger, the raised
  centre for the first milliseconds, the amplitude-driven sigh on the negative swing, and the Tone low pass.
- K. J. Werner, J. S. Abel, J. O. Smith: *The TR-808 Cymbal: a Physically-Informed, Circuit-Bendable, Digital
  Model*, ICMC-SMC 2014. Gives the six oscillators, the 3.44 and 7.1 kHz bands, the three bands and their
  envelopes, the swing-type VCAs' clipping and diode, the high passes, the Tone stage, and the differentiating
  output.
- Roland TR-808 service notes (circuit description and design changes, 1981):
  - the accent's 4–14 V trigger;
  - the kick's doubled frequency for 4 ms;
  - the snare's two networks, its Tone and Snappy, and the later capacitor values;
  - the toms' diode pitch fall, and pink noise on the low tom only;
  - the clap's two VCAs;
  - the cowbell's RC two-stage decay;
  - the hats sharing the cymbal's upper band.
- The 808 kick's pitch in measured samples, a median of 49.5 Hz (arXiv 2502.07524). The recordings used here sit
  at 53 Hz; 808s differ by their parts' tolerances.
- Gordon Reid, *Synth Secrets* (Sound On Sound, 2002), on bass drums, snares, cymbals and cowbells: the 909 kick
  and snare block diagrams, the 909 cymbals' 30 kHz ROM clock.
- Electric Druid on the Boss DR-110, a close 606 relative: its metal bands and decay times.
- The TR-606's six hat oscillator tunings and its two-network kick, as published by others.

Still estimates:

- the 909 toms' pitches;
- the 909 style's metal oscillators (the 909 plays samples; its source here is synthesized and only its spectrum
  and decay were matched);
- the swing VCAs' drive and where their diodes let go (fitted to the decay points, not measured from the circuit);
- the 606 style's mid tom and conga (the 606 has neither).

## Audio checks

Version 0.7.1 uses one engine for MPC Sample, SP-16, macOS and Windows. The desktop edition retains its own panel,
MIDI Learn data and original 36–51 pad range when Keys Voice is off. Parameter IDs, preset keys, factory gains and
saved state formats are unchanged. Supported sample rates are 8–768 kHz.

A ringing voice filter and Bend's DC blocker now decay after the source stops. Short 606 open hats retain their burst
and short 909 kicks retain the output coupling tail. Master Volume ramps for 2 ms when changed during playback.
Changes to the master filter crossfade for 2 ms. Multiple writes at one sample use the last setting.
Reversing the fade reuses both filter histories. A third setting waits for the current fade to finish.
The first 1% of voice and master Drive now approaches dry audio smoothly. Higher settings keep their
original curve. A more accurate oscillator radius prevents some high-pitched kicks and rims from
growing louder during long releases at high sample rates.

Delay advances both channels when changing modes. Reverb fades
internally with its return turned down. The master clipper still permits intersample peaks over 0 dBTP. Allow
headroom when mixing or converting the output.

The 41 checks in `tests/audio_checks.h` run through the CLAP entry on every target. They include short releases,
muted effects, tom retriggers with different block sizes, a dense roll, note IDs, panic, reset and a transport jump. They also exercise filter reversals, Drive near
zero and decays at 192 and 768 kHz. Nine checks vary each extra kick control at a retrigger across all three models.
The stand-alone command is `fingerprint PLUGIN.clap --audio`. Use `audio_test` for the desktop builds.

In 0.7.1, of the 94 reference renders on each ARM target, 69 retain their earlier hashes, including all 48 voice/model cases.
The 25 intentional changes in 0.7.1 are as follows.

- `preset-bent-808`, `chain-0` through `chain-3` and `random-0` through `random-15` include the newly audible processing tails.
- `lfos` also exercises Bend crossing zero, which now clears its held value and DC state.
- `effects-0` through `effects-2` reach the new sample-accurate effect sleep boundary.

The subsequent Drive correction changes two of those same renders again. In `lfos`, modulation crosses
the first 1% of Drive. In `random-13`, a voice starts inside that range. All nine factory preset renders
and all 48 individual voice/model renders keep their previous hashes in this pass.

## Cost on MPC Sample

For MPC 0.8.1, Callgrind counted 581,640 in `worst`, 102,217 in `typical` and 1,682 in `stopped` per 128-frame block. These workloads run without an active file preview. The mixer handles a complete 16-sample control period in one fixed-length loop per bus. Events still split a period at the exact sample. These instruction counts cover one second at 48 kHz (`tools/bench.sh 1`). A longer run can include a different mix of notes and rests. Timing on hardware remains unmeasured.

Instructions a 128-frame block takes, from `tools/bench.sh` (callgrind, its default 4-second runs; the
beat's per-block average depends on the run's length, so the duration is part of the figure):

| Case | Instructions | Share of one A55 core at 1 instruction a cycle |
|---|---|---|
| All sixteen voices on every 1/16 with long decays, every effect, the compressor, analog filter and drive | about 580,600 | 12.1 % |
| A beat (kick, snare, hats, clap) with reverb, delay and the compressor | about 129,300 | 2.7 % |
| Stopped | about 1,600 | 0.03 % |

A voice costs nothing once it has died away, and the reverb and delay sleep while they have nothing to play. The
hats' six oscillators are worked out four at a time on the NEON unit while XMod is at 0 (their default). A
voice's shared chain costs nothing while none of it is on, and a send at zero is skipped. The
knobs that move between hits are worked out every 16 samples; the resonators that retune every sample (the kick's
glide and sigh, the toms' diodes) use a short Taylor series instead of full sines. The real share on the MPC depends on how many
instructions the A55 retires a cycle on this code; Melodee's plug-in load figure shows it.

## Build for SP-16

Build `0.8.0-sp16.5` targets [sp16plugins 0.2](https://github.com/PimpMySP16/sp16plugins) with both versions of the screen extension.
Use the GCC 11 SP-16 toolchain image with QEMU and the glibc 2.13 sysroot. The build tools use libpng for the artwork and
FreeType (via `pkg-config`) for the bundled Barlow fonts. Both run during the build. The plug-in draws from packed glyphs,
panel strips and dial samples in the binary. In an arm64 Linux container,
`make -j2 sp16` builds the unit binary. The following commands also run the ARM tests, build the separate Linux ARM64 preview
and package the unit binary with the guide and licences. Adjust the SDK checkout and Docker context for your machine.

```sh
sdk="$HOME/src/sp16plugins"
DOCKER_CONTEXT=colima FOUNDRY_IMAGE=sp16-toolchain:gcc11-egl ./build.sh -j2 sp16-test sp16-neon-parity sp16-preview
tools/package-sp16.sh "$sdk" build/Foundry-sp16.clap build/Foundry-0.8.0-sp16.5-SP-16.zip
```

The contents of the ZIP, `Foundry.clap` and the `Foundry` folder with the guide and licences, are dragged into the stick's
`Plugins` folder. The desktop preview uses
`build/preview/data/driftos/Plugins/Foundry.clap` in its own data directory. The MPC build stays at `build/Foundry.clap`.

### SP-16 audio and cost

On ARMv7, the audio callback checks for round-to-nearest with flush-to-zero. Under those settings NEON
runs the paired 909 tom oscillators, advances independent metal phases, modulates four reverb lines at a time
and mixes four samples per bus. A one-frame interval uses the four lanes for the left, right, reverb and delay
buses. Short tails use scalar math. Cross-modulated metal oscillators remain in order and the band-limited
edges use full division. The plug-in leaves the host's floating-point controls alone.

On the SP-16, repeated hits reuse filter and envelope coefficients while the circuit, sample rate and
decay settings stay the same. Each strike still sets its own pitch and velocity and excites the resonators.
Static controls can skip a tick once their gain ramps have finished. Filters, ducking and active LFOs keep
their normal updates. Metal oscillators skip edge corrections only where both corrections are zero.

On ARMv7, the hats and cymbals also share an oscillator bank when their model and spread agree.
A decay edit leaves unrelated circuit filters in place. Voice automation stays in order, and the engine
can render through edits up to the next control tick, pending strike, other event or end of the block.

On the SP-16 a bit per voice tracks active tails and linked pads, in voice order. Repeated hits can
reuse the last pitch and settled mix controls. Hats and cymbals share one rendering routine. For
50% duty waves, a folded phase test locates the flat parts of the wave. Both edges still use the
full band-limiting calculation. The 808 model retains its 47.98% duty cycle.

Version `0.7.1-sp16.6` caches choke groups and checks whether a hit needs the full scheduling
path. Ordinary notes still enter the same queue. A ducked voice with otherwise fixed controls
can update just the mix. For a settled stereo pair, four-sample NEON operations share one source
load between channels. All editions now track active voices in voice order and keep updating
moving filter envelopes even when the rest of the controls are steady.

Version `0.7.1-sp16.7` specializes the 909 metal oscillators' duty test: the 909 loop calls
an oscillator bank compiled for 0.5 duty instead of testing each oscillator's duty every
sample. The 808 and 606 loops are untouched, and other editions compile the same code
as before.

Version `0.7.1-sp16.8` gives the delay a lean tap reader for its steady awake state: once
the line's history is fully valid, both taps read directly instead of testing each against
the valid reach every sample. Scenes with the delay asleep run the same instructions as before.

Version `0.7.1-sp16.9` gives the shaper a drive-only fast path: a driven voice with bend,
filter, attack, gate and fade all off runs one lean loop instead of six per-sample tests.
It also skips engine updates for exact param repeats: the host-side value still publishes,
but the engine already runs those bits.

Version `0.7.1-sp16.10` outlines the 909 toms' shapeless loop: VCO toms without waveshape
run one lean loop instead of testing the model and the shape every sample. Other editions
keep the shared loop bit for bit (the outline fuses differently on the MPC backend).

Version `0.7.1-sp16.11` outlines the ping-pong delay loop (mode 1, the default): delay with
two taps runs one lean loop instead of testing the mode three times every sample. Other
editions keep the shared loop bit for bit.

Version `0.7.1-sp16.12` outlines the 909 snare: VCO snares run one lean loop instead of
testing the model three times every sample. Other editions keep the shared loop bit for bit.

Version `0.7.1-sp16.13` outlines the 909 rim: three-network rims run one lean loop instead of
testing the model three times every sample. Other editions keep the shared loop bit for bit.

Version `0.7.1-sp16.14` outlines the 909 maraca: ringing-band maracas run one lean loop
instead of testing the model every sample. Other editions keep the shared loop bit for bit.

With GCC 11, Cortex-A9 QEMU and 64-frame callbacks at 44.1 kHz, retriggering all 16 pads twice
12 samples apart in Techno 909 peaked at **314,982 guest instructions**, down from 315,641 in
`0.7.1-sp16.13`. On a longer passage with 64 double retriggers the peak fell from 322,293 to
321,733. No measured callback used more instructions; maraca-less callbacks matched to the
instruction.

The model uses separate warm 32 KiB four-way LRU caches with 32-byte lines. Each pair shows two
guest stack layouts for block 128. The dense test hits all pads once on that block, after two prior
strikes. Its peak over 145 measured callbacks fell from 297,395 to 296,727 guest instructions
(block 128 itself measured 296,649).

| Block 128 | sp16.13 dense | sp16.14 dense | sp16.13 double | sp16.14 double |
| --- | ---: | ---: | ---: | ---: |
| Guest instructions | 297,317 | 296,649 | 315,641 | 314,982 |
| Distinct data lines | 745 / 744 | 747 / 746 | 766 / 765 | 768 / 767 |
| L1 data misses | 357 / 357 | 362 / 361 | 402 / 401 | 398 / 398 |
| L1 instruction misses | 269 / 269 | 240 / 240 | 540 / 540 | 464 / 464 |

Across the eight cached scenes, distinct data lines rose by two or three (the outline's frame).
Data misses rose by up to 9 on three scenes and fell by up to 32 on five; instruction misses
fell by up to 76 on five scenes and rose slightly on three.
All 28 peaks and means improve or match except two scenes (+1.6 max), and all scene audio
hashes held bit for bit, including under the non-flush floating-point path.
The first simultaneous 16-pad strike peaked at 626,499, down from 627,167. On six-second patterns
for all nine factory kits, means fell slightly with byte-identical stereo audio and unchanged
peaks. Timing and listening on a physical SP-16 are pending.

Version `0.7.1-sp16.15` fixes three rare cases on the host side. None of them changes the sound.
- A step lock or an encoder can write a knob while you drag it on the screen. If that write lands
  in the same audio block as the drag, the host keeps the host's value. Before, the host could keep
  the dragged value while Foundry played the other one.
- Pads no longer flash old hits as new after the host resets the plug-in.
- A pad tapped just as the host puts a quiet plug-in to sleep now plays when it wakes.

Build `0.7.2-sp16.2` keeps the phase comparisons for toms, hats, cymbals and reverb
in NEON lanes. The 808 oscillator checks the falling edge first. Moving only the reverb
or delay return updates the gain directly when the effect was configured in the same
audio mode.

With GCC 11 and Cortex-A9 QEMU at 44.1 kHz and 64 frames, the Techno 909 double
strike used **8.2% fewer guest instructions at peak** than `0.7.2-sp16.1`.
The test restrikes all 16 pads 12 samples after the first hit. Across 64 such follow-up
hits in a longer passage, the peak fell from 319,427 to 293,867.
Every mix and side-chain hash matched in 49 scenes, including all 12 kits.

Across 57,638 measured callbacks, total guest instructions fell 6.44%.
Both the mean and peak fell in 46 scenes. Idle, bypass and the single kick held steady.
Some individual callbacks in six kit patterns cost more. The 5,815 increases
were at most 256 instructions each.

| Scene | sp16.1 mean / peak | sp16.2 mean / peak |
| --- | ---: | ---: |
| 16 pads | 275,315.6 / 294,424 | 249,763.6 / 268,872 |
| Double strike | 275,323.4 / 312,686 | 249,771.4 / 287,130 |
| Two hits 7 samples apart | 275,662.5 / 314,129 | 250,110.5 / 288,573 |
| Double strike from silence | 127,136.5 / 642,498 | 115,682.2 / 616,939 |
| Unchanged kit tune every sample | 275,397.0 / 306,145 | 249,845.0 / 280,593 |
| Bent 808 pattern | 88,961.3 / 201,465 | 88,241.1 / 199,413 |
| Both return levels moving every sample for one block | 131,227.5 / 2,115,936 | 103,140.3 / 208,480 |

The highest two-callback total moved from return automation to the first double strike
from silence. Within each scene the largest adjacent pair fell or stayed the same.
Each entry is the largest sum of guest instructions over two consecutive calls in that scene.

| Scene | sp16.1 worst pair | sp16.2 worst pair |
| --- | ---: | ---: |
| Double strike from silence | 924,180 | 873,069 |
| Double strike with voices already active | 594,187 | 543,079 |
| Two hits 7 samples apart | 595,572 | 544,464 |
| Passage with 64 double strikes | 600,866 | 549,754 |
| Both return levels moving | 2,234,316 | 311,824 |

The 12 kit patterns and the longer passage each had lower 99th and 99.9th percentiles.
For the passage, the 99th percentile fell from 311,951 to 286,391 guest instructions
across 3,374 calls. Each of the 64 follow-up calls took fewer instructions. Twelve of the
second strikes landed in the next callback.

The return automation test moves both faders for 64 frames in Big Room. Its peak shows
the cost of that burst. The average includes the surrounding callbacks with steady settings.

The model warms both 32 KiB four-way L1 caches over blocks 48–127, then measures block 128.
Each pair shows the short and long guest stack layouts. The line size is 32 bytes.
All four working sets fit within 1,024 distinct data lines, so the lower bound from
capacity alone is zero fills.

| Block 128 | sp16.1 dense | sp16.2 dense | sp16.1 double | sp16.2 double |
| --- | ---: | ---: | ---: | ---: |
| Guest instructions | 294,346 | 268,794 | 312,686 | 287,130 |
| Distinct data lines | 775 / 776 | 769 / 770 | 796 / 797 | 790 / 791 |
| L1 data misses | 387 / 386 | 374 / 375 | 428 / 427 | 415 / 416 |
| L1 instruction misses | 248 | 231 | 491 | 440 |

These counts cover the plug-in's processing call. Timing and listening on a physical SP-16
remain open.

#### First strikes in 0.7.2-sp16.3

The ARMv7 build prepares the kit's circuit coefficients and level gains at activation.
It uses a temporary voice so the first pad still starts with the same oscillator phases,
noise and envelope state. Edits invalidate the affected values. After a clear, the reverb
writes its pre-delay and advances its clocks without reading the empty feedback network.
It resumes full processing before a tap can reach the first input.

These are Cortex-A9 QEMU guest instructions at 44.1 kHz, 64 frames, in DriftOS audio
mode. The Techno 909 kit has OH Choke off. After 128 silent blocks, the first strike
lands on frame 8,192. The double strike repeats all 16 pads 12 samples later, in the
same block. The next block contains no new notes.

| Strike | Build | First block | Next block | Sum |
| --- | --- | ---: | ---: | ---: |
| Four pads | sp16.2 | 222,726 | 116,418 | 339,144 |
| Four pads | sp16.3 | 91,193 | 80,710 | 171,903 |
| All 16 pads | sp16.2 | 598,715 | 256,000 | 854,715 |
| All 16 pads | sp16.3 | 241,067 | 220,292 | 461,359 |
| All 16 twice | sp16.2 | 616,939 | 256,130 | 873,069 |
| All 16 twice | sp16.3 | 259,111 | 220,422 | 479,533 |

The first two blocks of the double strike used **45.1% fewer guest instructions**.
The most expensive adjacent pair in that scene now starts at block 139 and totals
504,483. Every one of the 57,638 measured calls in the 49 scenes took fewer instructions
than its counterpart in sp16.2. All mix and side-chain hashes matched. The highest
remaining pair was 620,330 with simultaneous decay edits and a full strike.
The 64-strike passage peaked at 289,477 per call, down from 293,867. Both the 99th
and 99.9th percentiles fell in the passage and in each of the 12 kit patterns.

The same L1 model gives the following counts on the short and long stack layouts.
The second block of the cold double strike incurs 50 more instruction misses. The two
blocks together fall from 1,681 to 1,220 instruction misses.

| Block | Build | Instructions | Distinct data lines | L1 data misses | L1 instruction misses |
| --- | --- | ---: | ---: | ---: | ---: |
| Cold double, 128 | sp16.2 | 616,939 | 955 / 957 | 930 / 932 | 1,619 |
| Cold double, 128 | sp16.3 | 259,111 | 720 / 722 | 662 / 662 | 1,108 |
| Cold double, 129 | sp16.2 | 256,130 | 579 / 579 | 149 / 148 | 62 |
| Cold double, 129 | sp16.3 | 220,422 | 459 / 459 | 56 / 56 | 112 |
| Active 16 pads, 128 | sp16.2 | 268,794 | 769 / 770 | 374 / 375 | 231 |
| Active 16 pads, 128 | sp16.3 | 264,615 | 753 / 754 | 373 / 374 | 238 |
| Active double, 128 | sp16.2 | 287,130 | 790 / 791 | 415 / 416 | 440 |
| Active double, 128 | sp16.3 | 282,736 | 774 / 775 | 401 / 402 | 359 |

The callback counts exclude activation. A separate run with flush-to-zero off at
activation and on for audio measured the tradeoff. Activation rose from 813,316 to
1,155,890 guest instructions. A reset immediately before the double strike rose
from 296,189 to 298,687. Even after that reset the first two audio blocks fell
from 873,106 to 543,762. Physical SP-16 timing and listening remain open.

The ARMv7 binaries used for the comparisons have these SHA-256 digests.

| Build | SHA-256 |
| --- | --- |
| `0.7.1-sp16.1` | `0e1462a905a7ead336d87abde6c8164d399c49a7b77dd191f763b40d8dcd90e6` |
| `0.7.1-sp16.2` | `cecfd15971530d6dc0e455ba0f2f9892eb3fab17b97fdedfecad8f0641e4658b` |
| `0.7.1-sp16.3` | `27682c6d43a8da242f28ad23d95c755cf7263eaee8e590b8be86c18e5fa2d407` |
| `0.7.1-sp16.4` | `93bd7551bcac8ca5e66240b58214869313769bde5cc08633b81a3b672abe3d07` |
| `0.7.1-sp16.5` | `0bda75f8e5f906fa1782d2cfe27b4f56837692f6b6630b2d585b27a3fdac5090` |
| `0.7.1-sp16.6` | `02e938855002eefd34e521bcfe2a1cb5c1a3196564e1754e849a2d8cd8becde0` |
| `0.7.1-sp16.7` | `7a2f9c125dbe9ef438a482413b4a1550af3ea2f24c7c8de642be6db1f4742e5a` |
| `0.7.1-sp16.8` | `16ac5566567132b1a1e782f10201b5ada0a5d6320754ff8e3131bb562f4cafef` |
| `0.7.1-sp16.9` | `eba3bfb97fc889b5f63769d9bae07133d40b19bc3843b1287396c4fd5debaaef` |
| `0.7.1-sp16.10` | `0930c3629667a1cebac6062bd2e76598adf3fc697c8540ae1fe7f207e51ecf04` |
| `0.7.1-sp16.11` | `a59513df338f1151896b845bb5c49eaa5afca26aa2dbd0da71860ceb67684573` |
| `0.7.1-sp16.12` | `b7d37731d8e7e528d9b801cf89bdad212dd9c8ff501f38531faa1ca68fc6cbbc` |
| `0.7.1-sp16.13` | `a890e968250248419cf8d95b42e6d7aeed3b67cc476f8b614df6c560285c0670` |
| `0.7.1-sp16.14` | `b662817497664e540936c3a8e56fef82d4e22a12b6ef92a0fd378e71a1521059` |
| `0.7.1-sp16.15` | `5391f1ffbc52629de486c8b09cdf345246b61eafa3fb0d4230279194da896f14` |
| `0.7.2-sp16.1` | `9da0bec4b6878142f52877348c1f0b57f0a83b0cf515b319ed2694441195059d` |
| `0.7.2-sp16.2` | `cafca4b64326ffcbd42613a7cac573d08930daf186147e8faadac3978e154097` |
| `0.7.2-sp16.3` | `7737b17818b07eef213eb919853887e39477392849bf15ae656508b73498ddc9` |
| `0.7.2-sp16.4` | `1cea13759e565b2addea7b39ff38ae954c4b70fd2fd6a1480f4361ecc38423a9` |
| `0.8.0-sp16.1` | `b7e57482a5ab966f05f0b98283bf99a41c6cb95985539c67b22e7e9bdc6df8b3` |
| `0.8.0-sp16.2` | `a5698abdeaca54fc989423a248a599f93fa8df57dd1aae6b40dea2ac66bb84e9` |
| `0.8.0-sp16.3` | `744d35846252c7ae07bb14f0e888ff0568a7b716d2597bdc920defed14566f6c` |
| `0.8.0-sp16.4` | `e7f52adf4186a4bc91000561d229812459437d3a13829db26a05035de326f5ca` |
| `0.8.0-sp16.5` | `d411e0ee223ad7c11325577a1359d7dd5faae48b6f3fc2b5076eb0e21085c89d` |

#### Independent drum tails in 0.7.2-sp16.4

On the SP-16 build, a drum struck again while its previous hit is still sounding
keeps both. Each of the sixteen drums keeps its own attack voice and a shared
pool of sixteen tail slots carries the earlier hit. With Choke off, a kick no
longer cuts its own tail, and nothing cuts a different drum's tail. A choke
group still cuts the other drums in its group, note-specific and track-wide
chokes still stop their hits, and the flam and sub-step rolls of one trigger
keep their original retriggering. The desktop and MPC Sample builds do not
compile the extra voices and keep their sound unchanged.

The policy change moves the sound of every repeated hit on the SP-16, so all
97 standard and 106 DriftOS audio renders were regenerated from this build.
The non-NEON ARM build matches the NEON build for all 106 renders. The host
tests also check that a retriggered kick, a snare sounding beside it, a
note-id cut and the factory hat choke behave as before.

These are Cortex-A9 QEMU guest instructions per 64-frame process call at
44.1 kHz, in DriftOS audio mode. Each scene runs one second; the counts are
the mean and peak over the measured callbacks. `sp16.3` is the released
build; `sp16.4` is this build.

| Scene | sp16.3 mean / peak | sp16.4 mean / peak |
| --- | ---: | ---: |
| Single 16-pad strike after silence | 110,131.8 / 252,840 | 110,410.7 / 253,440 |
| Four cold pads | 49,566.0 / 113,227 | 49,826.4 / 113,783 |
| Two 16-pad strikes 12 samples apart after silence | 110,108.2 / 259,111 | 185,750.6 / 424,597 |
| Repeated 16-pad strikes | 245,800.3 / 264,693 | 400,928.7 / 475,672 |
| Repeated 16-pad strikes with a 12-sample double | 245,806.6 / 282,736 | 402,133.0 / 523,648 |
| Two kicks 186 ms apart | 10,425.2 / 15,349 | 13,316.9 / 23,591 |

A single strike per drum creates no tails and its mix hash is unchanged.
Repeated-hit scenes pay for the additional tail voices: the dense scenes
peak around 524,000 guest instructions, up from about 283,000. Physical SP-16
timing and listening remain pending.

#### WAV files on the drums in 0.8.0-sp16.1

A drum without a file sounds as it did: none of the 97 standard and 106 DriftOS renders moved, and
the twelve factory kits saved by 0.7.2-sp16.4 play the same samples in both builds. The desktop and
MPC Sample builds do not compile the feature and are the same bytes with and without it.

These are Cortex-A9 QEMU guest instructions per 64-frame process call at 44.1 kHz, in DriftOS audio
mode, over 344 callbacks. The files are 1.5 seconds of noise on each of the sixteen drums.

| Scene | 0.7.2-sp16.4 mean / peak | 0.8.0-sp16.1 mean / peak |
| --- | ---: | ---: |
| Silent, no files | 1,454.0 / 1,454 | 1,472.0 / 1,472 |
| Four-drum beat, no files | 59,469.7 / 86,091 | 59,189.4 / 85,311 |
| One 16-pad strike, no files | 124,424.8 / 187,450 | 124,208.7 / 187,311 |
| 16 pads every 62 ms, no files | 316,081.7 / 359,553 | 315,517.6 / 359,453 |
| Four-drum beat, files alone | | 19,182.6 / 30,289 |
| One 16-pad strike, files alone | | 44,618.5 / 64,118 |
| 16 pads every 62 ms, files alone | | 92,883.3 / 130,274 |
| 16 pads every 62 ms, files alone and tuned | | 130,168.6 / 167,970 |
| 16 pads every 62 ms, tuned files over the synth | | 382,663.1 / 435,343 |

A file on its own costs less than the circuit it replaces. Layered with the circuit it adds about a
fifth to the densest scene. The counts leave out reading a file, which happens on the host's main
thread. Physical SP-16 timing, load times and listening remain pending.

#### Cheaper drums in 0.8.0-sp16.2

The same sound for less work: none of the 97 standard and 106 DriftOS renders moved, and 64 random patches play the same
samples as in 0.8.0-sp16.1. Controls, presets, saved states and the panel are as they were. The MPC Sample build
is the same file as before, and the desktop engine compiles to the same code on macOS.

The drum circuits, their filters, drive and bends, the mix, the reverb, the delay, the master section and the WAV player
render four samples at a time. These loops run while the audio thread rounds to nearest and flushes subnormals, as
DriftOS's does, for runs of four samples or more. The plain loops still play shorter runs and every other mode.

These are Cortex-A9 QEMU guest instructions per 64-frame process call at 44.1 kHz, in DriftOS audio mode.

| Scene | 0.8.0-sp16.1 mean / peak | 0.8.0-sp16.2 mean / peak | 0.8.0-sp16.3 mean / peak |
| --- | ---: | ---: | ---: |
| Silent | 1,655.0 / 1,655 | 1,704.0 / 1,704 | 1,719.0 / 1,719 |
| Four-drum beat | 152,886.6 / 180,747 | 81,342.0 / 98,634 | 80,677.7 / 98,348 |
| One 16-pad strike after silence | 110,474.2 / 253,548 | 61,863.0 / 149,322 | 61,553.2 / 149,453 |
| Repeated 16-pad strikes | 401,056.7 / 476,601 | 223,509.1 / 272,199 | 222,753.0 / 271,784 |
| Repeated 16-pad strikes with a 12-sample double | 402,257.2 / 525,493 | 225,501.9 / 308,608 | 224,660.0 / 308,097 |
| 808 kit, every drum at its longest | 332,879.0 / 500,291 | 195,607.7 / 286,600 | 195,612.3 / 286,521 |
| 909 kit, every drum at its longest | 348,062.9 / 463,263 | 205,302.8 / 281,599 | 205,179.9 / 281,462 |
| 606 kit, every drum at its longest | 313,814.1 / 479,717 | 189,160.6 / 281,560 | 188,968.6 / 281,272 |
| 909 kit with drive and pitch modulation (original test) | 452,654.1 / 617,827 | 249,332.8 / 357,390 | 229,137.7 / 330,455 |
| Reverb and delay ringing | 69,997.0 / 89,475 | 39,484.0 / 52,348 | 38,842.0 / 52,091 |
| A WAV file under all sixteen drums | 359,583.7 / 509,576 | 225,771.8 / 326,118 | 221,075.1 / 321,075 |
| Repeated strikes in 7-sample pieces | 401,068.4 / 478,302 | 223,520.9 / 273,900 | 222,764.7 / 273,484 |
| Strikes with reverb and delay, one callback cut into single samples | 123,655.0 / 297,088 | 70,017.2 / 297,449 | 68,213.4 / 124,939 |

The original 909 test set Drive and the pitch LFO on all 16 drums. It requested `Filter`, a circuit control
on three drums only. To enable the voice filter on every drum, use `Flt Type` on each one.

In `0.8.0-sp16.3`, the WAVE page clears notices immediately on touch/selector, stops disabled keys from flashing, and avoids re-reading a corrupt neighbour while stepping past a missing file. Voice edits on strike ticks and return-fader automation ramps coalesce up to the next tick or strike, control invalidation narrows to control-affecting parameters with filter-only and tune-LFO fast paths, `tom909`/`tomRing` split (skipping dead second-oscillator sines with exact signed zeros), `Reverb::block` splits FDN writeback without stack staging, and `WaveVoice::play` is outlined with constant-gain and steady-tick fast paths. All 97 standard renders, 106 DriftOS renders, 64 random patches and 170 non-NEON parity renders match unchanged, and the MPC Sample build is byte-identical.

Physical SP-16 timing and listening remain pending.

#### Kit automation in 0.8.0-sp16.4

Moving Kit Tune or Kit Decay between strikes keeps the drums rendering together up to the next strike or control tick.
A pitch LFO can keep running alongside a filter envelope without recalculating a settled mix. The master stage writes
complete groups of four samples straight to the output. The first WAV load can be retried if the host is still catching
up on edits.

These are Cortex-A9 QEMU guest instructions per 64-frame call at 44.1 kHz in DriftOS audio mode. In the two kit
automation tests, a single block has edits on every sample after the first, with extra hits at offsets 7 and 51.
The filtered 909 test sets **Flt Type** to **LP**, Drive to 60% and the LFO to Tune at 50% depth on every drum.

| Scene | 0.8.0-sp16.3 mean / peak | 0.8.0-sp16.4 mean / peak |
| --- | ---: | ---: |
| Silent | 1,719.0 / 1,719 | 1,534.0 / 1,534 |
| Four-drum beat | 80,677.7 / 98,348 | 80,161.0 / 97,887 |
| Repeated 16-pad strikes | 222,753.0 / 271,784 | 221,753.5 / 270,851 |
| Repeated strikes with a 12-sample double | 224,660.0 / 308,097 | 223,664.0 / 307,181 |
| Kit Tune every sample in the strike block | 232,532.2 / 1,560,061 | 223,146.1 / 341,144 |
| Kit Decay every sample in the strike block | 233,213.4 / 1,626,812 | 224,054.9 / 440,677 |
| 909 with drive, low-pass filter and pitch LFO on all drums | 306,013.9 / 425,042 | 276,953.5 / 387,460 |
| A WAV file under all sixteen drums | 221,075.1 / 321,075 | 220,114.7 / 320,302 |
| Reverb and delay levels moving together | 68,213.4 / 124,939 | 67,689.9 / 124,042 |

The stereo and side-chain hashes matched in all 151 comparisons. The cache model counted more misses with both effects
returns moving. Physical SP-16 timing and listening remain pending.

#### Drum selection in 0.8.0-sp16.5

Foundry now builds the key sets at compile time. The ARM host test compares them with the engine across
all 16 drums, both key maps, 17 Keys Voice settings and 128 notes. It also checks that changing drums
during playback leaves the sounding kit alone.

On Cortex-A9 QEMU, reading the selected drum after a pad change averaged 80 guest instructions, down
from 1,598.5 in the first step-focus build (`e099716`). Repeated reads averaged 80, down from 87.
The comparison selected each pad in both maps with Keys Voice off and queried it eight times.
All 256 results matched. These counts cover only the host's query. Physical response time is unmeasured.

#### SP-16 regression tests

`make sp16-test` checks all 97 normal ARM renders and runs seven targeted checks with
DriftOS's rounding and flush settings.

1. Nine block lengths with repeated strikes, model changes, modulation and automation.
2. Live circuit edits, pitch changes and mix ramps at 7, 37 and 64 frames.
3. Edits around delayed strikes and control ticks at 1, 7, 16, 37, 64 and 128 frames.
4. At those same sizes, layer routing, choke tails, retriggering and waking from silence.
5. At seven block sizes, leaving and re-entering the plain hit path, with a stopped probability
   draw, live choke edits and duck ramps.
6. Cold double strikes with and without live edits to a voice and the reverb at 1, 7, 37, 64 and
   128 frames. The 37-frame case includes a reset.
7. Kit Tune and Kit Decay on every frame, with delayed strikes, volume ramps, pitch modulation and a moving
   filter envelope, at ten block sizes from 1 to 128. Guards check all four output channels for writes past the block.

The normal ARM tests run without flush-to-zero, so they exercise the scalar path.
`make sp16-test` also runs `make sp16-driftos-check`. It compares the complete mix and
side-chain fingerprint list with [106 renders](tests/fingerprint-sp16-driftos.txt)
in DriftOS audio mode, including ungrouped retriggers with overlapping tails. The extra nine renders
cover repeated automation at five block sizes and a high-pitch sweep at 1, 7, 37 and
64 frames. The sweep switches models and reverb modulation while both return levels move.
A missing render, non-finite sample or mismatch between the two key channels fails the test.

`make sp16-test` also runs `make sp16-patches-check`: 64 random patches, with any control anywhere in its
range and moved while the drums play, at five block sizes and six sample rates. Each has to play the samples
that [0.8.0-sp16.1 plays](tests/fingerprint-sp16-patches.txt).

`make sp16-neon-parity` also builds the plug-in without NEON and compares all 106 renders and the 64
patches under the same floating-point settings. Both builds must match the fingerprints.

### SP-16 artwork and validation

The [SP-16 wordmark](assets/sp16/foundry.svg) is drawn with paths. The build packs its [320 × 40 PNG](assets/sp16/foundry.png) into the plug-in. After editing the SVG, regenerate the PNG with Node and Sharp using the command below. Ordinary builds use the included PNG directly.

```sh
node -e "require('sharp')('assets/sp16/foundry.svg').flatten({background:'#0c1318'}).removeAlpha().resize(320,40).png().toFile('assets/sp16/foundry.png')"
```

The ARM tests check four-way drags across all 188 encoder pages, 96 mixer cells and eight LIVE readouts. They also exercise four XY pairs, interrupted gestures, preset changes and note choking.
Rendering tests check panel margins, card colours and incremental redraws at the edges of the XY pad. They write panel captures
and `Foundry-demo.wav` under `build/sp16/`. The WAV file tests make a stick in a temporary folder and check the sound of
every format, the hand-over while the drums play, saved states with missing files, the WAVE page by touch and selector, and the host's
sample menu that LOAD opens. They also check that a first load can be retried when the host accepts edits again.
`make sp16-sanitize` runs all of these under AddressSanitizer and UBSan, and `make sanitize` gives the file reader cut and
damaged files. The ARMv7-A build keeps its 97 default-mode hashes in
`tests/fingerprint-sp16.txt` and its 106 DriftOS hashes in `tests/fingerprint-sp16-driftos.txt`. The MPC has its own reference hashes. See [Audio checks](#audio-checks) for the changes in 0.7.1.

For the independent [conformance checker](https://github.com/PimpMySP16/sp16plugins/tree/main/conformance), mount that SDK at
`/sdk` and this repository at `/work` in the toolchain container. Run from `/work` after making the ZIP.

```sh
cmake -S /sdk -B build/check-arm -DCMAKE_BUILD_TYPE=Release -DSP16PLUGINS_BUILD_TEMPLATE=OFF \
  -DCMAKE_TOOLCHAIN_FILE=/sdk/template/cmake/sp16plugins-unit.cmake
cmake --build build/check-arm --target sp16plugins-check -j2
check=build/check-arm/conformance/sp16plugins-check
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot "$check" --unit -j 2 build/Foundry-sp16.clap
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot "$check" --zip build/Foundry-0.8.0-sp16.5-SP-16.zip
```

Software checks cover the ARM binary and DriftOS host integration. Physical SP-16 touch response and CPU load remain untested.

## Build and test on MPC Sample

Needs Docker with a Linux arm64 context (Melodee's `colima-melodee` and its `melodee-builder` image by default).

```sh
./build.sh          # build/Foundry.clap, then the tests (tests/host.cpp), the sound's fingerprint and demo renders build/demo-*.wav
./build.sh bench    # build/bench
tools/bench.sh      # instruction counts (Melodee's melodee-profiler image)
./build.sh sanitize # the tests and every fingerprint scenario under AddressSanitizer and UBSan
```

The tests load the plug-in through the CLAP API and check:

- description, ports (the mix and SC Key), note names and the drum map Melodee reads (each pad's voice);
- every parameter's range, text both ways and default, and each voice's block starting a row;
- state save and load (and a state from another version); the presets as preset discovery lists them, each playing;
- every voice in every model sounding, starting on its frame, bounded and ending;
- the recorded character: the 808 kick's short first lobe, its sigh (louder sighs more) and its settled 53 Hz;
  the 909 kick's sweep; the 808 snare's 175 Hz with its 331 Hz far under (Tone bringing it up) and the rim shot's
  455/1667 Hz; the 808 tom's falling pitch; the 808
  hats' energy above 6 kHz; the clap's four bursts 9 ms apart; the 909 metal's held words;
- velocity, accent, choke groups and the host's choke (a voice hit again inside its fade, choked or gated, with no
  step in its output, and choked again 1 ms on, by the host or CC 120 or with its own Mute Decay, with no step larger
  than a choke of the tail alone); hits on one sample (the louder once on the 909 and 808 kicks,
  the closed hat whole and the open one dropped, linked layers in one group both sounding); a voice switched to
  another model carrying nothing over;
- the TR-1000's generator controls: Phase (the voice exactly inverted), Bend Mix (0 the dry voice), Mute Decay, an
  80 ms Nudge, the rim's O1 – O3 Tune and Decay, the toms' Detail, Attack and Tone;
- Prob (the same twice), Cycle, 1st Only, Flam, Sub-Step, Nudge, Humanize, Link, and a linked layer humanized with
  its note;
- the Keys voice's pitch, Tune, Kit Tune, the GM map (every key from 0 to 127: only the keys the table names
  play, so key 0 is silent), MIDI notes;
- the side chain three ways; the reverb, ping-pong delay, analog filter, compressor and Limit; the delay's time
  turned while it sleeps (its next echo on time and at pitch, nothing from before it went quiet); the reported tail,
  never shorter than the delay and reverb measure, none when nothing is sent, and the host told when it changes;
- the same output whatever the block size (1, 37, 128, 4096 frames, settings and notes on the first frame too);
- every voice ending when its sound does, whatever was played before (the toms' and conga's unheard second network,
  a Model switched between hits, the 909 rim's last network); pitches far past the design range (the Keys voice at
  its top) staying stable; a choke from the host reaching linked voices, and key -1 every voice; Cycle on downbeats
  placed on the nearest frame; the Tape delay at its longest; the 909 kick's coupling the same at 192 kHz;
- finite, bounded output at 36 random and extreme settings at 44.1, 48 and 96 kHz.

`tests/fingerprint.cpp` then renders 97 fixed scenarios (each preset, each voice in each model, the shared chain,
the performance controls, the GM map, the pad banks, the LFOs, the effects and side chain, knobs moving, other block sizes and
rates, stop and a jump, random patches) and hashes every output sample's bits against `tests/fingerprint.txt`: work
meant to keep the sound, such as a speed-up, must leave every hash as it is. A change meant to change the sound
updates them with `make fingerprint-update` (inside the build image). The hashes hold for Melodee's build image and
these compiler flags.

## Install on MPC Sample

Copy `build/Foundry.clap` to `Melodee/Plugins/hdslave/hdslave Foundry.clap` on the card, then pick it on an
empty track: Stage, Plugin, hdslave, hdslave Foundry. Its pads become the kit. It needs only libc and libm (glibc 2.35 or
older).

Copy `assets/picker.png` beside it as `hdslave Foundry.png`: hdslaveOS 1.1 shows it in the Plug-ins picker. Other hosts
ignore it.

Since 0.7.0 every pad bank (52-99, and the notes below 36) plays the same sixteen voices. Since 0.6.5 it uses the official screen extension on MPC and in the desktop wrapper. hdslaveOS reads the embedded
A01–A16 drum map and can use Foundry’s second stereo output, SC Key, for the master compressor.
Physical MPC testing is pending.
