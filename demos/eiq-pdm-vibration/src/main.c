/*
 * Copyright (c) 2026 Avnet, Inc.
 * SPDX-License-Identifier: MIT
 *
 * eIQ predictive-maintenance -- vibration (FRDM-MCXN947 + MIKROE ML Vibro Sens
 * Click: FXLS8974CF accelerometer + two onboard DC motors).
 *
 * Two build modes share the same sensor + motor code:
 *
 *  - CAPTURE (default, network-free): drive the motors through a labeled state
 *    cycle and print CSV (VIB,t_ms,state,ax,ay,az) for eIQ Time Series Studio
 *    training. (Phase 1.)
 *
 *  - CONNECT (CONFIG_IOTCONNECT=y, via -DEXTRA_CONF_FILE=connect.conf): connect
 *    to /IOTCONNECT, window the accelerometer, classify the machine state of
 *    each window (the eIQ Time Series Studio model in ./model when one is
 *    present, an RMS-threshold heuristic otherwise), and publish vib.*
 *    telemetry (+ the sys device-vitals sidecar). C2D commands
 *    drive the motors -- inject-fault / inject-healthy / motor-stop -- so a fault
 *    can be injected from the cloud and watched being detected. (Phase 2.)
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <math.h>

#define SAMPLE_HZ   100
#define SAMPLE_MS   (1000 / SAMPLE_HZ)
#define G_PER_MS2   (1.0 / 9.80665)   /* Zephyr accel channels are m/s^2 */

enum vib_state { ST_IDLE, ST_BALANCED, ST_UNBALANCED, ST_BOTH, ST_COUNT };
static const char *const state_name[ST_COUNT] = {
	"idle", "balanced", "unbalanced", "both",
};

static const struct device *const accel = DEVICE_DT_GET(DT_NODELABEL(fxls8974));
static const struct gpio_dt_spec bal =
	GPIO_DT_SPEC_GET(DT_NODELABEL(bal_motor), gpios);
static const struct gpio_dt_spec unb =
	GPIO_DT_SPEC_GET(DT_NODELABEL(unb_motor), gpios);

static bool read_accel(double g[3])
{
	struct sensor_value a[3];

	if (sensor_sample_fetch(accel) != 0 ||
	    sensor_channel_get(accel, SENSOR_CHAN_ACCEL_XYZ, a) != 0) {
		return false;
	}
	g[0] = sensor_value_to_double(&a[0]) * G_PER_MS2;
	g[1] = sensor_value_to_double(&a[1]) * G_PER_MS2;
	g[2] = sensor_value_to_double(&a[2]) * G_PER_MS2;
	return true;
}

/* Apply a motor state. The unbalanced motor is software-pulsed (~30%% duty at
 * 5 Hz via phase_ms) so it is never held at continuous full power. */
static void motors_apply(enum vib_state st, int64_t phase_ms)
{
	bool unb_active = (st == ST_UNBALANCED || st == ST_BOTH);

	gpio_pin_set_dt(&bal, (st == ST_BALANCED || st == ST_BOTH) ? 1 : 0);
	gpio_pin_set_dt(&unb, (unb_active && (phase_ms % 200) < 60) ? 1 : 0);
}

static int hw_init(void)
{
	if (!device_is_ready(accel)) {
		printk("ERROR: FXLS8974 accelerometer not ready\n");
		return -1;
	}
	if (!gpio_is_ready_dt(&bal) || !gpio_is_ready_dt(&unb)) {
		printk("ERROR: vibro-motor GPIOs not ready\n");
		return -1;
	}
	gpio_pin_configure_dt(&bal, GPIO_OUTPUT_INACTIVE);
	gpio_pin_configure_dt(&unb, GPIO_OUTPUT_INACTIVE);

	/* Raise the output data rate. The driver defaults to 6.25 Hz, and the
	 * FXLS8974 only accepts an ODR change in STANDBY, so drop to standby, set
	 * the rate on SENSOR_CHAN_ALL, then re-activate. Without this the sensor
	 * repeats each reading ~16x under a 100 Hz poll -> useless for vibration. */
	extern int fxls8974_set_active(const struct device *dev, uint8_t active);
	struct sensor_value odr = { .val1 = 400, .val2 = 0 };

	(void)fxls8974_set_active(accel, 0x00);   /* standby (ACTIVE bit clear) */
	if (sensor_attr_set(accel, SENSOR_CHAN_ALL,
			    SENSOR_ATTR_SAMPLING_FREQUENCY, &odr) != 0) {
		printk("WARN: could not set ODR (400 Hz); using sensor default\n");
	}
	(void)fxls8974_set_active(accel, 0x01);   /* active */
	return 0;
}

