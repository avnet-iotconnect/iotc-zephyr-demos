# /IOTCONNECT Quickstart — eIQ Predictive Maintenance (Vibration)

[FRDM-MCXN947 product page](https://www.nxp.com/design/design-center/development-boards-and-designs/FRDM-MCXN947) &nbsp;•&nbsp; [ML Vibro Sens Click product page](https://www.mikroe.com/ml-vibro-sens-click)

<img src="docs/images/frdm-mcxn947-vibro-click.png" alt="NXP FRDM-MCXN947 with the MIKROE ML Vibro Sens Click seated in the mikroBUS socket, and the Ethernet and MCU-Link USB cables connected" width="720"/>

*FRDM-MCXN947 with the ML Vibro Sens Click ([MIKROE-6470](https://www.mikroe.com/ml-vibro-sens-click)) seated in the mikroBUS socket. On the Click, the FXLS8974 accelerometer sits between an unbalanced motor (top) and a balanced motor (bottom).*

## Table of Contents

<a href="#11-import-the-dashboard"><img src="docs/images/dashboard.png" alt="The /IOTCONNECT dashboard for this demo: anomaly, vibration, and device-vitals gauges, a per-axis vibration chart, and motor controls" align="right" width="500"/></a>

The guide ends with the device streaming to the dashboard shown here.

1. [Introduction](#1-introduction)
2. [Prerequisites](#2-prerequisites)
3. [Create /IOTCONNECT Account](#3-create-iotconnect-account)
4. [Set Up the Windows PC](#4-set-up-the-windows-pc)
5. [Set Up the Hardware](#5-set-up-the-hardware)
6. [Flash the Firmware](#6-flash-the-firmware)
7. [Import the Device Template](#7-import-the-device-template)
8. [Generate the Device Identity](#8-generate-the-device-identity)
9. [Create the Device](#9-create-the-device)
10. [Connect the Device](#10-connect-the-device)
11. [Import the Dashboard](#11-import-the-dashboard)
12. [Run the Demo](#12-run-the-demo)
13. [Going Further](#13-going-further)
14. [Resources](#14-resources)

---

## 1. Introduction

This guide brings an **NXP FRDM-MCXN947** with a MIKROE **ML Vibro Sens Click** online with the Avnet **/IOTCONNECT** platform using a prebuilt firmware image. No toolchain or source build is needed: the image is flashed once, and the device identity is provisioned from the board's serial console.

The demo is an end-to-end machine-learning predictive-maintenance loop on a single board. The Click provides both the vibration source (two onboard DC motors, one balanced and one unbalanced) and the sensor (an NXP **FXLS8974CF** accelerometer). A model trained in NXP **eIQ Time Series Studio** classifies the machine state on the device, and the result streams to /IOTCONNECT. When the guide is complete, you can switch the unbalanced motor on from the cloud and watch the model detect the fault on a dashboard.

| | |
|---|---|
| **Board** | FRDM-MCXN947 (`frdm_mcxn947/mcxn947/cpu0`) |
| **Click** | ML Vibro Sens Click on the mikroBUS socket (I²C `0x18` plus the BAL/UNB motor pins) |
| **Connectivity** | Onboard Ethernet (RJ45), DHCP |
| **Console** | MCU-Link USB serial port at 115200 8N1 |
| **ML model** | eIQ Time Series Studio 4-class classifier, one decision per 1-second window of vibration |

The prebuilt image contains the pretrained model and no credentials; the device generates its own key and certificate during provisioning. The image is hardware-verified exactly as published: flashed, provisioned, and connected on a FRDM-MCXN947 with the Click seated.

<table>
<tr>
<td width="250" align="center">
<a href="TRAINING.md"><img src="docs/images/training-finished2.png" alt="eIQ Time Series Studio after training: training curve, validation results, and confusion matrix" width="230"/></a>
<br/><em>NXP eIQ Time Series Studio</em>
</td>
<td>

**Going further: train your own model.** Capturing your own data, training a classifier in eIQ Time Series Studio, and building the firmware from source are covered separately in [Train Your Own Model](TRAINING.md).

</td>
</tr>
</table>

---

## 2. Prerequisites

**Hardware**

* [NXP FRDM-MCXN947](https://www.nxp.com/design/design-center/development-boards-and-designs/FRDM-MCXN947) development board
* [MIKROE ML Vibro Sens Click](https://www.mikroe.com/ml-vibro-sens-click) (MIKROE-6470)
* USB Type-C **data** cable
* Ethernet cable and a wired network with DHCP and internet access

**Software and downloads**

| Item | Used for |
|---|---|
| PC running Windows 10 or 11 | Host for the tools below |
| [`frdm_mcxn947_eiq-pdm-vibration.hex`](https://github.com/avnet-iotconnect/iotc-zephyr-demos/releases/latest/download/frdm_mcxn947_eiq-pdm-vibration.hex) | Prebuilt firmware image with the pretrained model, from the [latest release](https://github.com/avnet-iotconnect/iotc-zephyr-demos/releases/latest) |
| [NXP LinkServer](https://www.nxp.com/design/design-center/software/development-software/mcuxpresso-software-and-tools-/linkserver-for-microcontrollers:LINKSERVER) | Flashing the board through its onboard MCU-Link debug probe (a free NXP account is required for the download) |
| Serial terminal such as [Tera Term](https://teratermproject.github.io/index-en.html) or [PuTTY](https://www.putty.org/) | Provisioning the device and reading its log |
| [`eiq-pdm-vibration-template.json`](../../templates/eiq-pdm-vibration-template.json) | /IOTCONNECT device template, imported in [Step 7](#7-import-the-device-template) |
| [`mcxn947-vibro-pdm_dashboard_export.json`](dashboard/mcxn947-vibro-pdm_dashboard_export.json) | /IOTCONNECT dashboard, imported in [Step 11](#11-import-the-dashboard) |

Download the firmware image and the two JSON files to your **Downloads** folder before you start. To download a JSON file from GitHub, open its link and click the **Download raw file** button at the top right of the file view.

LinkServer and the serial terminal are installed in [Step 4](#4-set-up-the-windows-pc).

> [!NOTE]
> This guide is written for Windows. The same image can be flashed from Linux or macOS, and a SEGGER J-Link can be used in place of LinkServer; see [Host Setup](../../boards/HOST-SETUP.md) for those variations.

> [!NOTE]
> The device needs outbound access to NTP (UDP 123), HTTPS (TCP 443), and MQTT over TLS (TCP 8883). A network that blocks these ports, or that requires signing in through a web page, prevents the device from connecting.

---

## 3. Create /IOTCONNECT Account

An /IOTCONNECT account with an **AWS backend** is required. If you need an account, a free trial subscription is available, directly from [iotconnect.io](https://iotconnect.io) or through the AWS Marketplace.

* Option #1 **(Recommended)**
  /IOTCONNECT via [AWS Marketplace](https://github.com/avnet-iotconnect/avnet-iotconnect.github.io/blob/main/documentation/iotconnect/subscription/iotconnect_aws_marketplace.md) — 60-day trial; AWS account creation required.

* Option #2
  /IOTCONNECT via [iotconnect.io](https://subscription.iotconnect.io/subscribe?cloud=aws) — 30-day trial; no credit card required.

> [!NOTE]
> Be sure to check any SPAM folder for the temporary password after registering. The prebuilt image is built for the **AWS backend**, so make sure your subscription is the AWS variant.

---

## 4. Set Up the Windows PC

Two tools are needed on the PC: NXP LinkServer to flash the board, and a serial terminal to talk to it.

### Install NXP LinkServer

LinkServer is NXP's free command-line flash and debug tool. It works with the board's onboard MCU-Link debug probe as shipped.

1. Download the Windows installer from the [LinkServer product page](https://www.nxp.com/design/design-center/software/development-software/mcuxpresso-software-and-tools-/linkserver-for-microcontrollers:LINKSERVER) (a free NXP account is required).
2. Run the `.exe` installer. It installs to `C:\NXP\LinkServer_<version>\` and also installs the MCU-Link drivers, so no separate USB driver step is needed on Windows 10 or 11.
3. Open a **new** PowerShell window and verify the installation by navigating to the installation directory:

   ```
   cd C:\NXP\LinkServer_26.9.130    # Adjust as needed to reflect version downloaded
   .\LinkServer --version
   ```
### Install a serial terminal

Install [Tera Term](https://teratermproject.github.io/index-en.html) or [PuTTY](https://www.putty.org/), or use any serial terminal you already have. The board's console runs at **115200 baud, 8 data bits, no parity, 1 stop bit** (115200 8N1).

---

## 5. Set Up the Hardware

1. **Seat the Click.** With the board unpowered, press the ML Vibro Sens Click into the FRDM-MCXN947's mikroBUS socket (the two 8-pin header rows). Line up the pin labels printed on the Click with the labels printed beside the socket, for example `AN` to `AN` and `GND` to `GND`, and press until the Click is fully seated. No jumpers or extra wiring are needed.

   The photo at the top of this guide shows the Click seated: the end that carries the two motors points toward the board's Ethernet and USB connectors.

2. **Connect Ethernet.** Plug the Ethernet cable into the board's RJ45 connector.
3. **Connect USB.** Connect the USB Type-C cable from the PC to the board's **MCU-Link** USB connector (J17), not the second USB connector. This one cable powers the board and carries both the debug probe and the serial console.
4. **Check that the debug probe is visible.** In PowerShell:

   ```
   .\LinkServer probes
   ```

   The probe is listed with its serial number. If the list is empty:

   * Confirm that the cable is a data cable and is plugged into the MCU-Link connector.
   * A probe that has been reflashed with J-Link firmware does not appear in LinkServer. Use the J-Link option in [Host Setup](../../boards/HOST-SETUP.md#option-b-segger-j-link), or restore the MCU-Link CMSIS-DAP firmware with NXP's `MCU-LINK_installer`.

5. **Open the serial console.** In Device Manager, expand **Ports (COM & LPT)**; the board appears as a new `COM<n>` port when it is plugged in. Open that port in the serial terminal at 115200 8N1 and leave it open for the rest of the guide.

---

## 6. Flash the Firmware

Flash the downloaded image from PowerShell. The flash address is embedded in the `.hex` file, so no load address is needed. Adjust the path if you saved the file somewhere other than your Downloads folder:

```
.\LinkServer flash MCXN947:FRDM-MCXN947 load "$env:USERPROFILE\Downloads\frdm_mcxn947_eiq-pdm-vibration.hex"     # Adjust to reflect your file location
```

When flashing completes, the board restarts and the serial console prints its provisioning guide:

```
========================================================
  eIQ PdM VIBRATION -- device is not provisioned
  (no identity stored in NVS)
--------------------------------------------------------
  1) Generate this device's identity ON the device:
        iotcprov provision <your-duid>
  ...
========================================================
```

Press **Enter** in the terminal; the `uart:~$` prompt confirms that the console is live. If nothing is printed, press the board's **RESET** button.

> [!NOTE]
> If LinkServer reports `CRITICAL: Critical error` or `Cannot find MEM-AP`, unplug and replug the MCU-Link USB cable to power-cycle the board, then run the flash command again within a few seconds.

> [!NOTE]
> The stored identity survives reflashing. A board that was provisioned before does not print the guide; it loads its identity and connects.

---

## 7. Import the Device Template

The **device template** defines the telemetry attributes and the commands for this demo. A device's template is fixed when the device is created, so import the template first.

1. Log in to the platform at [console.iotconnect.io](https://console.iotconnect.io).
2. From the navigation panel on the left, hover over the **Devices** (processor) icon and choose **Device** from the sub-menu.<br><img src="../../boards/media/iotconnect/device-page.png" alt="Devices menu with Device selected" width="300"/>
3. At the bottom of the page, select **Templates** from the toolbar.<br><img src="../../boards/media/iotconnect/templates-button.png" alt="Templates entry in the toolbar" width="510"/>
4. At the top-right of the page, select the **Create Template** button.<br><img src="../../boards/media/iotconnect/create-template-button.png" alt="Create Template button" width="165"/>
5. At the top-right of the page, select the **Import** button.<br><img src="../../boards/media/iotconnect/import-button.png" alt="Import button" width="295"/>
6. Click **Browse**, then navigate to and select the downloaded `eiq-pdm-vibration-template.json`.
7. Click **Save**.

The template is added as **eIQ PdM Vibration** (template code `eiqpdmvib`).

---

## 8. Generate the Device Identity

No credentials are compiled into the image. The device generates an EC P-256 key and a self-signed certificate on-chip and stores both in flash. The private key never leaves the board; only the certificate is printed.

1. Choose a **DUID** (Device Unique ID) for the board. This is a name you invent: up to 10 characters, letters and digits only, starting with a letter (for example `MyMCXN`).
2. At the console prompt, enter:

   ```
   iotcprov provision MyMCXN
   ```

3. The console prints the certificate:

   ```
   -----BEGIN CERTIFICATE-----
   MIIB...
   -----END CERTIFICATE-----
   ```

   Select and copy the certificate, including the `-----BEGIN CERTIFICATE-----` and `-----END CERTIFICATE-----` lines. You will paste it into /IOTCONNECT in [Step 9](#9-create-the-device).

---

## 9. Create the Device

In this step you create the device in /IOTCONNECT and register the certificate the board generated in [Step 8](#8-generate-the-device-identity).

1. In the toolbar at the bottom of the page, select **Devices**.<br><img src="../../boards/media/iotconnect/devices-button.png" alt="Devices entry in the toolbar" width="495"/>
2. At the top-right of the page, click **Create Device**.<br><img src="../../boards/media/iotconnect/create-device-button.png" alt="Create Device button" width="260"/>
3. Fill in the fields:
   * **Unique Id:** the DUID you chose in Step 8, entered exactly as you typed it on the console.
   * **Device Name:** a friendly name. Using the DUID again is fine.
   * **Entity:** select the entity to own the device (new accounts have a single option).
   * **Template:** select **eIQ PdM Vibration** (begin typing to filter the list).

   <img src="../../boards/media/iotconnect/device-name.png" alt="Unique Id and Device Name fields" width="495"/>

   <img src="../../boards/media/iotconnect/select-entity.png" alt="Entity selector" width="250"/>

4. Under **Device certificate**, choose **Use my certificate**, then paste the certificate from Step 8 into **Certificate Text**, including the BEGIN and END lines.<br><img src="../../boards/media/iotconnect/use-my-cert.png" alt="Use my certificate option with the Certificate Text box" width="280"/>
5. Click **Save & View**.<br><img src="../../boards/media/iotconnect/save-and-view.png" alt="Completed Create Device form with the Save and View button" width="600"/>

---

## 10. Connect the Device

The device now needs your account details, which /IOTCONNECT provides as a small configuration file.

1. On the device's page, click the paper-and-cog icon at the top right (above **Connection Info**) to download `iotcDeviceConfig.json`.<br><img src="../../boards/media/iotconnect/paper-and-cog.png" alt="Device configuration download icon above Connection Info" width="165"/>
2. At the console prompt, enter `iotc config`, then paste the copied JSON when prompted:

   ```
   iotc config
   ```

3. Open the downloaded file in a text editor such as Notepad and copy its entire contents.

   Paste the contents directly into the serial terminal
   The device stores the settings as soon as it receives the closing brace, and confirms with a line beginning `Stored from iotcDeviceConfig.json:`.

4. Reboot the device to connect:

   ```
   kernel reboot cold
   ```

The board boots, loads its stored identity, and connects: network up, SNTP time sync, /IOTCONNECT discovery, then mutual-TLS MQTT. The console shows:

```
<inf> eiq_pdm: eIQ TSS model ready: 4-class classifier (per-window)
<inf> eiq_pdm: Provisioned as duid=n947vib01 -- bringing up network
<inf> eiq_pdm: Connected. Send C2D 'inject-fault' / 'inject-healthy' / 'motor-stop' to drive the demo.
```

followed by a `vib:` status line each time telemetry is published, every few seconds.

Back in /IOTCONNECT, the device's status changes to **Connected**. Open the device's **Live Data** tab to confirm that telemetry is arriving.

### If the device does not connect

| Symptom | Likely cause | Check / fix |
|---|---|---|
| Provisioning guide is printed again after the reboot | No identity is stored | Repeat [Step 8](#8-generate-the-device-identity), then this step |
| `invalid JSON` or `no cpid/env/uid fields found` after pasting | The paste was incomplete | Run `iotc config` again and paste the whole file, from the opening `{` to the closing `}` |
| `ERROR: FXLS8974 accelerometer not ready` at boot | The Click is not detected | Unplug the board, reseat the Click, and check its orientation ([Step 5](#5-set-up-the-hardware)) |
| Log stops at `Waiting for network connectivity...` | No Ethernet link or no DHCP address | Check the cable and the network port, and confirm that the network hands out addresses by DHCP |
| `eth_nxp_enet_qos_mac: Can't clear SWR` | The Ethernet reference clock is not reaching the MCU, usually because solder jumpers were moved for a camera or LCD setup | Restore the board's default jumper configuration |
| `SNTP sync failed` | NTP (UDP 123) is blocked, or the reply was lost | Confirm the port requirements in [Step 2](#2-prerequisites), then retry with `kernel reboot cold` |
| `iotconnect_sdk_init failed` | /IOTCONNECT discovery could not be reached (TCP 443), or the pasted configuration is not from an AWS-backend account | Confirm the port requirements, then download `iotcDeviceConfig.json` again and repeat this step |
| `connect failed` messages repeat | MQTT (TCP 8883) is blocked, or the device in /IOTCONNECT was created with a different Unique Id or certificate | Confirm the port requirements. If the network is open, delete the device in /IOTCONNECT and repeat [Step 9](#9-create-the-device) with the DUID and certificate from Step 8 |

---

## 11. Import the Dashboard

A ready-made /IOTCONNECT dashboard accompanies this demo: gauges for anomaly score, vibration, and device vitals, a per-axis RMS live chart, one-click motor controls with their acknowledgement history, and a machine-state view.

![MCXN947 Vibro PdM dashboard](docs/images/dashboard.png)

The dashboard binds to the template's `vib.*` and `sys.*` attributes and to its commands, so the template must be imported and the device created ([Steps 7](#7-import-the-device-template) and [9](#9-create-the-device)) before you import it.

1. At the top of the /IOTCONNECT page, select **Create Dashboard**, then **Import dashboard**.
2. Select the downloaded `mcxn947-vibro-pdm_dashboard_export.json`.
3. Name the dashboard and bind the device-bound widgets (the info tiles, the command buttons, and the command history) to your device.
4. Click **Save**.

> [!NOTE]
> The **PdM Status** image widget switches between hosted state images according to `vib.model_class`, the class the model detected. If it comes up empty on your account, edit the widget and re-point its image URLs, or switch it to upload mode.

---

## 12. Run the Demo

Because the Click drives its own motors, you inject a fault from the cloud and watch the on-device model detect it.

Send commands from the dashboard or from the device's **Command** panel in /IOTCONNECT. The dashboard's **Pwr**, **Fault**, and **Both** buttons send `inject-healthy`, `inject-fault`, and `run-both`.

| Command | What you see |
|---|---|
| `inject-healthy` | The balanced motor spins; `vib.state` becomes `healthy` and `vib.model_class` becomes `balanced` |
| `inject-fault` | The unbalanced motor spins; `vib.state` becomes `fault`, `vib.model_class` becomes `unbalanced`, and `vib.anomaly_score` rises toward 1 |
| `run-both` | Both motors spin; `vib.state` becomes `fault` (`vib.model_class` is `both`) |
| `motor-stop` | The motors stop; `vib.state` becomes `healthy` (`vib.model_class` is `idle`) |
| `set-interval <s>` | Changes the reporting interval, in seconds |
| `reboot` | Restarts the device |

A typical sequence is `inject-healthy` for a baseline, then `inject-fault`. The console shows the change with the next report:

```
<inf> eiq_pdm: vib: state=healthy score=0.00 rms=0.460 src=eiq-model (driving balanced)
<inf> eiq_pdm: vib: state=fault score=1.00 rms=0.527 src=eiq-model (driving unbalanced)
```

> [!NOTE]
> The model judges each one-second window on its own. A knock on the board or on the table puts a spike into that window, and a window with a spike in it can read as a single `fault`. Rest the board on a firm surface where it will not be bumped.

### Telemetry

| Attribute | Meaning |
|---|---|
| `vib.state` | Machine state: `healthy` or `fault` |
| `vib.anomaly_score` | The model's fault probability for the window, 0 to 1 |
| `vib.rms_g`, `vib.rms_x`, `vib.rms_y`, `vib.rms_z` | Measured vibration, overall and per axis, in g RMS |
| `vib.motor` | The motor state the cloud requested |
| `vib.model_class` | The raw class the model detected: `idle`, `balanced`, `unbalanced`, or `both` |
| `vib.source` | The classifier in use: `eiq-model` for the prebuilt image |
| `sys.*` | Device vitals: CPU load, heap, uptime, and firmware version |

`vib.motor` is the injected ground truth and `vib.model_class` is what the model detected. The demo is watching the second follow the first within a few seconds.

> [!NOTE]
> To protect your /IOTCONNECT message quota, the firmware stops publishing telemetry after 500 messages per boot, which is roughly 25 minutes at the default reporting interval. The console announces the limit when the device connects and again when it is reached. Reboot the device to reset the count, or change the limit from the console with `iotc limit <n>` (`0` removes the limit).

---

## 13. Going Further

* **[Train Your Own Model](TRAINING.md)** — capture labeled vibration data with the board, train a classifier in eIQ Time Series Studio, and build the connected firmware from source with your model in place of the pretrained one.
* **[Demo Flow and Internals](DEMO.md)** — what the device and the platform are doing at each step of the demo, implementation notes, and a troubleshooting reference.
* **[Demo README](README.md)** — hardware details, the two build phases, and the classifier design.

---

## 14. Resources

* [Demonstration Guide](../../DEMOS.md) — every demonstration in this repository, with its template, prebuilt image, and dashboard
* [Developer Guide](../../DEVELOPER_GUIDE.md) — building the demonstrations from source
* [Host Setup](../../boards/HOST-SETUP.md) — flashing tools and serial console on Windows and Linux, including the J-Link option
* [FRDM-MCXN947 board quickstart](../../boards/frdm-mcxn947/QUICKSTART.md) — board notes and the other demonstrations for this board
* [Releases](https://github.com/avnet-iotconnect/iotc-zephyr-demos/releases) — all prebuilt images, with checksums in `SHA256SUMS.txt`
* Hardware: [FRDM-MCXN947](https://www.nxp.com/design/design-center/development-boards-and-designs/FRDM-MCXN947) · [ML Vibro Sens Click](https://www.mikroe.com/ml-vibro-sens-click)
* [eIQ Time Series Studio](https://www.nxp.com/design/design-center/software/eiq-ai-development-environment/eiq-time-series-studio-for-edge-ai-development:eIQ-TSS)
