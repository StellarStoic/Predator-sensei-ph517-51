// SPDX-License-Identifier: GPL-2.0-or-later
/* PH517-51 V1.16. The EC owns P and the physical bank LEDs. */
#include <linux/wmi.h>
#include <linux/unaligned.h>

#define PS_EVENT_GUID "676AA15E-6A47-4D9F-A2CC-1E6D18D14026"

static bool enable_quick_keys;
module_param(enable_quick_keys, bool, 0400);
MODULE_PARM_DESC(enable_quick_keys, "Listen for PH517-51 macro key notifications");

static DEFINE_MUTEX(key_lock);
static unsigned int ps_key_sequence, key_bank, key_number;
static bool keys_registered, keys_ready;

static ssize_t quick_key_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	ssize_t len;

	mutex_lock(&key_lock);
	len = keys_ready ? sysfs_emit(buf, "%u %u %u\n", ps_key_sequence, key_bank, key_number)
			 : sysfs_emit(buf, "unavailable\n");
	mutex_unlock(&key_lock);
	return len;
}
static struct device_attribute dev_attr_quick_key = __ATTR(quick_key, 0400, quick_key_show, NULL);

static void ps_key_notify(struct wmi_device *dev, const struct wmi_buffer *data)
{
	const u8 *bytes;
	u16 detail;

	if (!data || data->length != 8)
		return;
	bytes = data->data;
	if (bytes[0] != 7 || (bytes[1] != 1 && bytes[1] != 2))
		return;
	detail = get_unaligned_le16(bytes + 2);
	mutex_lock(&key_lock);
	if (bytes[1] == 1) {
		key_bank = detail >= 1 && detail <= 3 ? detail : 0;
		key_number = 0;
	} else if (detail >= 1 && detail <= 5) {
		key_number = detail;
	} else {
		mutex_unlock(&key_lock);
		return;
	}
	ps_key_sequence++;
	mutex_unlock(&key_lock);
	sysfs_notify(&ps_pdev->dev.kobj, NULL, "quick_key");
}

static int ps_key_probe(struct wmi_device *dev, const void *context)
{
	mutex_lock(&key_lock);
	key_bank = key_number = 0;
	keys_ready = true;
	mutex_unlock(&key_lock);
	return 0;
}

static void ps_key_remove(struct wmi_device *dev)
{
	mutex_lock(&key_lock);
	keys_ready = false;
	mutex_unlock(&key_lock);
	sysfs_notify(&ps_pdev->dev.kobj, NULL, "quick_key");
}

static const struct wmi_device_id ps_key_ids[] = {
	{ PS_EVENT_GUID, NULL },
	{}
};

/* No MODULE_DEVICE_TABLE. Only bind during an explicitly enabled session. */
static struct wmi_driver ps_key_driver = {
	.driver = { .name = "predator-sensei-keys" },
	.id_table = ps_key_ids,
	.probe = ps_key_probe,
	.remove = ps_key_remove,
	.notify_new = ps_key_notify,
};

static void ps_keys_start(void)
{
	acpi_handle mapper, method;

	/* Linux 7.0 also delivers these events to acer_wmi's legacy handler.
	 * Don't bind if unbinding could switch off its shared event source.
	 * On this BIOS the event is BC on PCI0.WMID.
	 */
	if (ACPI_FAILURE(acpi_get_handle(NULL, "\\_SB.PCI0.WMID", &mapper)) ||
	    acpi_get_handle(mapper, "WEBC", &method) != AE_NOT_FOUND) {
		pr_warn("predator_sensei: shared WMI event control uncertain, skipping quick keys\n");
		return;
	}
	if (!wmi_driver_register(&ps_key_driver))
		keys_registered = true;
}