#if !defined(CONFIG_IOTCONNECT)
/* ======================= CAPTURE mode (Phase 1) ========================= */
#define STATE_MS 4000

int main(void)
{
	printk("\n=== eIQ PdM vibration capture (FXLS8974 + onboard motors) ===\n");
	printk("Labeled motor-state cycle @~%d Hz. CSV: VIB,t_ms,state,ax,ay,az\n\n",
	       SAMPLE_HZ);

	if (hw_init()) {
		return 0;
	}
	printk("VIB,t_ms,state,ax_g,ay_g,az_g\n");

	int last = -1;

	while (1) {
		int64_t t = k_uptime_get();
		enum vib_state st = (t / STATE_MS) % ST_COUNT;

		if ((int)st != last) {
			last = st;
			printk("# state -> %s\n", state_name[st]);
		}
		motors_apply(st, t);

		double g[3];

		if (read_accel(g)) {
			printk("VIB,%lld,%s,%.4f,%.4f,%.4f\n", t, state_name[st],
			       g[0], g[1], g[2]);
		}
		k_msleep(SAMPLE_MS);
	}
	return 0;
}

#else
/* ======================= CONNECT mode (Phase 2) ========================= */
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/conn_mgr_monitor.h>
#include <zephyr/net/conn_mgr_connectivity.h>
#include <zephyr/sys/reboot.h>
#include <ctype.h>
#include <stdlib.h>

#include "iotconnect.h"
#include "iotcl.h"
#include "iotcl_telemetry.h"
#include "iotcl_c2d.h"
#include "iotc_time.h"
#include "iotconnect_identity.h"   /* NVS-provisioned device identity */
#if defined(CONFIG_IOTCONNECT_DEVICE_VITALS)
#include "iotconnect_vitals.h"
#endif
#include "quickstart_credentials.h" /* PUBLIC CA roots only (no device key) */

LOG_MODULE_REGISTER(eiq_pdm, LOG_LEVEL_INF);

static void print_guide(const char *reason)
{
	printk("\n");
	printk("========================================================\n");
	printk("  eIQ PdM VIBRATION -- device is not provisioned\n");
	printk("  (%s)\n", reason);
	printk("--------------------------------------------------------\n");
	printk("  1) Generate this device's identity ON the device:\n");
	printk("        iotcprov provision <your-duid>\n");
	printk("  2) In IOTCONNECT: Create Device (Self-Signed) and paste\n");
	printk("     the certificate it printed.\n");
	printk("  3) Paste the downloaded iotcDeviceConfig.json:\n");
	printk("        iotc config\n");
	printk("        { ...paste the json block... }\n");
	printk("  4) Connect:  kernel reboot cold\n");
	printk("========================================================\n\n");
}

#define WINDOW_MS 1000   /* one classification window; see tools/tss_convert.py */
/* The sample loop sleeps SAMPLE_MS per pass, so a window cannot hold more. */
#define WINDOW_SAMPLES (WINDOW_MS / SAMPLE_MS + 4)
#define SETTLE_MS 300    /* after a motor change, before a window may start */
#define LEVEL_CAP_G 0.2  /* see struct vib_features; as in tools/tss_convert.py */
#define VAR_FLOOR 1e-12  /* below this variance (g^2) an axis counts as not moving */

/* What the model classifies: three numbers that describe the vibration in one
 * window. All are taken about the window mean, which removes gravity, so they
 * do not depend on the angle the board rests at. tools/tss_convert.py builds
 * the training rows with the same arithmetic and the same window length.
 *
 *   level         how strong: the RMS over all three axes, in g, capped at
 *                 LEVEL_CAP_G. Above the cap the motors are plainly running;
 *                 how hard the board shakes beyond that differs from board to
 *                 board and rises as the motors warm up, so it is kept away
 *                 from the model.
 *   kurtosis      how spiky: about 1.5 for a smooth sine, 3 for noise, higher
 *                 for short bursts.
 *   median_ratio  how continuous: the median absolute reading divided by the
 *                 RMS; about 1 for a smooth sine, 0.7 for noise, near 0 when
 *                 the vibration comes in short bursts.
 *
 * The last two are worked out per axis and averaged with each axis weighted by
 * its vibration energy. Neither changes with the strength of the vibration. */
