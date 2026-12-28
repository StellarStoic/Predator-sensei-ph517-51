// SPDX-License-Identifier: GPL-2.0-or-later
/* Included by fan_control.h. test_lock serializes requests and the watchdog. */
struct ps_manual {
	unsigned int level; /* zero means unmanaged, never sent to the EC */
	unsigned long deadline;
	bool holding;
	unsigned int recovered;
};

static struct ps_manual manual[4]; /* PH517-51 slots 0 and 3 */

static int ps_return_auto(int slot);

static void ps_watch_custom(struct work_struct *work);
static DECLARE_DELAYED_WORK(custom_watch, ps_watch_custom);

/* Both chip temperatures matter. Only the selected tachometer and mode
 * belong to this guard. An Auto peer can legitimately report zero RPM.
 * Keep the stricter two-fan checks in the separate calibration interface.
 */
static int ps_manual_check(int slot, int expected)
{
	u32 cpu, gpu, rpm;
	int sensor = slot == 0 ? PS_SENSOR_CPU_FAN_RPM : PS_SENSOR_GPU_FAN_RPM;

	if (ps_mode(slot) != expected ||
	    ps_sensor(PS_SENSOR_CPU_TEMP, &cpu) ||
	    ps_sensor(PS_SENSOR_GPU_TEMP, &gpu) ||
	    ps_sensor(sensor, &rpm))
		return -EIO;
	if (!cpu || cpu >= 70 || !gpu || gpu >= 70 || rpm < 500 || rpm > 10000)
		return -ERANGE;
	return 0;
}

static int ps_stop_custom(int slot)
{
	int ret;

	manual[slot].deadline = jiffies;
	ret = ps_return_auto(slot);
	ps_control_sample("manual end", slot, ps_mode(slot));
	return ret;
}

/* Permit the initial coast-down. Require three consecutive positive
 * readings after 12 s before ending a hold early. Never chain holds.
 */
static bool ps_hold_finished(int slot)
{
	struct ps_manual *fan = &manual[slot];
	int other = 3 - slot;
	u32 rpm;
	int mode;

	if (!fan->holding)
		return false;
	mode = ps_mode(other);
	if (mode != 1)
		return true;
	if (!time_after_eq(jiffies, fan->deadline - 43 * HZ))
		return false;
	if (ps_sensor(other == 0 ? PS_SENSOR_CPU_FAN_RPM : PS_SENSOR_GPU_FAN_RPM,
		      &rpm) || rpm > 10000)
		return true;
	fan->recovered = rpm >= 500 ? fan->recovered + 1 : 0;
	return fan->recovered >= 3;
}

static void ps_watch_custom(struct work_struct *work)
{
	int slot;

	mutex_lock(&test_lock);
	for (slot = 0; slot <= 3; slot += 3) {
		if (!manual[slot].level)
			continue;
		if (time_after_eq(jiffies, manual[slot].deadline) ||
		    ps_manual_check(slot, 3) || ps_hold_finished(slot))
			ps_stop_custom(slot);
	}
	/* An unconfirmed Auto restoration retains its expired slot for retry. */
	if (manual[0].level || manual[3].level)
		schedule_delayed_work(&custom_watch, HZ);
	mutex_unlock(&test_lock);
}

static int ps_start_custom(int slot, unsigned int level)
{
	struct ps_manual *fan = &manual[slot];
	bool adjusting = fan->level != 0;
	int expected = adjusting ? 3 : ((managed_slots & (1U << slot)) ? 2 : 1);
	int ret;

	if (level < 15 || level > 99)
		return -EINVAL;
	ps_control_sample("before manual", slot, ps_mode(slot));
	ret = ps_manual_check(slot, expected);
	if (ret) {
		if (adjusting)
			ps_stop_custom(slot);
		return ret;
	}

	/* Updating speed in place avoids Auto and preserves this fan's deadline. */
	if (adjusting) {
		if (time_after_eq(jiffies, fan->deadline)) {
			ps_stop_custom(slot);
			return -ETIMEDOUT;
		}
		fan->holding = false;
		if (level == fan->level)
			return 0;
		ret = ps_set_level(slot, level);
	} else {
		managed_slots |= 1U << slot;
		fan->holding = false;
		fan->deadline = jiffies + 60 * HZ;
		ret = ps_select_custom(slot, level);
	}
	fan->level = level;
	if (!ret) {
		msleep(1000);
		ret = ps_manual_check(slot, 3);
		ps_control_sample("after manual", slot, ps_mode(slot));
	}
	if (ret)
		ps_stop_custom(slot);
	/* Never postpone the other fan's pending check. */
	if (fan->level)
		schedule_delayed_work(&custom_watch, HZ);
	return ret;
}

/* Match the measured interpolation in tools/hardware.py. Do not select
 * Max for a temporary hold, since Max has no automatic expiry.
 */
static unsigned int ps_hold_level(int slot, u32 rpm)
{
	static const u32 cpu[] = { 672, 1392, 3597, 3973, 4391 };
	static const u32 gpu[] = { 766, 1533, 3644, 3988, 4347 };
	static const unsigned int levels[] = { 15, 30, 80, 90, 100 };
	const u32 *curve = slot == 0 ? cpu : gpu;
	unsigned int i, span, level;

	if (rpm <= curve[0])
		return levels[0];
	for (i = 1; i < sizeof(levels) / sizeof(levels[0]); i++) {
		if (rpm > curve[i])
			continue;
		span = curve[i] - curve[i - 1];
		level = levels[i - 1] + ((rpm - curve[i - 1]) *
			(levels[i] - levels[i - 1]) + span / 2) / span;
		return level < 100 ? level : 99;
	}
	return 99;
}

/* Called only for an explicit Auto button, before changing the target.
 * Failure to establish the hold must never block a return to Auto.
 */
static bool ps_hold_peer(int slot)
{
	int other = 3 - slot;
	int mode = ps_mode(slot);
	u32 rpm;

	if ((mode != 2 && mode != 3) || manual[slot].holding ||
	    (managed_slots & (1U << other)) || ps_mode(other) != 1)
		return false;
	if (ps_sensor(other == 0 ? PS_SENSOR_CPU_FAN_RPM : PS_SENSOR_GPU_FAN_RPM,
		      &rpm) || rpm < 500 || rpm > 10000)
		return false;
	if (ps_start_custom(other, ps_hold_level(other, rpm)))
		return false;
	manual[other].holding = true;
	manual[other].recovered = 0;
	manual[other].deadline = jiffies + 55 * HZ;
	return true;
}
