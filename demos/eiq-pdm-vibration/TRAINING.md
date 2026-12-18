# /IOTCONNECT eIQ Predictive Maintenance (Vibration) — Train Your Own Model

The [Quickstart](QUICKSTART.md) runs this demo from a prebuilt image with a pretrained model. This guide covers the optional path behind that image: capturing labeled vibration data with the board, training a classifier in NXP **eIQ Time Series Studio**, and building the connected firmware from source with your model in place of the pretrained one.

The workflow is **capture → train → deploy**, and each stage can be skipped:

* The dataset behind the shipped model is in [`training/`](training/), so you can skip the capture and start at [Step 3](#3-train-in-eiq-time-series-studio).
* The pretrained model is in [`model/`](model/), so you can skip the training and go straight to [Step 4](#4-build-and-flash-the-connected-firmware) to build the shipped configuration from source.

---

## Table of Contents

1. [Prerequisites](#1-prerequisites)
2. [Capture Training Data](#2-capture-training-data)
3. [Train in eIQ Time Series Studio](#3-train-in-eiq-time-series-studio)
4. [Build and Flash the Connected Firmware](#4-build-and-flash-the-connected-firmware)
5. [Verify the Model on the Device](#5-verify-the-model-on-the-device)
6. [Return to the Prebuilt Image](#6-return-to-the-prebuilt-image)
7. [Files](#7-files)

---

## 1. Prerequisites

* **The Quickstart, completed.** The hardware is assembled, the device exists in /IOTCONNECT, and its identity is stored on the board ([Quickstart](QUICKSTART.md) Steps 5 to 10). The identity survives reflashing, so the firmware built in this guide connects as the same device without being provisioned again.
* **A Zephyr workspace** with `west` and the Zephyr SDK (`arm-zephyr-eabi` toolchain), created from this repository's manifest as described in the [Developer Guide](../../DEVELOPER_GUIDE.md#workspace).
* **NXP LinkServer**, installed in the Quickstart. `west flash` uses it to program the board through the onboard MCU-Link.
* **[eIQ Time Series Studio](https://www.nxp.com/design/design-center/software/eiq-ai-development-environment/eiq-time-series-studio-for-edge-ai-development:eIQ-TSS)** for the training step (a free NXP account is required for the download).
* **Python 3** for the log conversion tool.

Commands in this guide are run from the workspace root, the folder that contains `iotc-zephyr-demos/` and `zephyr/`.

---

## 2. Capture Training Data

*Optional: the dataset behind the shipped model is in [`training/`](training/).*

The default build of this demo is the **capture** firmware. It is network-free: it cycles the Click's motors through four labeled states (idle, balanced, unbalanced, both, 4 seconds each) and streams the accelerometer readings as CSV at about 100 Hz. Because the firmware knows which motor it is driving, every sample is labeled automatically.

1. Build and flash the capture firmware:

   ```sh
   west build -p always -b frdm_mcxn947/mcxn947/cpu0 -d build/eiq_vib iotc-zephyr-demos/demos/eiq-pdm-vibration
   west flash -d build/eiq_vib
   ```

2. Turn on logging to a file in the serial terminal (Tera Term: **File → Log**; PuTTY: **Session → Logging → Printable output**, set before opening the session), and capture the console for a few minutes:

   ```
   VIB,t_ms,state,ax_g,ay_g,az_g
   VIB,4002,balanced,0.155,0.085,1.180
   ...
   ```

   The values should change on nearly every line. If each reading repeats many times, the accelerometer is not running at its configured rate and the capture is not usable for training.

3. Convert the log into one file per class, in the format eIQ Time Series Studio imports:

   ```sh
   python iotc-zephyr-demos/demos/eiq-pdm-vibration/tools/tss_convert.py capture.log
   ```

   The tool writes `tss/idle.csv`, `tss/balanced.csv`, `tss/unbalanced.csv`, and `tss/both.csv` next to the log. Each file is space-delimited with three columns: `ax ay az`.

> [!NOTE]
> The device does not connect to /IOTCONNECT while the capture firmware is flashed. It reconnects after [Step 4](#4-build-and-flash-the-connected-firmware).

> [!NOTE]
> If LinkServer reports `CRITICAL: Critical error`, unplug and replug the MCU-Link USB cable, then flash again within a few seconds.

---

## 3. Train in eIQ Time Series Studio

*Optional: a pretrained model is in [`model/`](model/).*

1. **Projects → New**: MCU **MCXN947**, task **n-Class Classification**, 4 classes, sensor IMU, **3 channels**.
2. **Dataset → Import**: one file per class, from Step 2 or from [`training/tss/`](training/tss/). Set **delimiter = Space**, **channels = 3**, a sample rate of about 100 Hz, and one class label per file.

   The firmware expects the classes in the order `idle`, `balanced`, `unbalanced`, `both` (class index 0 to 3). Add the classes in that order.

3. **Training**: model type **CML**, train/validation **0.8**, then **Start**. The autoML explores tree models and ranks them:

   ![Training in progress: autoML exploring models](docs/images/training2.jpg)

   When it completes, the best model is selected. For the shipped model this was a **Random Forest** with a balanced accuracy of 76.6 %, 0.30 KB of RAM, 276 KB of flash, and 0.05 ms per inference:

   ![Training complete: benchmark](docs/images/training-finished1.jpg)

   Check the confusion matrix and the per-class metrics. `idle`, `balanced`, and `unbalanced` separate cleanly. `both` overlaps `balanced`, which is physically expected because it runs the balanced motor too, and it maps to `fault` either way:

   ![Validation results and confusion matrix](docs/images/training-finished2.jpg)

4. **Deployment → Generation**. These settings must match the Zephyr build:

   | Setting | Value |
   |---|---|
   | Type | **Library (.a)** |
   | CPU Core | **cortex-m33** |
   | Toolchain | **GCC** (Zephyr's toolchain) |
   | Accelerators | **both off** (a CML model does not use the Neutron NPU) |
   | `-float-abi` | **checked (hard)**: `connect.conf` sets `CONFIG_FPU=y` |
   | `-fshort-wchar` | unchecked |
   | `-fshort-enums` | **checked** |

   ![Deployment: generation settings](docs/images/deployment1.jpg)
   ![Deployment: toolchain and compilation flags](docs/images/deployment2.jpg)

5. Click **Generate**, then unzip the package into [`model/`](model/), replacing the pretrained files (`libtss.a`, `TimeSeries.h`, `algorithm.dat`, `metadata.json`). The build picks the model up automatically.

6. Open the new `metadata.json` and confirm that `data_info.label` lists the classes as `idle`, `balanced`, `unbalanced`, `both`, in that order. The firmware maps the model's class index to these names by position.

> [!NOTE]
> A model package generated by eIQ Time Series Studio is covered by NXP's license terms; see [`model/README.md`](model/README.md).

---

## 4. Build and Flash the Connected Firmware

The connected firmware is the same demo with the /IOTCONNECT stack and Ethernet layered on through an extra configuration file and devicetree overlay. Pass them as **environment variables** (shell `-D` passthrough mangles Windows paths).

PowerShell:

```powershell
$env:EXTRA_CONF_FILE = "connect.conf"
$env:EXTRA_DTC_OVERLAY_FILE = "connect.overlay"
west build -p always -b frdm_mcxn947/mcxn947/cpu0 -d build/eiq_vib_connect iotc-zephyr-demos/demos/eiq-pdm-vibration
west flash -d build/eiq_vib_connect
```

Bash (Git Bash, Linux, macOS):

```sh
export EXTRA_CONF_FILE=connect.conf
export EXTRA_DTC_OVERLAY_FILE=connect.overlay
west build -p always -b frdm_mcxn947/mcxn947/cpu0 -d build/eiq_vib_connect iotc-zephyr-demos/demos/eiq-pdm-vibration
west flash -d build/eiq_vib_connect
```

If your workspace was not created from this repository's manifest, also set `ZEPHYR_EXTRA_MODULES` and `ZEPHYR_IOTC_C_LIB_MODULE_DIR` to your checkouts of `iotc-zephyr-sdk` and `iotc-c-lib`.

Look for this line in the CMake output:

```
eiq-pdm-vibration: linking eIQ TSS model from .../model
```

It confirms that the trained classifier is linked in (flash usage is about 35 %). When no model is present in `model/`, the firmware falls back to an RMS-threshold heuristic instead.

> [!NOTE]
> The two variables stay set for the rest of the shell session. Open a new shell before building the capture firmware again, otherwise the connected configuration is applied to it.

---

## 5. Verify the Model on the Device

The board boots, loads its stored identity, and reconnects to /IOTCONNECT. If it prints the provisioning guide instead, the board has not been provisioned; follow [Quickstart](QUICKSTART.md) Steps 7 to 10.

1. Confirm on the console that the model loaded:

   ```
   <inf> eiq_pdm: eIQ TSS model ready: 4-class classifier (per-sample)
   ```

2. Confirm in the telemetry that `vib.source` is `eiq-model`. A value of `rms-heuristic` means the firmware is running the fallback classifier.
3. Send `inject-healthy`, `inject-fault`, `run-both`, and `motor-stop` from /IOTCONNECT, and compare `vib.motor` (the state you requested) with `vib.model_class` (the class your model detected) for each one.

| Symptom | Meaning | Resolution |
|---|---|---|
| `eIQ TSS model init failed; falling back to RMS heuristic` | The model library is missing or incompatible | Check that `model/libtss.a` and `model/TimeSeries.h` come from the same generated package, then rebuild |
| Link error `uses VFP register arguments` | The model and the firmware disagree on the float ABI | Generate with `-float-abi` checked (hard), and keep `CONFIG_FPU=y` in `connect.conf` |
| `vib.model_class` names the wrong state consistently | The model's class order differs from the firmware's | Check `data_info.label` in `metadata.json` ([Step 3](#3-train-in-eiq-time-series-studio)) |

---

## 6. Return to the Prebuilt Image

To go back to the published configuration, flash the release image again as in [Quickstart Step 6](QUICKSTART.md#6-flash-the-firmware). The stored identity is kept, so the device reconnects without being provisioned again.

To restore the pretrained model files in your checkout:

```sh
git -C iotc-zephyr-demos restore demos/eiq-pdm-vibration/model
```

---

## 7. Files

| Path | What |
|---|---|
| [`src/main.c`](src/main.c) | Capture and connected firmware (one source, two build modes) |
| [`connect.conf`](connect.conf), [`connect.overlay`](connect.overlay) | The /IOTCONNECT stack and Ethernet, layered on for the connected build |
| [`model/`](model/) | Pretrained eIQ model (NXP license) and the drop-in slot for your own |
| [`training/`](training/) | Raw capture, per-class Time Series Studio files, and the training report |
| [`tools/tss_convert.py`](tools/tss_convert.py) | Capture log to Time Series Studio import files |
| [`docs/images/`](docs/images/) | The Time Series Studio screenshots used above |
| [`../../templates/eiq-pdm-vibration-template.json`](../../templates/eiq-pdm-vibration-template.json) | /IOTCONNECT device template |
