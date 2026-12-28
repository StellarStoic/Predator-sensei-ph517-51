// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * predator_sensei.c - Acer gaming WMI probe
 *
 * Part of Predator Sensei (https://github.com/StellarStoic/predator-sensei-ph517-51)
 *
 * Talks to the AcerGamingFunction WMI class
 *   GUID 7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56
 * and exposes temperatures, fan RPM / duty and fan-behavior slots as plain
 * sysfs files under /sys/devices/platform/predator-sensei/.
 *
 * Read-only by default. Root can opt into fan control or a bounded test.
 *
 * WMI encodings (decoded by the Rusty Predator project on a PT515-51):
 *   method 5  GetGamingSysInfo    input (id << 8) | 1
 *                                 output: byte 0 status (0 = ok), bits 8..23 value
 *                                 input 0  -> supported-sensor bitmap in bits 24+
 *   method 15 GetGamingFanBehavior input (1 << slot)
 *                                 output: byte 0 status, 2-bit mode at bit 8 + 2*slot
 *                                 (1 = Auto, 2 = Max, 3 = Custom, 0 = no fan/unset)
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/acpi.h>
#include <linux/dmi.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/slab.h>

#define PS_WMI_GUID		"7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56"

#define PS_M_GET_SYSINFO	5
#define PS_M_GET_FAN_BEHAVIOR	15

/* GetGamingSysInfo sensor ids */
#define PS_SENSOR_CPU_TEMP	1
#define PS_SENSOR_CPU_FAN_RPM	2
#define PS_SENSOR_SYS_TEMP	3
#define PS_SENSOR_GPU_FAN_RPM	6
#define PS_SENSOR_FAN3_RPM	9
#define PS_SENSOR_GPU_TEMP	10
#define PS_SENSOR_CPU_FAN_DUTY	12
#define PS_SENSOR_GPU_FAN_DUTY	16
#define PS_SENSOR_FAN3_DUTY	17

#define PS_NUM_SLOTS		8
#define PS_PROBE_MAX_SENSOR	24

static DEFINE_MUTEX(ps_lock);
static u64 ps_mask;

/*
 * Call one AcerGamingFunction WMI method with a single packed u64 argument.
 * The method returns one packed integer (buffer or integer); we return the raw
 * output in *out so callers can inspect byte 0 (status) themselves.
 */
static int ps_wmi_call(const char *guid, u32 method, u64 in, u64 *out)
{
	struct acpi_buffer input = { sizeof(u64), &in };
	struct acpi_buffer result = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	int ret = 0;

	mutex_lock(&ps_lock);
	status = wmi_evaluate_method(guid, 0, method, &input, &result);
	mutex_unlock(&ps_lock);

	obj = result.pointer;
	if (ACPI_FAILURE(status) || !obj) {
		ret = -EIO;
	} else if (obj->type == ACPI_TYPE_INTEGER) {
		*out = obj->integer.value;
	} else if (obj->type == ACPI_TYPE_BUFFER && obj->buffer.pointer &&
		   obj->buffer.length >= 4 && obj->buffer.length <= 8) {
		__le64 packed = 0;

		memcpy(&packed, obj->buffer.pointer, obj->buffer.length);
		*out = le64_to_cpu(packed);
	} else {
		ret = -EPROTO;
	}
	kfree(obj);
	return ret;
}

static int ps_call(u32 method, u64 in, u64 *out)
{
	return ps_wmi_call(PS_WMI_GUID, method, in, out);
}

/* Read one sensor id: 0 on success, negative errno on WMI/status failure. */
static int ps_sensor(u32 id, u32 *val)
{
	u64 out = 0;
	int ret;

	/* PH517-51 returns status 0 and value 0 for absent sensors. */
	if (!(ps_mask & BIT_ULL(id - 1)))
		return -ENODATA;
	ret = ps_call(PS_M_GET_SYSINFO, ((u64)id << 8) | 1, &out);
	if (ret)
		return ret;
	if ((out & 0xff) != 0)
		return -EIO;
	*val = (u32)((out >> 8) & 0xffff);
	if (!*val && (id == PS_SENSOR_CPU_FAN_RPM || id == PS_SENSOR_GPU_FAN_RPM) &&
	    ps_mask == 0x227 && dmi_match(DMI_PRODUCT_NAME, "Predator PH517-51")) {
		/* Repeat the read-only discovery query used at module load.
		 * Preserve a genuine zero. Never substitute a previous sample.
		 */
		if (ps_call(PS_M_GET_SYSINFO, 0, &out) || (out & 0xff) ||
		    (out >> 24) != ps_mask)
			return -EIO;
		if (ps_call(PS_M_GET_SYSINFO, ((u64)id << 8) | 1, &out) || (out & 0xff))
			return -EIO;
		*val = (out >> 8) & 0xffff;
	}
	return 0;
}

/*
 * One sysfs file per sensor.  Temperatures are reported in millidegrees
 * Celsius (the hwmon convention), fan speeds in RPM, duty in percent.
 */
#define PS_SENSOR_ATTR(name, id, scale)					\
static ssize_t name##_show(struct device *dev,				\
			   struct device_attribute *attr, char *buf)	\
{									\
	u32 v;								\
	int ret = ps_sensor(id, &v);					\
									\
	if (ret)							\
		return ret;						\
	return sysfs_emit(buf, "%u\n", v * (scale));			\
}									\
static DEVICE_ATTR_RO(name)

