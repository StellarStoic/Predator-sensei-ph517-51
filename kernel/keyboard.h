// SPDX-License-Identifier: GPL-2.0-or-later
#include <linux/hex.h>
/* Static PH517-51 keyboard protocol from facer's gaming_kbbl handlers.
 * No general-purpose WMI method or caller-provided zone mask is exposed.
 */
static int ps_led_call(u32 method, void *data, size_t size)
{
	struct acpi_buffer input = { size, data };
	struct acpi_buffer result = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	int ret = 0;

	status = wmi_evaluate_method(PS_WMI_GUID, 0, method, &input, &result);
	obj = result.pointer;
	if (ACPI_FAILURE(status))
		ret = -EIO;
	else if (obj && obj->type == ACPI_TYPE_INTEGER && (obj->integer.value & 0xff))
		ret = -EIO;
	else if (obj && obj->type == ACPI_TYPE_BUFFER && obj->buffer.length &&
		 obj->buffer.pointer && obj->buffer.pointer[0])
		ret = -EIO;
	kfree(obj);
	return ret;
}

/* 12 RGB bytes from left to right, then one brightness byte, all hex. */
static ssize_t keyboard_rgb_store(struct device *dev, struct device_attribute *attr,
				  const char *buf, size_t count)
{
	u8 colors[13], apply[16] = { [9] = 1 };
	__le64 enable = cpu_to_le64(8ULL | (15ULL << 40));
	int i, ret;

	if ((count != 26 && !(count == 27 && buf[26] == '\n')) ||
	    hex2bin(colors, buf, sizeof(colors)) || colors[12] > 100)
		return -EINVAL;

	/* The module already queried method 5 at load. Only enable the
	 * four lighting zones when the user explicitly applies colors.
	 */
	mutex_lock(&ps_lock);
	ret = ps_led_call(2, &enable, sizeof(enable));
	for (i = 0; !ret && i < 4; i++) {
		u8 zone[4] = { 1U << i, colors[i * 3], colors[i * 3 + 1],
			       colors[i * 3 + 2] };

		ret = ps_led_call(6, zone, sizeof(zone));
	}
	apply[2] = colors[12];
	if (!ret)
		ret = ps_led_call(20, apply, sizeof(apply));
	mutex_unlock(&ps_lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_WO(keyboard_rgb);