struct vib_features {
	double level;
	double kurtosis;
	double median_ratio;
};
#define N_FEATURES 3     /* one training row */

static volatile enum vib_state demo_state = ST_IDLE; /* driven by C2D commands */
static atomic_t motor_changed_at;    /* k_uptime_get_32() of the last motor command */
static int publish_interval_sec = 2;
static double thresh_fault = 0.35;   /* overall g-rms -> "fault"   */
static double thresh_warn  = 0.12;   /* overall g-rms -> "warning" */

static void set_motor_state(enum vib_state st)
{
	demo_state = st;
	atomic_set(&motor_changed_at, (atomic_val_t)k_uptime_get_32());
}

/* The motors are driven from a timer, at the rate the capture firmware drives
 * them from its sample loop. The vibration then matches the training data, and
 * the unbalanced motor keeps its duty cycle between windows. */
static void motor_tick(struct k_timer *timer)
{
	ARG_UNUSED(timer);
	motors_apply(demo_state, k_uptime_get());
}
static K_TIMER_DEFINE(motor_timer, motor_tick, NULL);

#if defined(HAVE_EIQ_MODEL)
/* eIQ Time Series Studio model (drop-in from ./model/, see model/README.md).
 * It is an n-Class classifier over the N_FEATURES numbers of one window:
 * predict(in[]) -> class index (idle/balanced/unbalanced/both) + probabilities. */
#include "TimeSeries.h"

static const tss_cls_task_ops_t *g_cls;   /* NULL until init succeeds */

/* Map a raw model class to the demo-facing health string. The trained classes
 * mirror enum vib_state, so the index lines up 1:1. "both" = balanced+unbalanced
 * together, which is still a fault condition. */
static const char *class_to_health(int cls)
{
	switch (cls) {
	case ST_IDLE:       return "healthy";   /* motor off, no vibration */
	case ST_BALANCED:   return "healthy";
	case ST_UNBALANCED: return "fault";
	case ST_BOTH:       return "fault";
	default:            return "unknown";
	}
}

static void model_init(void)
{
	const tss_task_ops_t *ops = tss_get_task_ops();
	const tss_algo_attribute_t *attr =
		(ops != NULL && ops->algo_attribute != NULL) ? ops->algo_attribute()
							     : NULL;

	if (ops == NULL || ops->task != TASK_CLS ||
	    ops->cls_ops.init() != TSS_SUCCESS) {
		LOG_WRN("eIQ TSS model init failed; falling back to RMS heuristic");
		return;
	}
	/* A model trained on a different set of inputs would be fed the wrong
	 * data, so it is not used. */
	if (attr != NULL && attr->data_len * attr->data_dim != N_FEATURES) {
		LOG_WRN("eIQ TSS model takes %u inputs, not the %d window features; "
			"falling back to RMS heuristic",
			attr->data_len * attr->data_dim, N_FEATURES);
		return;
	}
	g_cls = &ops->cls_ops;
	LOG_INF("eIQ TSS model ready: %d-class classifier (per-window)",
		attr != NULL ? attr->target_num : ST_COUNT);
}

/* Classify one window from its features. Returns the class index and sets
 * *fault_prob = P(unbalanced) + P(both), or returns -1 (leaving *fault_prob
 * alone) when no model is available. */
static int model_classify(const struct vib_features *f, double *fault_prob)
{
	float in[N_FEATURES] = {
		(float)f->level, (float)f->kurtosis, (float)f->median_ratio,
	};
	float prob[ST_COUNT] = {0};
	int cls = -1;

	if (g_cls == NULL || g_cls->predict(in, prob, &cls) != TSS_SUCCESS ||
	    cls < 0 || cls >= ST_COUNT) {
		return -1;
	}
	*fault_prob = (double)prob[ST_UNBALANCED] + (double)prob[ST_BOTH];
	return cls;
}
#endif /* HAVE_EIQ_MODEL */

