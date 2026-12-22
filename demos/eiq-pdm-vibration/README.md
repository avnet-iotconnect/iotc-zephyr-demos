# eIQ predictive-maintenance — vibration (FRDM-MCXN947)

> **[DEMO.md](DEMO.md)** walks the demo end to end — each step's observable
> behavior and what the device and platform are doing underneath.

On-device **predictive maintenance** for rotating machines: a MIKROE **ML Vibro
Sens Click** (NXP **FXLS8974CF** 3-axis accelerometer + two onboard motors)
measures vibration, an **eIQ Time Series Studio** model running on the
Cortex-M33 classifies the machine state once per second-long window, and the
verdict streams to **/IOTCONNECT** — where cloud commands inject the faults. This is
NXP's reference vibration-anomaly setup (eIQ TSS + the Smart Fan /
portable-anomaly-detect demos).

> **Companion demo:** an NXP **i.MX 95** running the
> [eIQ GenAI Flow edge-LLM agent](https://github.com/avnet-iotconnect/iotc-python-lite-sdk-demos/tree/main/nxp-frdm-imx-95/genai-flow-demo#10-agent-llm-with-real-board-tools-ask-agent)
> can **monitor and control this device by voice/natural language** over /IOTCONNECT — *"how's the motor"* reads the
> `vib.*` telemetry below, *"inject a fault"* spins the unbalanced motor. The i.MX 95 asks; this MCXN947 detects.

> **Start here → [QUICKSTART.md](QUICKSTART.md)** — the full walkthrough with
> screenshots, from a prebuilt image. A **pretrained model ships in
> [`model/`](model/)** and the dataset behind it in
> [`training/`](training/), so you can run the whole demo without training
> anything. To capture data and train your own model, continue with
> **[TRAINING.md](TRAINING.md)**.

The eIQ workflow is **capture → train → deploy**, so this demo ships in phases:

| Phase | What | Status |
|---|---|---|
| **1 — capture** *(this build)* | Drive the motors through labeled states + print CSV for eIQ TSS training | ✅ HW-verified |
| **2 — connect** | Connect + publish `vib.*` — **eIQ TSS model** (shipped in `model/`), RMS-heuristic fallback otherwise — + cloud fault-injection commands (+ device-vitals) | ✅ HW-verified end-to-end |

## Hardware — self-contained, no external rig

- **FRDM-MCXN947** + a **mikroBUS Shuttle** (or a direct socket).
- **ML Vibro Sens Click** (MIKROE-6470) on the mikroBUS — that's it.

The Click carries **both the sensor and the vibration source**: the FXLS8974CF
accelerometer (I²C `@0x18`) plus **two onboard DC motors** — a *balanced* motor
(steady "healthy" baseline) and an *unbalanced* motor ("fault"/imbalance). The
firmware drives the motors itself, so **no external fan/motor or rig is needed**.
Motor pins (from the board overlay): BAL → mikroBUS CS (`gpio3 23`), UNB →
mikroBUS PWM (`gpio3 19`); the unbalanced motor is software-pulsed (~30 % duty)
so it is never held at continuous full power.

## Phase 1 — capture (self-labeling) training data (build)

```sh
west build -p always -b frdm_mcxn947/mcxn947/cpu0 -d build/eiq_vib \
  demos/eiq-pdm-vibration \
  -- -DZEPHYR_EXTRA_MODULES=<path>/iotc-zephyr-sdk \
     -DZEPHYR_IOTC_C_LIB_MODULE_DIR=<path>/iotc-c-lib
west flash -d build/eiq_vib      # onboard MCU-Link (LinkServer)
```

The firmware cycles the motors through labeled states (4 s each) and streams CSV
at about 70 samples per second on the MCU-Link VCom @115200, with the **state
column auto-labeling the data** for eIQ Time Series Studio:

```
VIB,t_ms,state,ax_g,ay_g,az_g
VIB,4002,balanced,0.155,0.085,1.180
VIB,8003,unbalanced,-0.310,0.092,1.560
...
```

`state` ∈ `idle` / `balanced` (healthy) / `unbalanced` (fault) / `both`. **Log the
console to a file**, convert it with the bundled tool (below), then in eIQ Time
Series Studio import the per-class files, autoML a model, and export a deployment
library — no manual labeling.

> **Sample rate:** about 70 samples per second; printing every sample on the
> 115200 console is the limit. The classifier works from statistics of the
> samples in each window (how strong, how spiky, how continuous), not from their
> spectrum, so it does not need a faster stream.

### Import into eIQ Time Series Studio

TSS import wants **space-delimited** files with **only the numeric channels** (no
marker / timestamp / label column), **one file per class**. Convert a capture log
with the bundled tool:

```sh
python tools/tss_convert.py C:/eiq-data/session.log
# -> C:/eiq-data/tss/{idle,balanced,unbalanced,both}.csv
#    one row per 1 s window: "level kurtosis median_ratio"
```

Then in TSS import each file with **delimiter = Space**, **channels = 3**, and set
the class per file (`balanced` = healthy, `unbalanced` = fault). Each row
describes the vibration in one window: how strong it is (`level`, the RMS in g,
capped at 0.2 g), how spiky (`kurtosis`), and how continuous (`median_ratio`,
the median absolute reading over the RMS). All three are measured about the
window mean, so gravity, and with it the angle the board rests at, drops out.
The last two do not change with the strength of the vibration, and the level is
capped, because how hard a running motor shakes the board differs between boards
and rises as the motor warms up. The firmware sets the FXLS8974 to **400 Hz** (the
Zephyr driver defaults to 6.25 Hz, and the ODR can only change in standby —
otherwise every reading repeats many times over and the data is useless). Sanity
check: your capture should show the values changing on nearly every line.

## Phase 2 — connect to /IOTCONNECT (build)

The **same demo** builds a connected monitor when `CONFIG_IOTCONNECT` is on: it
windows the accelerometer, classifies the state, and publishes to /IOTCONNECT.
Connect mode adds Ethernet (`connect.overlay`) + the SDK stack (`connect.conf`)
and pulls in the `iotc-zephyr-sdk` module. Because `.conf`/`.overlay` selection
mangles under some shells' `-D` passthrough, pass them via the environment:

```sh
export ZEPHYR_EXTRA_MODULES=<path>/iotc-zephyr-sdk
export ZEPHYR_IOTC_C_LIB_MODULE_DIR=<path>/iotc-c-lib
export EXTRA_CONF_FILE=connect.conf
export EXTRA_DTC_OVERLAY_FILE=connect.overlay
west build -p always -b frdm_mcxn947/mcxn947/cpu0 -d build/eiq_vib_connect \
  demos/eiq-pdm-vibration
west flash -d build/eiq_vib_connect
```

No credentials are compiled in — the device **provisions itself at the serial
prompt** (`iotcprov provision <duid>` → register the printed cert → `iotc
config` → reboot; see [QUICKSTART.md §7–10](QUICKSTART.md#7-generate-the-device-identity)). Once connected it
publishes about every 3 s (a 1 s window, then the reporting interval):

```json
{ "vib": { "state": "fault", "anomaly_score": 1.0, "rms_g": 0.51,
           "rms_x": 0.36, "rms_y": 0.08, "rms_z": 0.35, "motor": "unbalanced",
           "source": "eiq-model", "model_class": "unbalanced" },
  "sys": { "cpu_pct": 0.5, "freq_mhz": 150, "heap_used": ..., "uptime_s": ... } }
```

### Cloud-driven fault injection (the demo)

Because the Click drives its own motors, you inject faults **from the IOTCONNECT
dashboard** and watch them get detected. Commands (device template:
[`templates/eiq-pdm-vibration-template.json`](../../templates/eiq-pdm-vibration-template.json)):

| Command | Effect |
|---|---|
| `inject-fault` | spin the **unbalanced** motor → `vib.state` goes `fault`, score spikes |
| `inject-healthy` | spin the **balanced** motor → back to `healthy` |
| `run-both` / `motor-stop` | both motors / idle |
| `set-threshold <g>` | fault threshold on `vib.rms_g`, used by the RMS fallback only |
| `set-interval <s>` | reporting cadence |
| `reboot` | restart |

### Classifier: eIQ model (with RMS fallback)

A pretrained eIQ Time Series Studio package ships in [`model/`](model/) (NXP
license — see `model/LICENSE.txt`), and the connect build links whatever package
is in that folder automatically (see [`model/README.md`](model/README.md)).
The firmware collects a 1 s window of accelerometer samples, reduces it to the
same three numbers the training rows hold (`level`, `kurtosis`, `median_ratio`),
and asks the model for one decision per window. `vib.state` follows the class
(`idle`/`balanced` → healthy, `unbalanced`/`both` → fault), the class itself is
published as `vib.model_class`, the model's fault probability as
`vib.anomaly_score`, and `vib.source = eiq-model`. After a motor command the
firmware waits 300 ms for the motors to settle before it starts a window, and
starts the window again if the motors change while it is being collected, so
every decision is made on settled vibration. The model is hard-float, so the
connect build sets `CONFIG_FPU=y` (the MCXN947 FPU) — this is baked into
`connect.conf`.

With no model present, it falls back to an **RMS-threshold heuristic** (`fault`
at 0.35 g overall, `warning` at 0.12 g) and reports
`vib.source = rms-heuristic` — same `vib.*` telemetry either way. The level of
a running motor differs between boards, so the fallback's threshold may need
adjusting with `set-threshold` for the board in use.

> **Note on eIQ TSS:** Time Series Studio is a desktop autoML tool. The
> generated library is plain C — its only external symbols are `memcpy`/`memset`
> — and links straight into the Zephyr app (confirmed on hardware). It is built
> hard-float, so the connect build enables the FPU. Generate with **GCC** +
> matching flags (see [TRAINING.md §3](TRAINING.md#3-train-in-eiq-time-series-studio)).

## Dashboard

A ready-made IOTCONNECT dashboard ships with the demo — gauges for anomaly
score / vibration RMS / CPU / heap, a per-axis RMS live chart, one-click
motor controls with their ack history, and a machine-state view that follows
the class the model detected:

![MCXN947 Vibro PdM dashboard](docs/images/dashboard.png)

Import
[dashboard/mcxn947-vibro-pdm_dashboard_export.json](dashboard/mcxn947-vibro-pdm_dashboard_export.json)
via **Create Dashboard → Import dashboard** and bind the widgets to your
device — step-by-step instructions in [QUICKSTART.md §11](QUICKSTART.md#11-import-the-dashboard).
