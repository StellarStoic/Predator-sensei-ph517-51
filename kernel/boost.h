// SPDX-License-Identifier: GPL-2.0-or-later
/* Fixed PH517-51 queries. Never expose an arbitrary APGeAction operation. */
#define PS_ACTION_GUID "61EF69EA-865C-4BC3-A502-A0DEBA0CB531"

static bool ps_boost_model(void)
{
	return dmi_match(DMI_PRODUCT_NAME, "Predator PH517-51") &&
	       dmi_match(DMI_BIOS_VERSION, "V1.16") &&
	       ps_mask == PS_PH517_SENSORS;
}

static ssize_t boost_probe_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	static const struct {
		const char *name;
		const char *guid;
		u32 method;
		u64 arg;
	} queries[] = {
		{ "coolboost_cap", PS_ACTION_GUID, 2, 7 },
		{ "coolboost_state", PS_ACTION_GUID, 2, 0x207 },
		{ "turbo_led", PS_WMI_GUID, 4, 1 },
	};
	int i, len = 0;

	if (!ps_boost_model())
		return -ENODEV;
	mutex_lock(&test_lock);
	for (i = 0; i < ARRAY_SIZE(queries); i++) {
		u64 raw = 0;
		int ret = ps_wmi_call(queries[i].guid, queries[i].method, queries[i].arg, &raw);

		len += sysfs_emit_at(buf, len, "%s err=%d raw=0x%016llx\n",
				     queries[i].name, ret, raw);
	}
	mutex_unlock(&test_lock);
	return len;
}
static DEVICE_ATTR_RO(boost_probe);

/* Only accept a single-feature offer. A successful state query by itself
 * is insufficient on machines sharing function 7 with performance modes.
 */
static int ps_coolboost_read(void)
{
	u64 cap, state;

	if (!ps_boost_model() || ps_wmi_call(PS_ACTION_GUID, 2, 7, &cap))
		return -EIO;
	if (cap != 0x100)
		return -EOPNOTSUPP;
	if (ps_wmi_call(PS_ACTION_GUID, 2, 0x207, &state))
		return -EIO;
	if (state != 0 && state != 0x100)
		return -EPROTO;
	return (state >> 8) & 1;
}

static ssize_t coolboost_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	int state;

	mutex_lock(&test_lock);
	state = ps_coolboost_read();
	mutex_unlock(&test_lock);
	if (state < 0)
		return state;
	return sysfs_emit(buf, "%d\n", state);
}

/* Firmware can report zero in Auto for minutes after disabling CoolBoost.
 * Permit an explicit increase in cooling from that state. Never treat a
 * missing sensor or invalid mode as an idle fan.
 */
static bool ps_coolboost_ready(const char *phase, bool enabling)
{
	u32 cpu, gpu;
	int ret;

	if (managed_slots || ps_mode(0) != 1 || ps_mode(3) != 1)
		return false;
	ret = ps_control_sample(phase, 0, 1);
	if (ret && !(enabling && ret == -ENODATA))
		return false;
	if (!enabling)
		return !ps_manual_check(0, 1) && !ps_manual_check(3, 1);
	return !ps_sensor(PS_SENSOR_CPU_TEMP, &cpu) && cpu && cpu < 70 &&
	       !ps_sensor(PS_SENSOR_GPU_TEMP, &gpu) && gpu && gpu < 70;
}

static int ps_apply_coolboost(int target)
{
	u64 reply = 0;
	int before = ps_coolboost_read();
	int after, ret;

	if (before < 0)
		return before;
	if (before == target)
		return 0;
	if (!ps_coolboost_ready("before CoolBoost", target))
		return -EBUSY;

	ret = ps_wmi_call(PS_ACTION_GUID, 1, 7ULL | ((u64)target << 16), &reply);
	after = ps_coolboost_read();
	pr_info("predator_sensei: CoolBoost before=%d target=%d after=%d ret=%d status=%llu\n",
		before, target, after, ret, reply & 0xff);
	if (!ret && !(reply & 0xff) && after == target &&
	    ps_coolboost_ready("after CoolBoost", target))
		return 0;

	/* Never blindly toggle on a failed or ambiguous reply. */
	if (!target && after == target && ps_coolboost_read() == target) {
		ret = ps_wmi_call(PS_ACTION_GUID, 1, 7ULL | ((u64)before << 16), &reply);
		pr_warn("predator_sensei: CoolBoost rollback ret=%d readback=%d\n",
			ret, ps_coolboost_read());
	}
	ps_control(0, 1);
	ps_control(3, 1);
	return -EIO;
}

static ssize_t coolboost_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	int ret;

	if (!enable_fan_control || !ps_boost_model())
		return -ENODEV;
	if (!count || memchr(buf, 0, count) ||
	    (!sysfs_streq(buf, "0") && !sysfs_streq(buf, "1")))
		return -EINVAL;
	mutex_lock(&test_lock);
	ret = ps_apply_coolboost(buf[0] == '1');
	mutex_unlock(&test_lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(coolboost);
