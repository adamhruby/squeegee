# Squeegee DualSense for VCV Rack

Part of the [Squeegee](../README.md) plugin for VCV Rack 2.

The DualSense is the PlayStation 5 controller. It has two sticks, two pressure-sensitive
triggers that can also push back, seventeen buttons, a touchpad, a motion sensor, two rumble
motors and a lightbar. Most of its life is spent steering small people through large
explosions, which, given the hardware, is a little like using a cathedral organ to keep the
door open.

Four modules in the Squeegee plugin read it directly over USB or Bluetooth, with no MIDI
bridge or helper app, and turn all of it into CV. Any control can also be mapped to any knob in the patch.

<p align="center"><img src="dualsense/overview.png" width="100%" alt="All four modules side by side"></p>
<p align="center"><em>All four modules in their default colours.</em></p>

| Module | Width | Job |
|---|---|---|
| **Squeegee DualSense** | 30 HP | Reads the controller. CV for sticks, triggers and touchpad. Maps controls to parameters. Can turn the touchpad into a mouse. |
| **Squeegee DualSense Gates** | 18 HP | A gate or trigger for every button and for one- and two-finger touch. |
| **Squeegee DualSense Feedback** | 18 HP | Sends things back: trigger resistance, rumble, lightbar, player LEDs, Mute LED. |
| **Squeegee DualSense Gyro** | 18 HP | Motion as CV: tilt, twist, shake, spin, movement. With a clutch. |

The first module works alone. The other three are expanders and sit next to it.

### Quick start

1. Install **Squeegee** from the VCV Library and connect the controller by USB-C cable.
2. Add **Squeegee DualSense** to the patch. The display at the bottom left shows the battery level.
3. Patch **LX** into something and move the left stick.
4. Right-click a stick or button, choose **Map to a parameter...**, then click a knob on another
   module.
5. When it starts to feel too easy, right-click the panel and add an expander.

Or open [demo/Squeegee_DualSense-Demo.vcv](../demo/Squeegee_DualSense-Demo.vcv): a small synth and drum kit played
from the controller, built from VCV Fundamental modules, with the instructions on the panels.

---

## Contents