/* Median of v[0..n-1], n > 0. Sorts v in place (insertion sort: n is ~100). */
static double median_of(float *v, int n)
{
	for (int i = 1; i < n; i++) {
		float x = v[i];
		int j = i - 1;

		while (j >= 0 && v[j] > x) {
			v[j + 1] = v[j];
			j--;
		}
		v[j + 1] = x;
	}
	return (n % 2) ? (double)v[n / 2]
		       : ((double)v[n / 2 - 1] + (double)v[n / 2]) / 2;
}

/* Collect one window of accelerometer samples and reduce it to its features,
 * plus the vibration level per axis and overall (g RMS) for the telemetry. */
static void vib_window(struct vib_features *f, double rms[3], double *overall)
{
	static float win[WINDOW_SAMPLES][3];   /* main thread only */
	static float dev[WINDOW_SAMPLES];
	double sum[3];
	atomic_val_t stamp;
	int n;

	/* Classify settled vibration only, as the training windows are: start
	 * SETTLE_MS after the last motor change, and start again if the motors
	 * change while the window is being collected. */
	do {
		while (k_uptime_get_32() - (uint32_t)atomic_get(&motor_changed_at) <
		       SETTLE_MS) {
			k_msleep(SAMPLE_MS);
		}
		stamp = atomic_get(&motor_changed_at);
		sum[0] = sum[1] = sum[2] = 0;
		n = 0;

		int64_t t0 = k_uptime_get();

		while (k_uptime_get() - t0 < WINDOW_MS && n < WINDOW_SAMPLES &&
		       atomic_get(&motor_changed_at) == stamp) {
			double g[3];

			if (read_accel(g)) {
				for (int i = 0; i < 3; i++) {
					win[n][i] = (float)g[i];
					sum[i] += g[i];
				}
				n++;
			}
			k_msleep(SAMPLE_MS);
		}
	} while (atomic_get(&motor_changed_at) != stamp);

	double total = 0;               /* all axes: the telemetry level  */
	double energy = 0;              /* the axes that are moving       */
	double spiky = 0, steady = 0;   /* energy-weighted sums           */

	for (int i = 0; i < 3; i++) {
		double mean = n ? sum[i] / n : 0;
		double m2 = 0, m4 = 0;   /* 2nd and 4th moments about the mean */

		for (int k = 0; k < n; k++) {
			double d = (double)win[k][i] - mean;

			m2 += d * d;
			m4 += d * d * d * d;
			dev[k] = (float)fabs(d);
		}
		m2 = n ? m2 / n : 0;
		m4 = n ? m4 / n : 0;
		rms[i] = sqrt(m2);
		total += m2;
		if (m2 > VAR_FLOOR) {
			energy += m2;
			spiky += m4 / m2;                        /* m2 * kurtosis   */
			steady += rms[i] * median_of(dev, n);    /* m2 * median/rms */
		}
	}
	*overall = sqrt(total);
	if (energy > VAR_FLOOR) {
		f->level = MIN(sqrt(energy), LEVEL_CAP_G);
		f->kurtosis = spiky / energy;
		f->median_ratio = steady / energy;
	} else {
		f->level = f->kurtosis = f->median_ratio = 0;
	}
}

static const char *classify(double overall, double *score)
{
	double s = (overall - 0.03) / (thresh_fault - 0.03);

	*score = (s < 0) ? 0 : (s > 1) ? 1 : s;
	if (overall >= thresh_fault) {
		return "fault";
	}
	if (overall >= thresh_warn) {
		return "warning";
	}
	return "healthy";
}

