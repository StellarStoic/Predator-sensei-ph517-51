// SPDX-License-Identifier: GPL-2.0-or-later
/* Exercise the actual diagnostic with simulated firmware, without loading a module. */
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef unsigned long long u64;
typedef uint32_t u32;
struct device;
struct device_attribute;
#define BIT_ULL(n) (1ULL << (n))
#define PS_M_GET_FAN_BEHAVIOR 15
#define PS_SENSOR_CPU_TEMP 1
#define PS_SENSOR_GPU_TEMP 10
#define PS_SENSOR_CPU_FAN_RPM 2
#define PS_SENSOR_GPU_FAN_RPM 6
#define module_param(...)
#define MODULE_PARM_DESC(...)
#define DEFINE_MUTEX(n) int n __attribute__((unused))
#define mutex_trylock(n) true
#define mutex_lock(n)
#define mutex_unlock(n)
#define pr_err(...) ((void)0)
#define dmi_match(...) true
#define scnprintf snprintf
#define sysfs_emit(buf, ...) snprintf(buf, 4096, __VA_ARGS__)
#define DEVICE_ATTR_ADMIN_RW(n) int dummy __attribute__((unused))
#define kstrtoint(s, base, p) (sscanf(s, "%d", p) != 1)

static int mode[4] = {1, 0, 0, 1};
static int writes, ticks, failure, speeds;
static int peer_at_auto;
static u64 ps_mask = 0x227;
enum { NORMAL, INTERRUPT, FAILED_MAX, FAILED_AUTO, HIGH_TEMP, ZERO_AUTO, STUCK_ZERO, BAD_SPEED, LOST_RPM, CPU_TRACE, GPU_TRACE, FAILED_GPU_MAX };

static int msleep_interruptible(int ms)
{
	assert(ms == 1000);
	ticks++;
	return failure == INTERRUPT;
}

static int ps_sensor(int id, u32 *out)
{
	static const u32 cpu_trace[] = {2083, 3213, 3717, 3970, 3993, 3993, 3970, 3963, 3985};

	static const u32 gpu_trace[] = {1996, 3242, 3756, 3906, 3985, 3985, 3985, 3993, 3985};

	if (failure == GPU_TRACE && id == PS_SENSOR_GPU_FAN_RPM) {
		assert(ticks >= 0 && ticks <= 8);
		*out = gpu_trace[ticks];
		return 0;
	}
	*out = id == 1 || id == 10 ? 45 : 2000;
	if (failure == CPU_TRACE && id == PS_SENSOR_CPU_FAN_RPM) {
		assert(ticks >= 0 && ticks <= 8);
		*out = cpu_trace[ticks];
	}
	if ((id == 2 || id == 6) && (failure == STUCK_ZERO ||
	    (failure == ZERO_AUTO && mode[id == 2 ? 0 : 3] == 1)))
		*out = 0;
	if (failure == LOST_RPM && ticks && id == 2)
		*out = 0;
	if (failure == HIGH_TEMP && ticks && id == 1)
		*out = 90;
	return 0;
}

static int ps_call(int method, u64 in, u64 *out)
{
	int slot = in & 1 ? 0 : 3;
	*out = 0;
	if (method == 15) {
		assert(in == BIT_ULL(slot));
		*out = (u64)mode[slot] << (8 + 2 * slot);
		return 0;
	}
	if (method == 16) {
		assert((in >> 8) >= 15 && (in >> 8) <= 99);
		assert((in & 0xff) == slot + 1U);
		assert(mode[slot] == 3);
		speeds++;
		if (failure == BAD_SPEED)
			*out = 2;
		return 0;
	}
	assert(method == 14);
	assert(in == 0x30001 || in == 0xc00008 || in == 0x10001 || in == 0x20001 || in == 0x400008 || in == 0x800008);
	writes++;
	int next = in >> (16 + 2 * slot);
	assert(next != mode[slot]);
	if (next == 1)
		peer_at_auto = mode[3 - slot];
	if (failure == FAILED_AUTO && next == 1)
		return -EIO;
	mode[slot] = next;
	return (failure == FAILED_MAX || (failure == FAILED_GPU_MAX && slot == 3)) && next == 2 ? -EIO : 0;
}

#define sysfs_streq(a,b) (strcmp(a,b) == 0)
#include "../kernel/fan_test.h"

