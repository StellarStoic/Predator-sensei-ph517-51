// SPDX-License-Identifier: GPL-2.0-or-later
/* Included by predator_sensei.c. Explicit, bounded PH517-51 diagnostics. */

#define PS_M_SET_FAN_BEHAVIOR 14
#define PS_M_SET_FAN_SPEED 16
#define PS_PH517_SENSORS 0x227

static bool enable_fan_test;
module_param(enable_fan_test, bool, 0400);
MODULE_PARM_DESC(enable_fan_test, "Allow bounded, root-only Max or Custom measurements");

static DEFINE_MUTEX(test_lock);
static char test_log[2048] = "No test run\n";
static size_t test_len;
static int restore_slot = -1;

#define test_record(fmt, ...) \
	test_len += scnprintf(test_log + test_len, sizeof(test_log) - test_len, \
			      fmt, ##__VA_ARGS__)

static int ps_mode(int slot)
{
	u64 out;

	if (ps_call(PS_M_GET_FAN_BEHAVIOR, BIT_ULL(slot), &out) || (out & 0xff))
		return -EIO;
	return (out >> (8 + 2 * slot)) & 3;
}

static int ps_set_mode(int slot, int mode)
{
	u64 in = BIT_ULL(slot) | ((u64)mode << (16 + 2 * slot));
	u64 out;

	if (ps_call(PS_M_SET_FAN_BEHAVIOR, in, &out) || (out & 0xff))
		return -EIO;
	return 0;
}

static int ps_restore(void)
{
	int slot = restore_slot;

	if (slot < 0)
		return 0;
	if (ps_mode(slot) != 1) {
		/* Even a failed method reply may have changed the hardware. */
		ps_set_mode(slot, 1);
		if (ps_mode(slot) != 1) {
			pr_err("predator_sensei: cannot verify Auto on slot %d\n", slot);
			return -EIO;
		}
	}
	restore_slot = -1;
	return 0;
}

static int ps_sample(const char *phase, int slot, int expected, u32 *rpm)
{
	u32 cpu, gpu, cpu_rpm, gpu_rpm;
	int a = ps_mode(0);
	int b = ps_mode(3);

	if (ps_sensor(PS_SENSOR_CPU_TEMP, &cpu) ||
	    ps_sensor(PS_SENSOR_GPU_TEMP, &gpu) ||
	    ps_sensor(PS_SENSOR_CPU_FAN_RPM, &cpu_rpm) ||
	    ps_sensor(PS_SENSOR_GPU_FAN_RPM, &gpu_rpm)) {
		if (phase)
			test_record("%s: sensor read failed\n", phase);
		return -EIO;
	}
	if (phase)
		test_record("%s: slot0=%d slot3=%d CPU=%uC %urpm GPU=%uC %urpm\n",
			    phase, a, b, cpu, cpu_rpm, gpu, gpu_rpm);
	if (rpm) {
		*rpm = slot == 0 ? cpu_rpm : gpu_rpm;
		if (cpu >= 70 || gpu >= 70 || cpu_rpm < 500 || gpu_rpm < 500)
			return -ERANGE;
	}
	if (a != (slot == 0 ? expected : 1) || b != (slot == 3 ? expected : 1) ||
	    !cpu || cpu >= 85 || !gpu || gpu >= 85 ||
	    !cpu_rpm || cpu_rpm > 10000 || !gpu_rpm || gpu_rpm > 10000)
		return -ERANGE;
	return 0;
}

static int ps_set_level(int slot, unsigned int level)
{
	u64 out;

	if (level < 15 || level > 99)
		return -EINVAL;
	if (ps_call(PS_M_SET_FAN_SPEED, (slot + 1) | ((u64)level << 8), &out) ||
	    (out & 0xff))
		return -EIO;
	return 0;
}

static int ps_select_custom(int slot, unsigned int level)
{
	int ret;

	/* Issue the speed immediately after selecting Custom. */
	ret = ps_set_mode(slot, 3);
	return ret ? ret : ps_set_level(slot, level);
}

/* One fixed firmware setpoint per run. Never accept a raw speed. */
static int ps_custom_trial(int slot, unsigned int level)
{
	u32 rpm, low = 10001, high = 0, sum = 0;
	int ret, i;

	ret = ps_select_custom(slot, level);
	if (ret) {
		test_record("Custom request rejected (%d)\n", ret);
		return ret;
	}
	for (i = 1; i <= 8; i++) {
		if (msleep_interruptible(1000))
			return -EINTR;
		test_record("+%ds ", i);
		ret = ps_sample("custom", slot, 3, &rpm);
		if (ret)
			return ret;
		if (i >= 6) {
			sum += rpm;
			if (rpm < low)
				low = rpm;
			if (rpm > high)
				high = rpm;
		}
	}
	test_record("slot=%d firmware=%u final3_mean_rpm=%u range=%u-%u\n",
		    slot, level, (sum + 1) / 3, low, high);
	return 0;
}

static ssize_t fan_test_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	int slot, ret, i;
	unsigned int level = 0;
	u32 baseline;

	if (!enable_fan_test || !dmi_match(DMI_PRODUCT_NAME, "Predator PH517-51") ||
	    !dmi_match(DMI_BIOS_VERSION, "V1.16") || ps_mask != PS_PH517_SENSORS)
		return -ENODEV;
	if (sysfs_streq(buf, "cpu90") || sysfs_streq(buf, "gpu90")) {
		slot = buf[0] == 'c' ? 0 : 3;
		level = 90;
	} else if (sysfs_streq(buf, "cpu80") || sysfs_streq(buf, "gpu80")) {
		slot = buf[0] == 'c' ? 0 : 3;
		level = 80;
	} else if (sysfs_streq(buf, "cpu30") || sysfs_streq(buf, "gpu30")) {
		slot = buf[0] == 'c' ? 0 : 3;
		level = 30;
	} else if (sysfs_streq(buf, "cpu15") || sysfs_streq(buf, "gpu15")) {
		slot = buf[0] == 'c' ? 0 : 3;
		level = 15;
	} else if (kstrtoint(buf, 10, &slot) || (slot != 0 && slot != 3))
		return -EINVAL;
	if (!mutex_trylock(&test_lock))
		return -EBUSY;

	test_len = 0;
	test_record("Testing slot %d (1=Auto, 2=Max, 3=Custom)\n", slot);
	if (level)
		test_record("Firmware request=%u speed ID=%d\n", level, slot + 1);
	ret = ps_restore();
	if (ret)
		goto done;
	ret = ps_sample("before", slot, 1, level ? &baseline : NULL);
	if (ret)
		goto done;

	restore_slot = slot;
	if (level) {
		ret = ps_custom_trial(slot, level);
		goto restore;
	}
	ret = ps_set_mode(slot, 2);
	for (i = 0; !ret && i < 7; i++) {
		if (msleep_interruptible(1000)) {
			ret = -EINTR;
			break;
		}
		ret = ps_sample("max", slot, 2, NULL);
	}
restore:
	if (ps_restore())
		ret = -EIO;
	if (ps_sample("after", slot, 1, NULL))
		ret = -EIO;
done:
	if (restore_slot >= 0)
		test_record("WARNING: Auto unconfirmed. Unload to retry restoration.\n");
	test_record("result=%d\n", ret);
	mutex_unlock(&test_lock);
	return ret ? ret : count;
}

static ssize_t fan_test_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	ssize_t len;

	mutex_lock(&test_lock);
	len = sysfs_emit(buf, "%s", test_log);
	mutex_unlock(&test_lock);
	return len;
}
static DEVICE_ATTR_ADMIN_RW(fan_test);