static void publish_vib(void)
{
	struct vib_features f;
	double rms[3], overall, score = 0.0;
	int model_class = -1;

	vib_window(&f, rms, &overall);

	const char *st;
	const char *source;

#if defined(HAVE_EIQ_MODEL)
	model_class = model_classify(&f, &score);
	if (model_class >= 0) {
		st = class_to_health(model_class);   /* trained eIQ classifier  */
		source = "eiq-model";
	} else
#endif
	{
		st = classify(overall, &score);    /* RMS-threshold fallback  */
		source = "rms-heuristic";
	}

	IotclMessageHandle msg = iotcl_telemetry_create();

	if (msg == NULL) {
		return;
	}
	iotcl_telemetry_set_string(msg, "vib.state", st);
	iotcl_telemetry_set_number(msg, "vib.anomaly_score", score);
	iotcl_telemetry_set_number(msg, "vib.rms_g", overall);
	iotcl_telemetry_set_number(msg, "vib.rms_x", rms[0]);
	iotcl_telemetry_set_number(msg, "vib.rms_y", rms[1]);
	iotcl_telemetry_set_number(msg, "vib.rms_z", rms[2]);
	iotcl_telemetry_set_string(msg, "vib.motor", state_name[demo_state]);
	iotcl_telemetry_set_string(msg, "vib.source", source);
	if (model_class >= 0) {
		iotcl_telemetry_set_string(msg, "vib.model_class",
					   state_name[model_class]);
	}
#if defined(CONFIG_IOTCONNECT_DEVICE_VITALS)
	iotc_vitals_append(msg);
#endif
	(void)iotcl_mqtt_send_telemetry(msg, false);
	iotcl_telemetry_destroy(msg);
	LOG_INF("vib: state=%s score=%.2f rms=%.3f src=%s (driving %s)",
		st, score, overall, source, state_name[demo_state]);
}

/* --- C2D command handling ------------------------------------------------- */

static bool ci_contains(const char *haystack, const char *needle)
{
	for (const char *h = haystack; *h != '\0'; h++) {
		size_t i = 0;

		while (needle[i] != '\0' &&
		       tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) {
			i++;
		}
		if (needle[i] == '\0') {
			return true;
		}
	}
	return needle[0] == '\0';
}

static void on_command(IotclC2dEventData data)
{
	const char *cmd = iotcl_c2d_get_command(data);
	const char *ack = iotcl_c2d_get_ack_id(data);
	int status = IOTCL_C2D_EVT_CMD_FAILED;

	LOG_INF("C2D command: %s", cmd ? cmd : "(null)");
	if (cmd != NULL) {
		if (ci_contains(cmd, "fault")) {          /* inject-fault */
			set_motor_state(ST_UNBALANCED);
			status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
		} else if (ci_contains(cmd, "healthy")) { /* inject-healthy */
			set_motor_state(ST_BALANCED);
			status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
		} else if (ci_contains(cmd, "both")) {
			set_motor_state(ST_BOTH);
			status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
		} else if (ci_contains(cmd, "stop") || ci_contains(cmd, "idle") ||
			   ci_contains(cmd, "off")) {
			set_motor_state(ST_IDLE);
			status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
		} else if (ci_contains(cmd, "threshold")) {
			double v = atof(strpbrk(cmd, "0123456789") ?: "");

			if (v > 0.0 && v < 2.0) {
				thresh_fault = v;
				status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
			}
		} else if (ci_contains(cmd, "interval")) {
			int v = atoi(strpbrk(cmd, "0123456789") ?: "");

			if (v >= 1 && v <= 3600) {
				publish_interval_sec = v;
				status = IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK;
			}
		} else if (ci_contains(cmd, "reboot")) {
			if (ack != NULL) {
				(void)iotcl_mqtt_send_cmd_ack(
					ack, IOTCL_C2D_EVT_CMD_SUCCESS_WITH_ACK, NULL);
			}
			k_sleep(K_MSEC(500));
			sys_reboot(SYS_REBOOT_COLD);
		}
	}
	if (ack != NULL) {
		(void)iotcl_mqtt_send_cmd_ack(ack, status,
			status == IOTCL_C2D_EVT_CMD_FAILED ? "unknown command" : NULL);
	}
}

/* --- Network bring-up ----------------------------------------------------- */

static K_SEM_DEFINE(l4_connected_sem, 0, 1);
static struct net_mgmt_event_callback l4_cb;
#define L4_EVENT_MASK (NET_EVENT_L4_CONNECTED | NET_EVENT_L4_DISCONNECTED)

static void l4_event_handler(struct net_mgmt_event_callback *cb,
			     uint64_t mgmt_event, struct net_if *iface)
{
	ARG_UNUSED(cb);
	ARG_UNUSED(iface);
	if (mgmt_event == NET_EVENT_L4_CONNECTED) {
		k_sem_give(&l4_connected_sem);
	}
}