#define msleep(ms) ((void)msleep_interruptible(ms))
#define DEVICE_ATTR_WO(n) int dummy_control __attribute__((unused))
#define pr_info(...) ((void)0)
struct work_struct;
static unsigned long jiffies;
#define HZ 100
#define time_after_eq(a, b) ((a) >= (b))
#define DECLARE_DELAYED_WORK(name, fn) bool name
#define mod_delayed_work(queue, item, delay) (*(item) = true)
#define schedule_delayed_work(item, delay) (*(item) = true)
#define cancel_delayed_work_sync(item) (*(item) = false)
#include "../kernel/fan_control.h"

static int command(const char *text)
{
	return fan_mode_store(NULL, NULL, text, strlen(text));
}

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define DEVICE_ATTR_RO(n) int dummy_##n __attribute__((unused))
#define DEVICE_ATTR_RW(n) int dummy_##n __attribute__((unused))
#define sysfs_emit_at(b, n, ...) snprintf(b + n, 4096 - n, __VA_ARGS__)
#define PS_WMI_GUID "gaming"
#define pr_warn(...) ((void)0)

static u64 offer, state;
static int boost_writes, fail_boost;
static int ps_wmi_call(const char *guid, u32 method, u64 arg, u64 *out)
{
	if (!strcmp(guid, PS_WMI_GUID)) {
		assert(method == 4 && arg == 1);
		*out = 1;
	} else if (method == 2) {
		assert(arg == 7 || arg == 0x207);
		*out = arg == 7 ? offer : state;
	} else {
		assert(method == 1 && (arg == 7 || arg == 0x10007));
		boost_writes++;
		state = arg == 7 ? 0 : 0x100;
		*out = 0;
		if (fail_boost && boost_writes == 1)
			return -EIO;
	}
	return 0;
}
#include "../kernel/boost.h"

static void test_boost(void)
{
	char buf[4096];

	failure = NORMAL;
	ps_mask = 0x227;
	assert(boost_probe_show(NULL, NULL, buf) > 0 && !boost_writes);
	assert(strstr(buf, "coolboost_cap") && strstr(buf, "turbo_led"));
	assert(coolboost_store(NULL, NULL, "1", 1) < 0 && !boost_writes);
	offer = 0x30000;
	assert(coolboost_store(NULL, NULL, "1", 1) < 0 && !boost_writes);
	offer = 0x100;
	state = 0xe1;
	assert(coolboost_store(NULL, NULL, "1", 1) < 0 && !boost_writes);
	state = 0;
	assert(coolboost_show(NULL, NULL, buf) == 2 && !strcmp(buf, "0\n"));
	assert(coolboost_store(NULL, NULL, "9", 1) < 0 && !boost_writes);
	assert(command("cpu max") > 0);
	assert(coolboost_store(NULL, NULL, "1", 1) < 0 && !boost_writes);
	ps_release_fans();
	assert(coolboost_store(NULL, NULL, "1", 1) == 1 && boost_writes == 1);
	assert(coolboost_store(NULL, NULL, "1", 1) == 1 && boost_writes == 1);
	assert(coolboost_store(NULL, NULL, "0", 1) == 1 && boost_writes == 2 && !state);
	failure = ZERO_AUTO;
	assert(coolboost_store(NULL, NULL, "1", 1) == 1 && state == 0x100);
	assert(coolboost_store(NULL, NULL, "0", 1) < 0 && state == 0x100);
	failure = NORMAL;
	boost_writes = 0;
	fail_boost = 1;
	assert(coolboost_store(NULL, NULL, "0", 1) < 0 && boost_writes == 2 && state == 0x100);
	assert(mode[0] == 1 && mode[3] == 1);
	puts("CoolBoost guard simulations passed");
}

