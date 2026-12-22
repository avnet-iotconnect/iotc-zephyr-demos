# /IOTCONNECT eIQ Predictive Maintenance (Vibration) — Demo Flow and Internals

This document walks through the eiq-pdm-vibration demo: the sequence of
steps, the behavior observable at each one, and what the device and platform
are doing underneath. Build, flash, and provisioning mechanics are in the
[README](README.md) and [QUICKSTART](QUICKSTART.md); capturing data and
training your own model is in [TRAINING](TRAINING.md).

## Overview

Predictive maintenance is the canonical industrial edge-ML use case: watch a
machine's vibration signature and flag developing faults before failure.
This demo runs the entire loop on a single dev board plus one add-on —
including the *machine itself*: the MIKROE ML Vibro Sens Click carries both
a 3-axis accelerometer (NXP FXLS8974) and **two small DC motors**, one
balanced and one deliberately unbalanced. The unbalanced motor *is* the
fault, and it is switched on from the cloud.

That closes a loop most ML demos leave open: the operator injects a known
ground-truth condition from the IOTCONNECT console (`inject-fault`), and
watches the on-device model detect it seconds later — ground truth
(`vib.motor`) and model verdict (`vib.model_class`) arrive side by side in
the telemetry.

The classifier is a genuine trained model: a 4-class classifier produced by
**NXP eIQ Time Series Studio** from data captured by this same firmware,
compiled to a Cortex-M33 library. It makes one decision per 1-second window,
from three numbers that describe the vibration in that window. When the model
library is absent, the firmware falls back to an RMS-threshold heuristic —
the demo degrades, it does not break.

## System components

| Component | Role |
|---|---|
| FRDM-MCXN947 | Ethernet-connected Zephyr target (Cortex-M33) |
| ML Vibro Sens Click (MIKROE-6470) | FXLS8974 accelerometer @400 Hz **and** the vibration source: balanced + unbalanced motors, driven by the firmware |
| eIQ Time Series Studio model (`model/libtss.a`) | 4-class classifier: idle / balanced / unbalanced / both, one decision per window |
| RMS heuristic | threshold fallback used when no model is linked |
| /IOTCONNECT | fault-injection commands, live `vib.*` telemetry, ack trail |

## The two build phases

The same source file builds two ways:

- **Capture (default build):** network-free. The firmware cycles the motors
  through the four labeled states (4 s each) while streaming accelerometer
  CSV to the console at about 70 samples per second:

  ```
  VIB,t_ms,state,ax_g,ay_g,az_g
  VIB,8003,unbalanced,-0.310,0.092,1.560
  ```

  That stream, cut into 1-second windows and split per class by
  `tools/tss_convert.py`, is what eIQ Time Series Studio imports for
  training — the demo generates its own training set with **self-labeled**
  data (the firmware knows which motor it is driving, so labels are free and
  correct).

- **Connect (overlay build):** adds the IOTCONNECT stack. The device windows
  the accelerometer, classifies each window, and publishes; the cloud drives
  the motors. The shipped, pre-trained model is committed in `model/`, so
  the connect build works out of the box; retraining is optional.

## Demo flow (connect build)

### Step 1 — Provision and connect

The connect build uses the flash-and-provision identity flow (no compiled-in
device key): `iotcprov provision <duid>` generates an EC P-256 key on-chip,
the printed certificate registers a Self-Signed device on the
[eIQ PdM template](../../templates/eiq-pdm-vibration-template.json), and
after `iotc config` + reboot:

```
<inf> eiq_pdm: eIQ TSS model ready: 4-class classifier (per-window)
<inf> eiq_pdm: Provisioned as duid=... -- bringing up network
<inf> eiq_pdm: Connected. Send C2D 'inject-fault' / 'inject-healthy' / 'motor-stop' to drive the demo.
```

### Step 2 — Baseline: healthy machine

Send `inject-healthy`. The balanced motor spins; the board vibrates steadily.
For each report the firmware collects a 1-second accelerometer window,
reduces it to three numbers, and asks the model for one decision:

| Number | What it measures |
|---|---|
| `level` | How strong the vibration is: the RMS over all three axes, in g, capped at 0.2 g |
| `kurtosis` | How spiky it is: about 1.7 for the smooth balanced motor, much higher for the pulsed unbalanced motor |
| `median_ratio` | How continuous it is: the median absolute reading over the RMS; about 0.9 for the balanced motor, about 0.3 for the unbalanced motor |

```
<inf> eiq_pdm: vib: state=healthy score=0.00 rms=0.460 src=eiq-model (driving balanced)
```

Telemetry: `vib.state` (`healthy` or `fault`; the fallback can also report
`warning`), `vib.anomaly_score` (the model's fault probability for the
window), `vib.rms_g` plus per-axis `vib.rms_x/y/z`, `vib.motor` (the injected
ground truth), `vib.model_class` (the class the model detected), and
`vib.source` (`eiq-model` or `rms-heuristic`).