1. [Connecting](#1-connecting)
2. [Squeegee DualSense](#2-squeegee-dualsense)
3. [Mapping](#3-mapping)
4. [The touchpad](#4-the-touchpad)
5. [Squeegee DualSense Gates](#5-squeegee-dualsense-gates)
6. [Squeegee DualSense Feedback](#6-squeegee-dualsense-feedback)
7. [Squeegee DualSense Gyro](#7-squeegee-dualsense-gyro)
8. [Jacks: range and invert](#8-jacks-range-and-invert)
9. [Panel colours](#9-panel-colours)
10. [The controller as a sound card](#10-the-controller-as-a-sound-card)
11. [Patch recipes](#11-patch-recipes)
12. [Troubleshooting](#12-troubleshooting)
13. [Credits](#13-credits)

---

## 1. Connecting

| | USB | Bluetooth |
|---|---|---|
| How | Any USB-C cable that carries data | Pair like any gamepad: hold **Create** + **PS** until the lightbar flashes |
| Touchpad and motion | Yes | Yes, once the module has asked for the full report |
| Audio (section 10) | Yes | No |

Bluetooth has had fewer hours of real-world prodding. If it misbehaves, try the cable first.

The module takes the first controller it finds and stores its serial number in the patch, so
it finds the same one next time.

### The connection display

<p align="center"><img src="dualsense/dualsense-display.png" width="200" alt="The connection display"></p>
<p align="center"><em>As seen in the module browser. In a patch it shows the real controller.</em></p>

| The display says | Meaning |
|---|---|
| `DualSense USB` / `DualSense Bluetooth`, battery, serial | All well. The battery line also says when it's charging. |
| `No controller – connect USB or Bluetooth` | Nothing found. |
| `waiting for data` | Connected, saying hello. Takes about half a second. |
| `short report: no touchpad` | A Bluetooth controller still sending its basic report. Reconnect it. |

**Click the display** to pick a controller: every DualSense the computer knows about, marked
USB or Bluetooth, plus **Automatic (first found)**. Two controllers, two Squeegee DualSense modules,
each following its own.

### Platform notes

**macOS.** macOS regards the **PS button** as its own and opens Launchpad or the Games app
with it. The module reads PS as well but can't stop the system reacting. Map it last, or not
at all.

**Windows.** Nothing to install.

**Linux.** Out of the box, only root may read `/dev/hidraw*`. If Steam is installed
(`steam-devices`), the right rule is already there. If not, create
`/etc/udev/rules.d/70-dualsense.rules`:

```
# DualSense (USB, Bluetooth) and DualSense Edge
KERNEL=="hidraw*", ATTRS{idVendor}=="054c", ATTRS{idProduct}=="0ce6", MODE="0660", TAG+="uaccess"
KERNEL=="hidraw*", KERNELS=="*054C:0CE6*", MODE="0660", TAG+="uaccess"
KERNEL=="hidraw*", ATTRS{idVendor}=="054c", ATTRS{idProduct}=="0df2", MODE="0660", TAG+="uaccess"
KERNEL=="hidraw*", KERNELS=="*054C:0DF2*", MODE="0660", TAG+="uaccess"
```

Then run `sudo udevadm control --reload-rules && sudo udevadm trigger` and plug the controller
in again. If it still won't open, the reason is in `log.txt` in Rack's user folder.

The modules don't take the controller for themselves. Games and Rack's own gamepad driver can
read it at the same time.

---

## 2. Squeegee DualSense

<p align="center"><img src="dualsense/dualsense.png" width="675" alt="The Squeegee DualSense module"></p>
<p align="center"><em>The panel is the controller. Each jack sits where its control is.</em></p>

### The panel

| Part | What it does |
|---|---|
| **LX, LY, RX, RY** | Stick outputs. Drag a stick on the panel with the mouse; it springs back when released. |
| **L2, R2** | Trigger sliders, each with its output. |
| **1FX, 1FY, 2FX, 2FY** | Touchpad outputs. Drag on the panel's touchpad to play it. See [section 4](#4-the-touchpad). |
| **Buttons** | All 16 buttons plus the touchpad CLICK. Clicking one on screen is the same as pressing it. |
| **MAP** | Quick mapping. See [section 3](#3-mapping). |
| **Left display** | Connection and battery. Click to choose a controller. |
| **Right display** | The last control you touched: value, absolute or relative, inverted or not, mapped to what. Click it to open that control's menu. |

### CV outputs

| Control | Travel | Default range |
|---|---|---|
| Sticks, X and Y | −1 … +1, up and right positive | −5 to +5 V |
| L2, R2 | 0 … 1 | 0 to 10 V |
| Touchpad 1F and 2F, X and Y | −1 … +1, up and right positive | 0 to 10 V |

The full travel always covers the full range, so a stick at rest gives 0 V at ±5 V and 5 V at
0–10 V.

Right-click the panel → **CV output range** to change the default for the whole module:

* **0 to 10 V, sticks −5 to +5 V** (the default)
* 0 to 10 V
* −5 to +5 V
* 0 to +5 V
* 0 to +1 V
* −1 to +1 V

A single jack can have its own range from its own right-click menu. **Set every output to the
module default** clears the individual choices.

### How the controls behave

**Sticks.** In the middle of each stick is a small round **dead zone** where nothing happens.
It exists because a stick left to itself wanders a fraction of a millimetre in some direction
and reports this as news. Module menu → **Stick dead zone**: 0, 4, **8** (default), 12 or 16 %.
Outside it the stick still reaches the full range.

**Triggers** go from 0 (released) to 1 (squeezed to the end).

**Buttons** are on or off; the face buttons ignore pressure, however hard you press. Each
button is **Momentary** (on while held) or **Toggle** (on with one press, off with the next). Right-click a button to choose, or use **Set all to
Momentary** / **Set all to Toggle** in the module menu.

**Smoothing.** The controller reports about 250 times a second. **Smooth CV outputs** and
**Smooth mapped targets** in the module menu, both on by default, take care of the remaining
steps.

### The module menu

<p align="center"><img src="dualsense/menu-module.png" width="300" alt="The Squeegee DualSense module menu"></p>
<p align="center"><em>Rack's own items first. The module's own items start at the expanders.</em></p>

| Item | Does |
|---|---|
| **Add Gates / Feedback / Gyro expander** | Puts the expander next to the module, in matching colours. Greyed out with "attached" when one is already there. |
| **Background, Foreground** | Panel colours ([section 9](#9-panel-colours)). |
| **Stick dead zone** | 0–16 %, default 8 %. |
| **Smooth mapped targets** | On by default. |
| **Smooth CV outputs** | On by default. |
| **CV output range** | Default range for all outputs. |
| **Show mapping squares on this panel** | The small blue squares on mapped controls. |
| **Set all to Momentary / Toggle** | All buttons at once. |
| **Clear all mappings** | Removes every mapping. Rack's undo can't bring them back. |

---

## 3. Mapping

Any stick axis, trigger, button, touchpad axis or touch gate can take hold of any parameter of
any module. Mapping runs alongside the CV outputs, so a control can do both.

### By right-click

<p align="center"><img src="dualsense/menu-button.png" width="280" alt="The right-click menu of the Cross button"></p>

1. Right-click the control on the panel.
2. Choose **Map to a parameter...**. Sticks and the touchpad have one submenu per axis, plus the
   touch gates.
3. Click the target knob, slider or button on another module.

The control's menu now shows **Mapped to** *parameter (module)*, with **Remap to another
parameter...** and **Unmap**.

### By MAP

<p align="center"><img src="dualsense/dualsense-map.png" width="440" alt="The MAP button and the right-hand display"></p>
<p align="center"><em>MAP and the right display, which explains each step as you go.</em></p>

1. Press **MAP**.
2. Move or press the control, on the controller or on the panel. For a stick or the touchpad,
   the module takes the axis you moved most, provided it moved at least a fifth of its travel.
3. Click the target parameter.

Pressing MAP again, or the same button again, cancels. While MAP waits, the lightbar flashes,
if Squeegee DualSense Feedback is in the row.

For the **Touch 1F** or **Touch 2F** gate: press MAP, **tap** the touchpad with one or two
fingers and lift them. A finger that slides more than a fifth of the pad picks a touch axis
instead.

### How mapped controls behave

* **They write only when they move.** Leave the controller alone and the target knob is
  yours again with the mouse.
* **Blue squares** mark mapped controls. On a stick, bottom right is X and bottom left is Y.
  The touchpad has six along its lower edge: 1FX, 1FY, 2FX, 2FY, Touch 1F, Touch 2F. They can be
  hidden in the module menu.

### Absolute, relative, invert

Every axis has these in its right-click menu:

| Mode | For | Behaviour |
|---|---|---|
| **Absolute** (default) | everything | Position is value. Let go of a stick and the knob returns to the centre with it. |
| **Relative (deflection moves the value)** | sticks | The further you push, the faster the value moves. Full deflection crosses the whole range in 2 seconds. Let go and the value stays. |
| **Relative (finger movement moves the value)** | touchpad | Like a laptop trackpad. One slide across the whole pad covers the whole range. Lifting and landing elsewhere changes nothing. |
| **Invert** | everything | Reverses the mapping. The output jack has its own, separate *Invert output* ([section 8](#8-jacks-range-and-invert)). |

Triggers are absolute only.

---

## 4. The touchpad

<p align="center"><img src="dualsense/dualsense-touchpad.png" width="320" alt="The touchpad on the Squeegee DualSense panel"></p>

The touchpad can be two things: a pair of XY controllers, or Rack's mouse. Right-click it on
the panel → **Use touchpad as** to choose.

### As CV

| Gesture | Outputs | Gate |
|---|---|---|
| One finger (1F) | **1FX**, **1FY** | Touch 1F |
| Two fingers (2F) | **2FX**, **2FY**, the point halfway between the fingers | Touch 2F |

The rules, in the order the module applies them:

1. A first finger waits **30 ms** in case a second is on its way, so a two-finger touch never
   starts with a blip on 1F.
2. A second finger ends the one-finger touch. The 1F outputs keep their last value.
3. 1F starts again only when every finger has left the pad.
4. After the fingers lift, all outputs stay where they were. The touchpad remembers.

Up and right are positive. **CLICK** is the pad's physical click: a button like the others,
mappable, momentary or toggle, with its own jack on Squeegee DualSense Gates.

### Cursor mode

<p align="center"><img src="dualsense/menu-touchpad.png" width="560" alt="The touchpad menu with Use touchpad as open"></p>

| Option | Touchpad is |
|---|---|
| **CV (default)** | CV, as above |
| **Cursor mode** | Rack's mouse |
| **Cursor mode while a button is held** | The mouse while you hold a chosen button, CV otherwise |

| In Cursor mode you | Rack gets |
|---|---|
| Slide one finger | The pointer moves. Faster strokes travel further. |
| Click with one finger | Left click |
| Click with two fingers | Right click |
| Click and slide | Drag: knobs, modules, cables |
| Slide two fingers without clicking | Scroll |

**Pointer speed** in the same menu: Slow, Normal, Fast.

Cursor mode talks to Rack only, and only while Rack is the window in front. It needs no system
permissions. Meanwhile the touch outputs and CLICK keep still, so a trip to the module browser
doesn't take the filter cutoff with it.

### Cursor mode on a button

1. Choose **Cursor mode while a button is held**.
2. Pick the button in **Cursor mode button**. Default: **Create**. Picking one also switches
   the mode on.
3. Hold the button to drive the mouse. Release it to play.

The chosen button is reserved: it fires no gate and moves no mapped parameter. Create is the
default because hardly anyone maps it. Release it halfway through a click and Rack gets the
release too, so no cable stays stuck to the pointer.

---

## 5. Squeegee DualSense Gates

<p align="center"><img src="dualsense/gates.png" width="405" alt="The Squeegee DualSense Gates module"></p>
<p align="center"><em>Laid out like the controller.</em></p>

Squeegee DualSense Gates sits **directly next to** Squeegee DualSense, on either side.
**Add Gates expander** in the Squeegee DualSense menu puts it there.

19 outputs:

* **L1, Touch 1F, Click, Touch 2F, R1** along the top
* **Create, Options**
* the **D-pad** and **△ ○ ✕ □**
* **L3, PS, Mute, R3** at the bottom

Each output follows its button as the main module sees it. A button set to Toggle gives a gate
that stays up until the next press. Touch 1F and Touch 2F are never high at the same time.

| Setting | Output |
|---|---|
| **Gate** (default) | 10 V while the button is on |
| **Trigger** | A 1 ms, 10 V pulse when the button goes on and another when it goes off |

The panel menu sets the default; a jack's own menu overrides it (**Module default**, **Gate**,
**Trigger**). A jack with its own Trigger gets a small triangle. **Set every output to the
module default** resets them all.

**Invert output** on any jack gives 10 V at rest and 0 V while the button is on.

---

## 6. Squeegee DualSense Feedback

<p align="center"><img src="dualsense/feedback.png" width="405" alt="The Squeegee DualSense Feedback module"></p>
<p align="center"><em>Triggers at the top, rumble in the middle, lights at the bottom. Attenuverters at 0.</em></p>

Squeegee DualSense Feedback works in the other direction: it sends resistance, rumble and
light to the controller the Squeegee DualSense module is following, over USB or Bluetooth.

It has to be **in the row**: next to Squeegee DualSense, or next to its Gates or Gyro
expander. **Add Feedback expander** in the Squeegee DualSense menu does it. Placed anywhere else, its menu says *Not linked:
place next to DualSense or its Gates*.

### CV and attenuverters

* Every knob has a **CV input**, and the CV **adds** to the knob. The input range covers the
  knob's full travel: at −5…+5 V, 0 V adds nothing and −5 V turns the knob all the way down.
* Trigger and rumble CVs also have a small **attenuverter**. It starts at **0**, so a fresh
  cable does nothing until you turn it. Right lets the CV in, left lets it in upside down. A
  controller that buzzes the moment a cable goes in is a surprise once and a nuisance after.
* **CV input range** in the panel menu sets the default (0 to 10 V). Single jacks can differ.

### Adaptive triggers

<p align="center"><img src="dualsense/feedback-triggers.png" width="540" alt="The trigger section of Squeegee DualSense Feedback"></p>

L2 and R2 have identical controls:

| Control | Does |
|---|---|
| **Effect switch** | **Resist**: the trigger pushes back. **Click**: resistance that suddenly gives, like a camera shutter. **Vibrate**: the trigger buzzes under the finger. |
| **Start** | Where along the travel the effect begins. |
| **Force** | Strength. **0 means no effect**: a normal trigger. |
| **Rate** | Vibrate only. **5 to 200 Hz.** |

Start, Force and Rate each have CV with an attenuverter.

### Rumble

<p align="center"><img src="dualsense/feedback-rumble.png" width="540" alt="The rumble section of Squeegee DualSense Feedback"></p>

* **Heavy** – the left motor. Deep and slow.
* **Light** – the right motor. Fine and buzzy.

Each has CV with an attenuverter; the meters show how hard each motor works. Send an envelope
to Heavy and the controller becomes a subwoofer for an audience of one, listening with their
hands.

### Lightbar

<p align="center"><img src="dualsense/feedback-lightbar.png" width="540" alt="The lightbar, LED and Mute section of Squeegee DualSense Feedback"></p>

* **R, G, B** – colour inputs, 0 to 10 V by default.
* **LEVEL** – knob and CV for overall brightness.

The colour follows one rule:

| R, G, B inputs | Lightbar shows |
|---|---|
| None patched | The panel colour: Foreground by default, or Background |
| One or more patched | Patched channels follow their CV. Unpatched ones are **0**. |

So one cable into R gives pure red. The strip on the panel shows the real lightbar's colour;
right-click it (or use the module menu) for **Make lightbar Foreground colour** / **Make
lightbar Background colour** and **Lightbar flashes while MAP waits** (on by default).

### Player LEDs and Mute

* **LEDS** lights **0 to 5** of the white LEDs under the touchpad, from the left. At 0–10 V,
  roughly every 2 V adds one.
* **MUTE** is a gate for the LED beside the Mute button.

The dots under the jacks copy the controller.

### When Squeegee DualSense Feedback stops

Remove the module or quit Rack and the rumble stops, the triggers relax and the LEDs go out.
The lightbar keeps its last colour. The controller won't go without one.

---

## 7. Squeegee DualSense Gyro

<p align="center"><img src="dualsense/gyro.png" width="405" alt="The Squeegee DualSense Gyro module"></p>

Squeegee DualSense Gyro turns the motion sensors into CV. Like Squeegee DualSense Feedback,
it has to be in the row; **Add Gyro
expander** puts it there. Motion is CV only: patch it, don't map it.

Default range: **0 to 10 V, motion −5 to +5 V**, meaning ENERGY is 0 to 10 V and everything
else ±5 V. Change it under **CV output range** and **CV input range** in the panel menu, or per
jack.

### TILT and TWIST

<p align="center"><img src="dualsense/gyro-tilt.png" width="540" alt="The TILT and CLUTCH section of Squeegee DualSense Gyro"></p>

| Output | Motion | Positive |
|---|---|---|
| **X** | Tilt sideways | right |
| **Y** | Tilt forwards and back | forwards |
| **TWIST** | Turning about the vertical axis, like a steering wheel lying flat | right |

| Control | Does |
|---|---|
| **RANGE** | Degrees of tilt (and twist) for the full output range. **10–90°**, default 45°. |
| **SMOOTH** | Smoothing of all three, **0–500 ms**. |
| **ZERO** | Button and trigger input. The current pose becomes the centre. |

Tilt comes from gravity, steadied by the gyro, and doesn't drift. Twist comes from the gyro
alone and drifts slowly; ZERO puts it back. On the panel, the dot is the tilt and the mark on
the inner ring is the twist.

### CLUTCH

The clutch decides when tilt counts, much as lifting a mouse off the desk decides when moving
it counts.

| Mode | Tilt is followed |
|---|---|
| **ON** | always |
| **HOLD** | while the clutch button is held |
| **LATCH** | from one press of the button to the next |

* **Clutch button** in the panel menu. Default: **L1**.
* The window left of the switch shows that button. It reads **GATE** while GATE IN is patched
  and dims in ON mode, which needs no button.
* A patched **GATE IN** replaces the button. **GATE OUT** is high while the clutch is engaged.
* Disengaged, the outputs hold. Engaged again, they carry on from there without a jump, so you
  can put the controller down and pick it up at another angle.
* The clutch affects TILT and TWIST. **Clutch off also silences SHAKE, SPIN, MOVE** in the menu
  extends it to the rest.

### SHAKE

<p align="center"><img src="dualsense/gyro-shake.png" width="540" alt="The SHAKE section of Squeegee DualSense Gyro"></p>

| | |
|---|---|
| **TRIG** | A trigger when you jolt the controller harder than SENS demands. The dot underneath blinks. |
| **SENS** | From **3 g** at the bottom, which takes real conviction, to **0.15 g** at the top, which a sneeze will manage. CV with an attenuverter, at 0. |
| **ENERGY** | An envelope of how much the controller is moving at all. The five dots are its meter. |

The screen shows the last two seconds of movement, with the SENS threshold as a dashed line.

### SPIN and MOVE

<p align="center"><img src="dualsense/gyro-spin-move.png" width="540" alt="The SPIN and MOVE section of Squeegee DualSense Gyro"></p>

**SPIN** is rotation speed, full range **±360° per second**:

* **PITCH** – about the left-to-right axis. Nodding.
* **YAW** – about the vertical axis. Shaking your head.
* **ROLL** – about the axis pointing at you. Tilting your head like a puzzled dog.

The dot under each jack goes round at the controller's own speed.

**MOVE** is acceleration with gravity removed, which is to say actual movement. Full range
**±2 g**:

* **X** – to the right.
* **Y** – up, out of the controller's face.
* **Z** – towards you.

### Calibration

Factory calibration comes from the controller itself. Whatever gyro error is left, the module
learns on its own each time the controller lies still for half a second. After that, TWIST
drifts by roughly a hundredth of a degree per second. At that rate it takes about five hours
to end up facing the wrong way, which is longer than most sessions and considerably longer
than most attention spans.

---

## 8. Jacks: range and invert

<p align="center"><img src="dualsense/menu-jack.png" width="300" alt="The right-click menu of the LX output"></p>

Every jack on all four modules has a right-click menu with two settings of its own.

**Voltage range** (CV jacks only): **Module default** or one of **0 to 10 V, −5 to +5 V, 0 to
+5 V, 0 to +1 V, −1 to +1 V**. Full travel always covers the full range. Gate jacks have no
range; a gate is 0 or 10 V and does not negotiate.

**Invert:**

| Jack | Invert does |
|---|---|
| CV output | Flips it within its range: 0…10 V becomes 10…0 V. |
| Gate output | 10 V at rest, 0 V while on. |
| CV input | Flips the incoming voltage within the range. |
| Gate input (MUTE, ZERO, GATE IN) | Swaps on and off. |

Two consequences worth knowing in advance:

1. An **unpatched input ignores Invert**. Otherwise an inverted MUTE with no cable would light
   the Mute LED forever and nobody would know why.
2. An inverted gate output gives 10 V **even with no controller connected**. "Not pressed" is
   exactly what it inverts.

---

## 9. Panel colours

Right-click any panel → **Background** and **Foreground**. There are 48 colours from the
Squeegee palette, with names such as Eggplant, Strawberry, Tangerine and Spindrift. The
defaults are Eggplant and Strawberry.

* **Foreground** draws the controller outline, headings, display text and lines.
* Labels and small dots choose light or dark grey to suit the background.
* Colours are shared across the row: change one panel and the others follow. An expander added
  from the menu arrives already matching.

---

## 10. The controller as a sound card

Over **USB** the DualSense is also an audio device, a fact it mentions to nobody.

| Channel | Is |
|---|---|
| Outputs 1–2 | The built-in speaker, or headphones when plugged in |
| Outputs 3–4 | The **haptic actuators**. Audio sent here is felt rather than heard. |
| Inputs 1–2 | The microphone |

Use Rack's own **Audio** module for this, not the Squeegee DualSense module.

**macOS shows two devices with the same name**: one with four outputs, one with two inputs.
Rack remembers audio devices by name only, so on reopening a patch it picks the first
"DualSense Wireless Controller", which is the output one. The microphone gets lost. The fix:

1. Open **Audio MIDI Setup**.
2. Click **+** → **Create Aggregate Device**.
3. Tick the DualSense output and the DualSense input.
4. Rename the new device, for example "DualSense Everything".
5. Choose it in Rack's Audio module.

With a name of its own, Rack should find it every time.

**Haptic audio and rumble use the same motors.** While Squeegee DualSense Feedback drives the rumble, audio on
outputs 3–4 may lose. For audio haptics, leave Squeegee DualSense Feedback out.

---

## 11. Patch recipes

1. **Expressive keyboard.** Map the right stick: Y to filter cutoff, X to resonance, both
   absolute. R2 into a VCA for swells. The left hand plays, the right hand comments.
2. **Drum pad.** Squeegee DualSense Gates in Trigger mode, ✕ ○ □ △ into four drum voices. Send the kick's envelope
   into Squeegee DualSense Feedback's **Heavy** rumble and every kick arrives in your palms as well.
3. **Slow hand.** A stick in **Relative** mode, mapped to a mix level or reverb size. A light
   push drifts, a full push sweeps in two seconds, letting go leaves it where it is.
4. **Trigger with an opinion.** LFO into L2's **Force** CV, attenuverter turned up. The
   resistance breathes with the music. Map the same trigger to a parameter and every note
   becomes a small negotiation.
5. **Mood lamp.** Three slow LFOs into R, G and B. Turn LEVEL down late at night.
6. **Conductor.** Squeegee DualSense Gyro **X** to a panner, **Y** to a filter, CLUTCH on **HOLD** with L1. Hold
   and sway, release to freeze. SHAKE **TRIG** into a crash cymbal for the ending.
7. **Sofa session.** Touchpad in **Cursor mode while a button is held**, on Create. Hold Create
   to patch, release to play, and never sit up.

---

## 12. Troubleshooting

1. **The display says "No controller".**
   Some USB-C cables only charge; try another. On Linux, check the udev rule
   ([section 1](#1-connecting)). Click the display to see what the module can find.
2. **Bluetooth: sticks and buttons work, touchpad and motion don't.**
   The display says `short report: no touchpad`. Disconnect the controller and connect it
   again.
3. **PS opens Launchpad.**
   macOS. The module can't stop it. Map PS to nothing, or to something you don't mind.
4. **A stick drifts.**
   Raise **Stick dead zone** in the module menu.
5. **Cursor mode does nothing.**
   Rack must be the window in front and the controller connected. Check the touchpad menu says
   *Cursor mode*. In the button variant, hold the button.
6. **A cable into Squeegee DualSense Feedback changes nothing.**
   Its attenuverter is at 0. Turn the small knob.
7. **The lightbar has gone one pure colour.**
   One of R, G, B is patched, so the panel colour is off and the other two are 0. Patch all
   three, or none.
8. **TWIST has wandered.**
   Press **ZERO** and leave the controller still for half a second.
9. **Rack's Audio module forgets the DualSense microphone.**
   Make an aggregate device ([section 10](#10-the-controller-as-a-sound-card)).

---

## 13. Credits

* Code: MIT licence.
* Panel typeface: **iA Writer Duo S** (SIL Open Font License 1.1).
* Palette and logo: **Squeegee**.
* Jacks, buttons, sliders, screws and displays: **VCV Component Library** (graphics by
  Grayscale, CC BY-NC 4.0).
* Report formats: the Linux kernel's `hid-playstation` driver and the community's notes on the
  adaptive triggers.

DualSense and PlayStation are trademarks of Sony Interactive Entertainment. Squeegee is not
made, approved or endorsed by Sony.

*The triggers can vibrate at 200 Hz. No piece of music has ever needed this. You'll try it
anyway.*