static void test_custom(void)
{
	enable_fan_control = true;
	ticks = writes = speeds = 0;
	failure = NORMAL;
	assert(command("cpu custom14") < 0 && !writes);
	assert(command("cpu custom00") < 0 && !writes);
	assert(command("cpu custom100") < 0 && !writes);
	assert(command("gpu custom9x") < 0 && !writes);
	assert(command("cpu custom80") > 0 && custom_watch && mode[0] == 3);
	unsigned long deadline = manual[0].deadline;
	jiffies += 3 * HZ;
	assert(command("cpu custom15") > 0 && speeds == 2 && writes == 1);
	assert(command("cpu custom15") > 0 && speeds == 2 && writes == 1);
	assert(command("cpu custom57") > 0 && speeds == 3 && writes == 1);
	assert(command("cpu custom99") > 0 && speeds == 4 && writes == 1);
	assert(manual[0].deadline == deadline);
	jiffies = manual[0].deadline - 1;
	ps_watch_custom(NULL);
	assert(mode[0] == 3);
	jiffies++;
	ps_watch_custom(NULL);
	assert(mode[0] == 1 && !managed_slots && !manual[0].level && !manual[3].level);

	ticks = 0;
	assert(command("gpu custom90") > 0);
	failure = HIGH_TEMP;
	ps_watch_custom(NULL);
	assert(mode[3] == 1 && !managed_slots);

	ticks = 0;
	failure = NORMAL;
	assert(command("cpu custom90") > 0);
	failure = LOST_RPM;
	ps_watch_custom(NULL);
	assert(mode[0] == 1 && !managed_slots);

	ticks = 0;
	failure = BAD_SPEED;
	assert(command("gpu custom90") < 0 && mode[3] == 1 && !managed_slots);
	failure = NORMAL;
	assert(command("cpu custom80") > 0);
	assert(command("cpu release") > 0 && mode[0] == 1 && !managed_slots);
	ticks = 0;
	assert(command("gpu custom15\n") > 0 && mode[3] == 3);
	assert(command("gpu custom80") > 0 && mode[3] == 3);
	ps_release_fans();
	assert(!custom_watch && !manual[0].level && !manual[3].level && !managed_slots && mode[3] == 1);
	assert(command("cpu max") > 0 && mode[0] == 2);
	assert(command("cpu custom42") > 0 && mode[0] == 3);
	failure = BAD_SPEED;
	assert(command("cpu custom73") < 0 && mode[0] == 1 && !managed_slots);
	failure = NORMAL;
	ps_release_fans();
	puts("Custom guard simulations passed");
}

static void test_independent_fans(void)
{
	failure = NORMAL;
	writes = speeds = ticks = 0;
	assert(command("cpu custom80") > 0);
	unsigned long cpu_end = manual[0].deadline;
	assert(command("gpu auto") > 0 && writes == 1 && speeds == 1);
	assert(command("gpu max") > 0 && mode[0] == 3 && mode[3] == 2);
	ps_watch_custom(NULL);
	assert(command("gpu auto") > 0 && writes == 3 && speeds == 1);
	failure = ZERO_AUTO;
	ps_watch_custom(NULL);
	assert(mode[0] == 3 && manual[0].level == 80 && manual[0].deadline == cpu_end);
	assert(command("cpu custom57") > 0 && mode[3] == 1);

	failure = NORMAL;
	jiffies += 5 * HZ;
	assert(command("gpu custom30") > 0 && mode[0] == 3 && mode[3] == 3);
	unsigned long gpu_end = manual[3].deadline;
	assert(command("cpu auto") > 0 && mode[3] == 3 && mode[0] == 1);
	failure = ZERO_AUTO;
	ps_watch_custom(NULL);
	assert(manual[3].level == 30 && manual[3].deadline == gpu_end);
	failure = NORMAL;
	assert(command("cpu max") > 0 && mode[3] == 3);
	ps_watch_custom(NULL);
	assert(command("cpu custom80") > 0 && mode[3] == 3);
	assert(command("gpu max") > 0 && mode[0] == 3 && !manual[3].level);
	assert(command("cpu auto") > 0 && mode[3] == 2);
	ps_release_fans();

	assert(command("cpu custom80") > 0);
	jiffies += 7 * HZ;
	assert(command("gpu custom90") > 0);
	jiffies = manual[0].deadline;
	ps_watch_custom(NULL);
	assert(mode[0] == 1 && mode[3] == 3 && managed_slots == 8);
	jiffies = manual[3].deadline;
	ps_watch_custom(NULL);
	assert(mode[3] == 1 && !managed_slots);

	assert(command("cpu custom80") > 0);
	assert(command("gpu custom90") > 0);
	failure = LOST_RPM;
	ps_watch_custom(NULL);
	assert(mode[0] == 1 && mode[3] == 3 && managed_slots == 8);
	failure = NORMAL;
	assert(command("cpu custom80") > 0);
	ps_release_fans();
	assert(!managed_slots && mode[0] == 1 && mode[3] == 1);
	puts("Independent fan simulations passed");
}