### Step 3 — Inject the fault from the cloud

Send `inject-fault`. The unbalanced motor spins up (software-pulsed at ~30 %
duty — it is never held at full power), the vibration turns from a steady
hum into bursts, and the next report shows it:

```
<inf> eiq_pdm: vib: state=fault score=1.00 rms=0.527 src=eiq-model (driving unbalanced)
```

`vib.motor` changes the moment the command is acted on — that is the ground
truth. `vib.model_class` follows with the next report — that is the
detection. `motor-stop` and `run-both` complete the state set. The hardest
state is `both`: the balanced motor partially masks the unbalanced one, so
its windows sit closest to the healthy ones.

### Step 4 — Tuning knobs over C2D

| Command | Effect |
|---|---|
| `inject-fault` / `inject-healthy` / `run-both` / `motor-stop` | drive the motor state (ground truth) |
| `set-threshold <g>` | RMS fault threshold for the fallback path (0–2 g) |
| `set-interval <s>` | publish period, 1–3600 s |
| `reboot` | acks first, then cold-reboots |

All commands are acknowledged; unknown commands ack as failed with
`unknown command`.

## Dashboard

A ready-made dashboard export accompanies the demo
([dashboard/mcxn947-vibro-pdm_dashboard_export.json](dashboard/mcxn947-vibro-pdm_dashboard_export.json);
import steps in [QUICKSTART.md §11](QUICKSTART.md#11-import-the-dashboard)). It surfaces the whole
loop on one screen: the anomaly-score and RMS gauges react as the motors
change, the per-axis chart shows the vibration level on each axis, the
**PdM Status** image shows the class the model detected, the command buttons
drive the motor states, and their ack history doubles as the
injected-ground-truth log:

![MCXN947 Vibro PdM dashboard](docs/images/dashboard.png)

## Implementation notes

- **One decision per window:** the model is not shown raw samples. Each
  1-second window (about 95 samples) is reduced to `level`, `kurtosis`, and
  `median_ratio`, all measured about the window mean, so gravity and the
  angle the board rests at drop out.
- **The level is capped on purpose:** how hard a running motor shakes the
  board differs from one board to the next and rises as the motor warms up.
  The kurtosis and the median ratio do not change with the strength of the
  vibration, and the level is capped at 0.2 g, so the model can use it to
  tell "motors off" from "motor running" and for nothing else.
- **Settled windows only:** after a motor command the firmware waits 300 ms
  before it starts a window, and starts again if the motors change while a
  window is being collected. The training rows skip the same 300 ms.
- **Each window stands alone:** there is no smoothing across windows. A
  knock on the board or the table is a spike, and a window that contains one
  can read as a single `fault`.
- **Model footprint:** the figures for the committed model are in
  [`model/README.md`](model/README.md).
- **Sensor rate matters:** the accelerometer driver defaults to 6.25 Hz and
  only accepts rate changes in standby, so the firmware explicitly
  standbys → sets 400 Hz → reactivates. Without this, every reading repeats
  ~16× and the vibration data is meaningless.
- **Graceful degradation:** if `model/libtss.a` is absent, fails to
  initialize, or takes a different number of inputs, the same firmware
  classifies via RMS thresholds and reports `vib.source=rms-heuristic`. The
  fallback is coarse: the level of a running motor differs between boards,
  so its threshold may need `set-threshold` for the board in use.
- **Licensing:** the model library is NXP-licensed (LA_OPT online code
  hosting); it is committed for out-of-the-box builds, usable in
  combination with NXP products.
- **Hard-float linkage:** the model library uses VFP register arguments, so
  the connect build enables the FPU; a soft-float build fails to link.

## Troubleshooting quick reference

| Symptom | Meaning | Resolution |
|---|---|---|
| readings repeat ~16× in capture CSV | accelerometer stuck at default 6.25 Hz | keep the standby→ODR→active sequence (in `hw_init`) |
| `eIQ TSS model init failed; falling back to RMS heuristic` | model library missing/incompatible | check `model/libtss.a` + `TimeSeries.h`; rebuild |
| `eIQ TSS model takes <n> inputs, not the 3 window features` | the model was trained on rows with a different number of columns | retrain from `tools/tss_convert.py` output with 3 channels ([TRAINING](TRAINING.md)) |
| link error "uses VFP register arguments" | FPU disabled with hard-float model | `CONFIG_FPU=y` (set in connect.conf) |
| provisioning guide at boot | no identity in NVS | run the `iotcprov provision` flow |
| LinkServer `CRITICAL` on flash | probe wedge | replug MCU-Link USB, reflash promptly |