static int network_up(void)
{
	struct net_if *iface = net_if_get_default();

	if (iface == NULL) {
		return -ENODEV;
	}
	net_mgmt_init_event_callback(&l4_cb, l4_event_handler, L4_EVENT_MASK);
	net_mgmt_add_event_callback(&l4_cb);
	if (!net_if_is_up(iface)) {
		int ret = net_if_up(iface);

		if (ret && ret != -EALREADY) {
			return ret;
		}
	}
	conn_mgr_mon_resend_status();
	LOG_INF("Waiting for network connectivity...");
	k_sem_take(&l4_connected_sem, K_FOREVER);
	return 0;
}

int main(void)
{
	struct iotc_identity id;
	int ret;

	LOG_INF("eIQ PdM vibration monitor starting");
	if (hw_init()) {
		return 0;
	}
	k_timer_start(&motor_timer, K_NO_WAIT, K_MSEC(SAMPLE_MS));
#if defined(HAVE_EIQ_MODEL)
	model_init();
#endif
	/* Identity is provisioned at the prompt: iotcprov provision <duid>, then
	 * register the printed cert and paste iotcDeviceConfig.json (iotc config). */
	if (iotc_identity_load(&id) != 0) {
		print_guide("no identity stored in NVS");
		return 0; /* stay alive at the shell for provisioning */
	}
	LOG_INF("Provisioned as duid=%s -- bringing up network", id.duid);

	if (network_up() != 0) {
		return 0;
	}
	/* NTP replies right after link-up are often lost or rate-limited,
	 * and TLS needs wall-clock time: retry rather than give up.
	 */
	while ((ret = iotc_time_sync(CONFIG_IOTCONNECT_SNTP_SERVER,
				     CONFIG_IOTCONNECT_SNTP_TIMEOUT_MS)) != 0) {
		LOG_WRN("SNTP sync failed (%d); retrying in 10 s", ret);
		k_sleep(K_SECONDS(10));
	}

	IotConnectClientConfig config;

	iotconnect_sdk_init_config(&config);
#if defined(CONFIG_IOTCONNECT_CT_AWS)
	config.connection_type = IOTC_CT_AWS;
#elif defined(CONFIG_IOTCONNECT_CT_AZURE)
	config.connection_type = IOTC_CT_AZURE;
#endif
	config.cpid = (char *)id.cpid;
	config.env = (char *)id.env;
	config.duid = (char *)id.duid;
	config.auth_info.type = IOTC_AT_X509;
	config.auth_info.ca_cert = broker_ca_pem;      /* public roots, compiled in */
	config.auth_info.ca_cert_len = sizeof(broker_ca_pem);
	config.auth_info.dra_ca = dra_ca_pem;
	config.auth_info.dra_ca_len = sizeof(dra_ca_pem);
	config.auth_info.data.cert_info.device_cert = id.device_cert;   /* from NVS */
	config.auth_info.data.cert_info.device_cert_len = id.device_cert_len;
	config.auth_info.data.cert_info.device_key = id.device_key;     /* from NVS */
	config.auth_info.data.cert_info.device_key_len = id.device_key_len;
	config.cmd_cb = on_command;
	config.verbose = true;

	while ((ret = iotconnect_sdk_init(&config)) != 0) {
		LOG_WRN("iotconnect_sdk_init failed (%d); retrying in 15 s", ret);
		k_sleep(K_SECONDS(15));
	}

	while (true) {
		ret = iotconnect_sdk_connect();
		if (ret) {
			LOG_ERR("connect failed (%d); retrying", ret);
			k_sleep(K_SECONDS(5));
			continue;
		}
		LOG_INF("Connected. Send C2D 'inject-fault' / 'inject-healthy' / "
			"'motor-stop' to drive the demo.");
		while (iotconnect_sdk_is_connected()) {
			publish_vib();
			k_sleep(K_SECONDS(publish_interval_sec));
		}
		iotconnect_sdk_disconnect();
		LOG_WRN("Disconnected; reconnecting...");
	}
	return 0;
}
#endif /* CONFIG_IOTCONNECT */