static void test_hold(void)
{
	assert(ps_hold_level(0, 500) == 15 && ps_hold_level(3, 5000) == 99);
	assert(ps_hold_level(0, 1392) == 30 && ps_hold_level(3, 3644) == 80);
	assert(command("cpu max") > 0 && command("cpu auto") > 0);
	assert(peer_at_auto == 3); /* Hold precedes the Auto command. */
	assert(mode[0] == 1 && manual[3].holding && manual[3].level == 41);
	ps_watch_custom(NULL);
	assert(!manual[3].recovered);
	jiffies = manual[3].deadline - 43 * HZ;
	ps_watch_custom(NULL);
	assert(manual[3].recovered == 1);
	failure = ZERO_AUTO;
	ps_watch_custom(NULL);
	assert(manual[3].holding && !manual[3].recovered);
	failure = NORMAL;
	ps_watch_custom(NULL);
	ps_watch_custom(NULL);
	assert(manual[3].holding);
	ps_watch_custom(NULL);
	assert(mode[3] == 1 && !managed_slots);

	assert(command("gpu custom30") > 0 && command("gpu auto") > 0);
	assert(peer_at_auto == 3);
	assert(manual[0].holding && manual[0].level == 44 && mode[3] == 1);
	failure = ZERO_AUTO;
	jiffies = manual[0].deadline;
	ps_watch_custom(NULL);
	assert(mode[0] == 1 && !managed_slots);
	assert(command("cpu max") > 0 && command("cpu auto") > 0 && !managed_slots);
	failure = NORMAL;
	assert(command("gpu max") > 0 && command("gpu auto") > 0);
	assert(command("cpu auto") > 0 && !managed_slots);
	assert(command("gpu max") > 0 && command("gpu auto") > 0);
	assert(command("cpu custom44") > 0 && !manual[0].holding && mode[0] == 3);
	ps_release_fans();
	assert(command("cpu max") > 0);
	failure = BAD_SPEED;
	assert(command("cpu auto") > 0 && !managed_slots);
	failure = NORMAL;
	assert(command("cpu max") > 0 && command("cpu auto") > 0);
	failure = HIGH_TEMP;
	ps_watch_custom(NULL);
	assert(!managed_slots && mode[3] == 1);
	failure = NORMAL;
	ps_release_fans();
	assert(command("cpu max") > 0);
	failure = FAILED_AUTO;
	assert(command("cpu auto") < 0 && manual[3].holding);
	failure = NORMAL;
	ps_watch_custom(NULL);
	assert(mode[3] == 1 && mode[0] == 2 && managed_slots == 1);
	ps_release_fans();
	assert(command("cpu max") > 0 && command("cpu auto") > 0);
	failure = STUCK_ZERO;
	ps_watch_custom(NULL);
	assert(!managed_slots && mode[3] == 1);
	failure = NORMAL;
	ps_release_fans();
	puts("Temporary hold simulations passed");
}

static void test_turbo_fans(void)
{
	failure = NORMAL;
	assert(command("both max") > 0 && mode[0] == 2 && mode[3] == 2);
	assert(command("both max") < 0);
	assert(command("both release") > 0 && !managed_slots && mode[0] == 1 && mode[3] == 1);
	assert(command("cpu custom30") > 0);
	assert(command("both max") < 0 && mode[0] == 3 && mode[3] == 1);
	assert(command("both release") < 0 && mode[0] == 3);
	ps_release_fans();
	failure = FAILED_GPU_MAX;
	assert(command("both max") < 0 && !managed_slots && mode[0] == 1 && mode[3] == 1);
	failure = NORMAL;
	assert(command("both max") > 0);
	ps_release_fans();
	assert(!managed_slots && mode[0] == 1 && mode[3] == 1);
	puts("Turbo fan simulations passed");
}