PS_SENSOR_ATTR(cpu_temp,	PS_SENSOR_CPU_TEMP,	1000);
PS_SENSOR_ATTR(sys_temp,	PS_SENSOR_SYS_TEMP,	1000);
PS_SENSOR_ATTR(gpu_temp,	PS_SENSOR_GPU_TEMP,	1000);
PS_SENSOR_ATTR(cpu_fan_rpm,	PS_SENSOR_CPU_FAN_RPM,	1);
PS_SENSOR_ATTR(gpu_fan_rpm,	PS_SENSOR_GPU_FAN_RPM,	1);
PS_SENSOR_ATTR(fan3_rpm,	PS_SENSOR_FAN3_RPM,	1);
PS_SENSOR_ATTR(cpu_fan_duty,	PS_SENSOR_CPU_FAN_DUTY,	1);
PS_SENSOR_ATTR(gpu_fan_duty,	PS_SENSOR_GPU_FAN_DUTY,	1);
PS_SENSOR_ATTR(fan3_duty,	PS_SENSOR_FAN3_DUTY,	1);

/* Supported-sensor bitmap: GetGamingSysInfo(0) -> bits 24+ of the output. */
static ssize_t supported_sensors_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "0x%llx\n", ps_mask);
}
static DEVICE_ATTR_RO(supported_sensors);

/*
 * Fan-behavior slots: for each slot 0..7 read GetGamingFanBehavior(1 << slot).
 * Prints "<slot>=<mode>" pairs, mode: - = no fan/error, 0 unset, 1 auto,
 * 2 max, 3 custom.
 */
static ssize_t fan_slots_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	ssize_t len = 0;
	int slot;

	for (slot = 0; slot < PS_NUM_SLOTS; slot++) {
		u64 out = 0;
		int mode = -1;

		if (!ps_call(PS_M_GET_FAN_BEHAVIOR, 1ULL << slot, &out) &&
		    (out & 0xff) == 0)
			mode = (int)(((out >> 8) >> (2 * slot)) & 3);

		if (mode < 0)
			len += sysfs_emit_at(buf, len, "slot%d=- ", slot);
		else
			len += sysfs_emit_at(buf, len, "slot%d=%d ", slot, mode);
	}
	len += sysfs_emit_at(buf, len, "\n");
	return len;
}
static DEVICE_ATTR_RO(fan_slots);

/*
 * Raw probe of every sensor id we know about: one line per id
 * "id=<id> status=<n> raw=<hex> value=<v>".  Useful to discover which ids a
 * model answers to before trusting any of them.
 */
static ssize_t probe_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	ssize_t len = 0;
	u32 id;

	for (id = 1; id <= PS_PROBE_MAX_SENSOR; id++) {
		u64 out = 0;
		int ret;

		ret = ps_call(PS_M_GET_SYSINFO, ((u64)id << 8) | 1, &out);
		if (ret) {
			len += sysfs_emit_at(buf, len, "id=%u error=%d\n", id, ret);
			continue;
		}
		len += sysfs_emit_at(buf, len,
				     "id=%u status=%llu raw=0x%016llx value=%llu\n",
				     id, out & 0xff, out, (out >> 8) & 0xffff);
	}
	return len;
}
static DEVICE_ATTR_RO(probe);

