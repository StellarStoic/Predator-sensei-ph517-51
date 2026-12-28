// SPDX-License-Identifier: GPL-2.0-or-later
/* Mutually exclusive with fan_test. Track Max and Manual requests made here. */
static bool enable_fan_control;
module_param(enable_fan_control, bool, 0400);
MODULE_PARM_DESC(enable_fan_control, "Enable session fan and static keyboard controls");

static unsigned int managed_slots;

static int ps_control_sample(const char *phase, int slot, int mode)
{
	u32 cpu, gpu, cpu_rpm, gpu_rpm;

	if (ps_sensor(PS_SENSOR_CPU_TEMP, &cpu) ||
	    ps_sensor(PS_SENSOR_GPU_TEMP, &gpu) ||
	    ps_sensor(PS_SENSOR_CPU_FAN_RPM, &cpu_rpm) ||
	    ps_sensor(PS_SENSOR_GPU_FAN_RPM, &gpu_rpm))
		return -EIO;

	pr_info("predator_sensei: %s slot%d=%d CPU=%uC %urpm GPU=%uC %urpm\n",
		phase, slot, mode, cpu, cpu_rpm, gpu, gpu_rpm);
	if (!cpu || cpu >= 85 || !gpu || gpu >= 85 ||
	    cpu_rpm > 10000 || gpu_rpm > 10000)
		return -ERANGE;
	/* A stopped fan must still be able to receive a Max request. */
	return (slot == 0 ? cpu_rpm : gpu_rpm) ? 0 : -ENODATA;
}

#include "custom.h"

static int ps_return_auto(int slot)
{
	if (ps_mode(slot) != 1) {
		ps_set_mode(slot, 1);
		if (ps_mode(slot) != 1) {
			pr_err("predator_sensei: Auto unconfirmed on slot %d\n", slot);
			return -EIO;
		}
	}
	manual[slot] = (struct ps_manual){ 0 };
	managed_slots &= ~(1U << slot);
	return 0;
}

static int ps_control(int slot, int target)
{
	int before = ps_mode(slot);
	int ret = ps_control_sample("before", slot, before);

	/* Never block a return to Auto on a bad temperature or tachometer. */
	if (target == 1) {
		ret = ps_return_auto(slot);
		ps_control_sample("after", slot, ps_mode(slot));
		return ret;
	}

	if (before == 2)
		return ret;
	if ((ret && ret != -ENODATA) || (before != 1 && !(before == 3 && manual[slot].level))) {
		if (managed_slots & (1U << slot))
			ps_return_auto(slot);
		return -EIO;
	}

	managed_slots |= 1U << slot;
	ret = ps_set_mode(slot, 2);
	if (!ret) {
		int i;

		for (i = 0; i < 3; i++) {
			msleep(1000);
			if (ps_mode(slot) != 2)
				break;
			ret = ps_control_sample("after", slot, 2);
			if (!ret) {
				manual[slot] = (struct ps_manual){ 0 };
				return 0;
			}
			if (ret != -ENODATA)
				break;
		}
	}

	/* A failed reply can still mean the controller changed state. */
	ps_return_auto(slot);
	ps_control_sample("rollback", slot, ps_mode(slot));
	return -EIO;
}

/* A cooling-only preset. No LED, power, clock or misc-setting writes.
 * Enter from Auto only so rollback never loses a user's Manual setting.
 * test_lock covers both operations and their readback.
 */
static int ps_turbo_fans(bool on)
{
	int cpu = ps_mode(0), gpu = ps_mode(3);
	int ret, first, second;

	if (on) {
		if (cpu != 1 || gpu != 1 || managed_slots)
			return -EBUSY;
		ret = ps_control(0, 2);
		if (!ret)
			ret = ps_control(3, 2);
		if (!ret && ps_mode(0) == 2 && ps_mode(3) == 2 &&
		    !ps_control_sample("turbo fans", 0, 2) &&
		    !ps_control_sample("turbo fans", 3, 2))
			return 0;
	} else {
		if (cpu != 2 || gpu != 2 || managed_slots != 9)
			return -EBUSY;
	}
	/* Always attempt both releases, even when the first one fails. */
	first = (managed_slots & 1) ? ps_control(0, 1) : 0;
	second = (managed_slots & 8) ? ps_control(3, 1) : 0;
	return (on || first || second) ? -EIO : 0;
}

static ssize_t fan_mode_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	int slot, target, ret;
	bool hold = false;

	if (!enable_fan_control)
		return -ENODEV;
	if (count < 7 || memchr(buf, 0, count))
		return -EINVAL;
	if (sysfs_streq(buf, "both max") || sysfs_streq(buf, "both release")) {
		mutex_lock(&test_lock);
		ret = ps_turbo_fans(sysfs_streq(buf, "both max"));
		mutex_unlock(&test_lock);
		return ret ? ret : count;
	}
	if (!strncmp(buf, "cpu ", 4))
		slot = 0;
	else if (!strncmp(buf, "gpu ", 4))
		slot = 3;
	else
		return -EINVAL;
	if (sysfs_streq(buf + 4, "auto")) {
		target = 1;
		hold = true;
	} else if (sysfs_streq(buf + 4, "release"))
		target = 1;
	else if (sysfs_streq(buf + 4, "max"))
		target = 2;
	else if ((count == 12 || (count == 13 && buf[12] == '\n')) &&
		 !strncmp(buf + 4, "custom", 6) &&
		 (buf[10] >= '1' && buf[10] <= '9') &&
		 buf[11] >= '0' && buf[11] <= '9')
		target = (buf[10] - '0') * 10 + (buf[11] - '0');
	else
		return -EINVAL;

	mutex_lock(&test_lock);
	hold = hold && ps_hold_peer(slot);
	if (target > 2)
		ret = ps_start_custom(slot, target);
	else if (target == 1 && manual[slot].level)
		ret = ps_stop_custom(slot);
	else
		ret = ps_control(slot, target);
	if (hold && (ret || ps_manual_check(3 - slot, 3)))
		ps_stop_custom(3 - slot);
	mutex_unlock(&test_lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_WO(fan_mode);

static void ps_release_fans(void)
{
	int slot;

	cancel_delayed_work_sync(&custom_watch);
	for (slot = 0; slot <= 3; slot += 3) {
		if (!(managed_slots & (1U << slot)))
			continue;
		ps_control(slot, 1);
	}
}