static void test_control(void)
{
	assert(command("cpu max") < 0);
	enable_fan_control = true;
	writes = ticks = 0;
	assert(command("cpu 0") < 0 && !writes);
	assert(command("cpu auto") > 0 && !writes);
	assert(command("cpu max") > 0 && mode[0] == 2 && mode[3] == 1);
	assert(command("cpu max") > 0 && writes == 1);
	assert(command("gpu max") > 0 && mode[3] == 2 && writes == 2);
	assert(command("cpu auto") > 0 && mode[0] == 1 && mode[3] == 2);
	ps_release_fans();
	assert(!managed_slots && mode[3] == 1 && writes == 4);
	failure = FAILED_MAX;
	assert(command("gpu max") < 0 && mode[3] == 1 && !managed_slots);
	failure = HIGH_TEMP;
	ticks = 0;
	assert(command("cpu max") < 0 && mode[0] == 1 && !managed_slots);
	failure = NORMAL;
	assert(command("gpu max") > 0);
	failure = FAILED_AUTO;
	assert(command("gpu release") < 0 && managed_slots == 8);
	failure = NORMAL;
	ps_release_fans();
	assert(!managed_slots && mode[3] == 1);
	failure = ZERO_AUTO;
	assert(command("cpu max") > 0 && mode[0] == 2 && mode[3] == 1);
	assert(command("gpu max") > 0 && mode[3] == 2);
	ps_release_fans();
	failure = STUCK_ZERO;
	assert(command("gpu max") < 0 && mode[3] == 1 && !managed_slots);
	puts("Fan control simulations passed");
}

static int run(const char *slot, int fault)
{
	failure = fault;
	writes = ticks = speeds = 0;
	return fan_test_store(NULL, NULL, slot, strlen(slot));
}

int main(void)
{
	char log[4096];
	assert(run("0", NORMAL) < 0 && !writes);
	enable_fan_test = true;
	assert(run("1", NORMAL) < 0 && !writes);
	mode[3] = 2;
	assert(run("0", NORMAL) < 0 && !writes);
	mode[3] = 1;
	assert(run("0", NORMAL) == 1 && writes == 2 && ticks == 7);
	assert(run("3", NORMAL) == 1 && writes == 2 && ticks == 7);
	assert(run("0", INTERRUPT) < 0 && writes == 2 && ticks == 1);
	assert(run("0", HIGH_TEMP) < 0 && writes == 2 && ticks == 1);
	assert(run("3", FAILED_MAX) < 0 && writes == 2 && !ticks);
	assert(run("3", FAILED_AUTO) < 0 && restore_slot == 3);
	assert(fan_test_show(NULL, NULL, log) > 0);
	puts(log);
	failure = NORMAL;
	assert(ps_restore() == 0 && restore_slot == -1);
	assert(mode[0] == 1 && mode[3] == 1);
	assert(run("cpu0", NORMAL) < 0 && !writes && !speeds);
	assert(run("gpu101", NORMAL) < 0 && !writes && !speeds);
	assert(run("cpu90", ZERO_AUTO) < 0 && !writes && !speeds);
	assert(run("cpu90", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(strstr(test_log, "final3_mean_rpm=2000"));
	assert(run("cpu90", CPU_TRACE) == 5 && mode[0] == 1);
	assert(strstr(test_log, "slot=0 firmware=90 final3_mean_rpm=3973 range=3963-3985"));
	assert(run("gpu90", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(run("gpu90", GPU_TRACE) == 5 && mode[3] == 1);
	assert(strstr(test_log, "slot=3 firmware=90 final3_mean_rpm=3988 range=3985-3993"));
	assert(run("cpu80", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(strstr(test_log, "slot=0 firmware=80"));
	assert(run("gpu80", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(strstr(test_log, "slot=3 firmware=80"));
	assert(run("cpu30", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(run("gpu30", LOST_RPM) < 0 && mode[3] == 1 && ticks == 1);
	assert(run("cpu15", NORMAL) == 5 && writes == 2 && speeds == 1 && ticks == 8);
	assert(run("gpu15", LOST_RPM) < 0 && mode[3] == 1 && ticks == 1);
	assert(run("gpu79", NORMAL) < 0 && !writes && !speeds);
	assert(run("cpu80", INTERRUPT) < 0 && mode[0] == 1 && ticks == 1);
	assert(run("cpu90", BAD_SPEED) < 0 && writes == 2 && !ticks);
	assert(run("gpu90", INTERRUPT) < 0 && writes == 2 && ticks == 1);
	assert(run("cpu90", HIGH_TEMP) < 0 && writes == 2 && ticks == 1);
	assert(run("gpu90", LOST_RPM) < 0 && writes == 2 && ticks == 1);
	assert(run("cpu90", FAILED_AUTO) < 0 && restore_slot == 0);
	failure = NORMAL;
	assert(ps_restore() == 0 && mode[0] == 1 && mode[3] == 1);
	puts("Fan diagnostic and calibration simulations passed");
	test_control();
	test_custom();
	test_independent_fans();
	test_hold();
	test_turbo_fans();
	test_boost();
}