#include "fan_test.h"
#include "fan_control.h"
#include "keyboard.h"
#include "boost.h"

static struct attribute *ps_attrs[] = {
	&dev_attr_supported_sensors.attr,
	&dev_attr_cpu_temp.attr,
	&dev_attr_sys_temp.attr,
	&dev_attr_gpu_temp.attr,
	&dev_attr_cpu_fan_rpm.attr,
	&dev_attr_gpu_fan_rpm.attr,
	&dev_attr_fan3_rpm.attr,
	&dev_attr_cpu_fan_duty.attr,
	&dev_attr_gpu_fan_duty.attr,
	&dev_attr_fan3_duty.attr,
	&dev_attr_fan_slots.attr,
	&dev_attr_probe.attr,
	&dev_attr_boost_probe.attr,
	NULL,
};

static const struct attribute_group ps_group = {
	.attrs = ps_attrs,
};

static struct attribute *test_attrs[] = {
	&dev_attr_fan_test.attr,
	NULL,
};

static const struct attribute_group test_group = {
	.attrs = test_attrs,
};

static ssize_t fan_hold_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	ssize_t len;

	mutex_lock(&test_lock);
	len = sysfs_emit(buf, "%s\n", manual[0].holding ? "CPU" :
			 manual[3].holding ? "GPU" : "none");
	mutex_unlock(&test_lock);
	return len;
}
static DEVICE_ATTR_RO(fan_hold);

static struct platform_device *ps_pdev;
#include "quick_keys.h"

static struct attribute *control_attrs[] = {
	&dev_attr_quick_key.attr,
	&dev_attr_coolboost.attr,
	&dev_attr_fan_hold.attr,
	&dev_attr_fan_mode.attr,
	&dev_attr_keyboard_rgb.attr,
	NULL,
};

static const struct attribute_group control_group = {
	.attrs = control_attrs,
};

static const struct attribute_group *ps_groups[] = {
	&ps_group,
	NULL, /* Optional test or control group */
	NULL,
};


static int __init ps_init(void)
{
	u64 out;
	int ret;

	if (!wmi_has_guid(PS_WMI_GUID)) {
		pr_warn("predator_sensei: AcerGamingFunction WMI GUID not found\n");
		return -ENODEV;
	}

	if (!dmi_match(DMI_PRODUCT_NAME, "Predator PH517-51"))
		pr_warn("predator_sensei: untested model '%s' (developed for Predator PH517-51)\n",
			dmi_get_system_info(DMI_PRODUCT_NAME));

	ret = ps_call(PS_M_GET_SYSINFO, 0, &out);
	if (ret || (out & 0xff) || !(out >> 24))
		pr_warn("predator_sensei: no sensor bitmap, raw probe only\n");
	else
		ps_mask = out >> 24;

	if (enable_fan_test && enable_fan_control)
		return -EINVAL;
	if (enable_fan_test || enable_fan_control) {
		if (!dmi_match(DMI_PRODUCT_NAME, "Predator PH517-51") ||
		    !dmi_match(DMI_BIOS_VERSION, "V1.16") || ps_mask != PS_PH517_SENSORS)
			return -ENODEV;
		ps_groups[1] = enable_fan_test ? &test_group : &control_group;
	}

	ps_pdev = platform_device_alloc("predator-sensei", PLATFORM_DEVID_NONE);
	if (!ps_pdev)
		return -ENOMEM;

	ps_pdev->dev.groups = ps_groups;
	ret = platform_device_add(ps_pdev);
	if (ret) {
		platform_device_put(ps_pdev);
		return ret;
	}

	if (enable_fan_control && enable_quick_keys)
		ps_keys_start();

	pr_info("predator_sensei: loaded (%s)\n",
		enable_fan_test ? "test" : enable_fan_control ? "control" : "read-only");
	return 0;
}

static void __exit ps_exit(void)
{
	if (keys_registered)
		wmi_driver_unregister(&ps_key_driver);
	platform_device_unregister(ps_pdev);
	ps_restore();
	ps_release_fans();
	pr_info("predator_sensei: unloaded\n");
}

module_init(ps_init);
module_exit(ps_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("StellarStoic");
MODULE_DESCRIPTION("Predator Sensei: Acer Predator gaming WMI probe (temps, fans)");
MODULE_VERSION("0.8.0");
/* Load explicitly. WMI modalias autoload would preempt the control service. */
