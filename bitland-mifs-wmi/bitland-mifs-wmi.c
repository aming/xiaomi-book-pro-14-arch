// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Linux driver for Bitland notebooks.
 *
 * Copyright (C) 2026 2 Mingyou Chen <qby140326@gmail.com>
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/acpi.h>
#include <linux/array_size.h>
#include <linux/bits.h>
#include <linux/container_of.h>
#include <linux/delay.h>
#include <linux/dev_printk.h>
#include <linux/device.h>
#include <linux/device/devres.h>
#include <linux/dmi.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/init.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>
#include <linux/input/sparse-keymap.h>
#include <linux/kernel.h>
#include <linux/leds.h>
#include <linux/math.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/platform_profile.h>
#include <linux/pm.h>
#include <linux/power_supply.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/unaligned.h>
#include <linux/units.h>
#include <linux/wmi.h>
#include <acpi/battery.h>

#define DRV_NAME		"bitland-mifs-wmi"
#define BITLAND_MIFS_GUID	"B60BFB48-3E5B-49E4-A0E9-8CFFE1B3434B"
#define BITLAND_EVENT_GUID	"46C93E13-EE9B-4262-8488-563BCA757FEF"

enum bitland_mifs_operation {
	WMI_METHOD_GET	= 250,
	WMI_METHOD_SET	= 251,
};

enum bitland_mifs_function {
	WMI_FN_SYSTEM_PER_MODE		= 8,
	WMI_FN_GPU_MODE			= 9,
	WMI_FN_KBD_TYPE			= 10,
	WMI_FN_FN_LOCK			= 11,
	WMI_FN_TP_LOCK			= 12,
	WMI_FN_FAN_SPEEDS		= 13,
	WMI_FN_RGB_KB_MODE		= 16,
	WMI_FN_BATTERY			= 16,	/* 0x1000 on MIFS v2 */
	WMI_FN_RGB_KB_COLOR		= 17,
	WMI_FN_RGB_KB_BRIGHTNESS	= 18,
	WMI_FN_SYSTEM_AC_TYPE		= 19,
	WMI_FN_MAX_FAN_SWITCH		= 20,
	WMI_FN_MAX_FAN_SPEED		= 21,
	WMI_FN_CPU_THERMOMETER		= 22,
	WMI_FN_CPU_POWER		= 23,
};

enum bitland_mifs_battery_subcmd {
	WMI_BAT_CHARGE_LIMIT	= 0x02,
};

enum bitland_system_ac_mode {
	WMI_SYSTEM_AC_TYPEC		= 1,
	/* Unknown type, this is unused in the original driver */
	WMI_SYSTEM_AC_CIRCULARHOLE	= 2,
};

enum bitland_mifs_power_profile {
	WMI_PP_BALANCED		= 0,
	WMI_PP_PERFORMANCE	= 1,
	WMI_PP_QUIET		= 2,
	WMI_PP_FULL_SPEED	= 3,
};

/* TM2424 (Xiaomi Book Pro 14 2026) firmware uses sparse profile values */
enum bitland_mifs_tm2424_power_profile {
	WMI_TM2424_QUIET	= 0x02,
	WMI_TM2424_TURBO	= 0x03,
	WMI_TM2424_FULL_SPEED	= 0x04,
	WMI_TM2424_AUTO		= 0x09,
	WMI_TM2424_ECO		= 0x0a,
};

struct bitland_profile_entry {
	enum platform_profile_option profile;
	u8 wmi_val;
	bool no_set;
	bool battery;
};

enum bitland_mifs_event_id {
	WMI_EVENT_SWITCHVIDEOMODE	= 1,
	WMI_EVENT_RESERVED_2		= 2,
	WMI_EVENT_RESERVED_3		= 3,
	WMI_EVENT_AIRPLANE_MODE		= 4,
	WMI_EVENT_KBD_BRIGHTNESS	= 5,
	WMI_EVENT_TOUCHPAD_STATE	= 6,
	WMI_EVENT_FNLOCK_STATE		= 7,
	WMI_EVENT_KBD_MODE		= 8,
	WMI_EVENT_CAPSLOCK_STATE	= 9,
	WMI_EVENT_CALCULATOR_START	= 11,
	WMI_EVENT_BROWSER_START		= 12,
	WMI_EVENT_NUMLOCK_STATE		= 13,
	WMI_EVENT_SCROLLLOCK_STATE	= 14,
	WMI_EVENT_PERFORMANCE_PLAN	= 15,
	WMI_EVENT_FN_J			= 16,
	WMI_EVENT_FN_F			= 17,
	WMI_EVENT_FN_0			= 18,
	WMI_EVENT_FN_1			= 19,
	WMI_EVENT_FN_2			= 20,
	WMI_EVENT_FN_3			= 21,
	WMI_EVENT_PERFORMANCE_PLAN_ALT	= 22,
	WMI_EVENT_FN_5			= 24,
	WMI_EVENT_REFRESH_RATE		= 25,
	WMI_EVENT_CPU_FAN_SPEED		= 26,
	WMI_EVENT_CONFIG		= 27,
	WMI_EVENT_GPU_FAN_SPEED		= 32,
	WMI_EVENT_MIC_MUTE		= 33,
	WMI_EVENT_RESERVED_23		= 34,
	WMI_EVENT_OPEN_APP		= 35,
	WMI_EVENT_MI_BUTTON_DOWN	= 37,
	WMI_EVENT_MI_BUTTON_UP		= 38,
	WMI_EVENT_PERFORMANCE_CYCLE	= 40,
};

enum bitland_mifs_event_type {
	WMI_EVENT_TYPE_HOTKEY	= 1,
};

enum bitland_wmi_device_type {
	BITLAND_WMI_CONTROL	= 0,
	BITLAND_WMI_EVENT	= 1,
};

struct bitland_mifs_input {
	u8 reserved1;
	u8 operation;
	u8 reserved2;
	u8 function;
	u8 payload[28];
} __packed;

struct bitland_mifs_output {
	u8 reserved1;
	u8 operation;
	u8 reserved2;
	u8 function;
	u8 data[28];
} __packed;

struct bitland_mifs_event {
	u8 event_type;
	u8 event_id;
	u8 value_low;	/* For most events, this is the value */
	u8 value_high;	/* For fan speed events, combined with value_low */
	u8 reserved[4];
} __packed;

static BLOCKING_NOTIFIER_HEAD(bitland_notifier_list);

enum bitland_notifier_actions {
	BITLAND_NOTIFY_KBD_BRIGHTNESS,
	BITLAND_NOTIFY_PLATFORM_PROFILE,
	BITLAND_NOTIFY_PLATFORM_PROFILE_CYCLE,
	BITLAND_NOTIFY_HWMON,
};

struct bitland_fan_notify_data {
	int channel; /* 0 = CPU, 1 = GPU */
	u16 speed;
};

static const struct bitland_profile_entry bitland_default_profile_entries[] = {
	{ PLATFORM_PROFILE_LOW_POWER, WMI_PP_QUIET },
	{ PLATFORM_PROFILE_BALANCED, WMI_PP_BALANCED },
	{ PLATFORM_PROFILE_BALANCED_PERFORMANCE, WMI_PP_PERFORMANCE },
	{ PLATFORM_PROFILE_PERFORMANCE, WMI_PP_FULL_SPEED },
};

static const struct bitland_profile_entry bitland_tm2424_profile_entries[] = {
	{ PLATFORM_PROFILE_LOW_POWER, WMI_TM2424_QUIET },
	{ PLATFORM_PROFILE_LOW_POWER, WMI_TM2424_ECO, .no_set = true },
	{ PLATFORM_PROFILE_BALANCED, WMI_TM2424_AUTO },
	{ PLATFORM_PROFILE_PERFORMANCE, WMI_TM2424_FULL_SPEED },
	{ PLATFORM_PROFILE_PERFORMANCE, WMI_TM2424_TURBO, .battery = true },
};

struct bitland_mifs_wmi_data {
	struct wmi_device *wdev;
	struct mutex lock;		/* Protects WMI calls */
	struct mutex battery_lock;	/* Serializes charge threshold updates */
	struct mutex profile_lock;	/* Serializes platform profile changes */
	struct led_classdev kbd_led;
	struct acpi_battery_hook battery_hook;
	struct notifier_block notifier;
	struct input_dev *input_dev;
	struct device *hwmon_dev;
	struct device *pp_dev;
	const struct bitland_profile_entry *profile_entries;
	size_t num_profile_entries;
	enum platform_profile_option saved_profile;
	bool profile_saved;
	bool is_tm2424;
};

static int bitland_battery_check_response(const struct bitland_mifs_output *res);

static int bitland_mifs_wmi_call(struct bitland_mifs_wmi_data *data,
				 const struct bitland_mifs_input *input,
				 struct bitland_mifs_output *output)
{
	struct wmi_buffer in_buf = { .length = sizeof(*input), .data = (void *)input };
	struct wmi_buffer out_buf = { 0 };
	int ret;

	guard(mutex)(&data->lock);

	if (!output)
		return wmidev_invoke_procedure(data->wdev, 0, 1, &in_buf);

	ret = wmidev_invoke_method(data->wdev, 0, 1, &in_buf, &out_buf, sizeof(*output));
	if (ret)
		return ret;

	memcpy(output, out_buf.data, sizeof(*output));
	kfree(out_buf.data);

	return 0;
}

static int bitland_profile_get(struct bitland_mifs_wmi_data *data,
			       enum platform_profile_option *profile)
{
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
		.function = WMI_FN_SYSTEM_PER_MODE,
	};
	struct bitland_mifs_output result;
	size_t i;
	int ret;

	ret = bitland_mifs_wmi_call(data, &input, &result);
	if (ret)
		return ret;
	if (data->is_tm2424) {
		ret = bitland_battery_check_response(&result);
		if (ret)
			return ret;
	}

	for (i = 0; i < data->num_profile_entries; i++) {
		if (data->profile_entries[i].wmi_val == result.data[0]) {
			*profile = data->profile_entries[i].profile;
			return 0;
		}
	}

	return -EINVAL;
}

static int laptop_profile_get(struct device *dev,
			      enum platform_profile_option *profile)
{
	return bitland_profile_get(dev_get_drvdata(dev), profile);
}

static int bitland_check_performance_capability(struct bitland_mifs_wmi_data *data)
{
	struct bitland_mifs_input input = {
		.operation = WMI_METHOD_GET,
		.function = WMI_FN_SYSTEM_AC_TYPE,
	};
	struct bitland_mifs_output output;
	int ret;

	if (data->is_tm2424)
		return power_supply_is_system_supplied() > 0 ? 0 : -EOPNOTSUPP;

	/* Full-speed/performance mode requires DC power (not USB-C) */
	if (!power_supply_is_system_supplied())
		return -EOPNOTSUPP;

	ret = bitland_mifs_wmi_call(data, &input, &output);
	if (ret)
		return ret;

	if (output.data[0] != WMI_SYSTEM_AC_CIRCULARHOLE)
		return -EOPNOTSUPP;

	return 0;
}

static const struct bitland_profile_entry *
bitland_profile_set_entry(const struct bitland_mifs_wmi_data *data,
			  enum platform_profile_option profile, bool on_battery)
{
	const struct bitland_profile_entry *entry = NULL;
	size_t i;

	for (i = 0; i < data->num_profile_entries; i++) {
		const struct bitland_profile_entry *e = &data->profile_entries[i];

		if (e->profile != profile || e->no_set)
			continue;
		if (e->battery && on_battery)
			return e;
		if (!e->battery && !entry)
			entry = e;
	}

	return entry;
}

static int bitland_profile_set(struct bitland_mifs_wmi_data *data,
			       enum platform_profile_option profile,
			       bool on_battery)
{
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_SYSTEM_PER_MODE,
	};
	const struct bitland_profile_entry *entry;
	struct bitland_mifs_output result;
	int ret;

	entry = bitland_profile_set_entry(data, profile, on_battery);
	if (!entry)
		return -EOPNOTSUPP;

	if (!entry->battery &&
	    (profile == PLATFORM_PROFILE_PERFORMANCE ||
	     profile == PLATFORM_PROFILE_BALANCED_PERFORMANCE)) {
		ret = bitland_check_performance_capability(data);
		if (ret)
			return ret;
	}

	input.payload[0] = entry->wmi_val;
	ret = bitland_mifs_wmi_call(data, &input,
				    data->is_tm2424 ? &result : NULL);
	if (ret)
		return ret;
	if (data->is_tm2424)
		return bitland_battery_check_response(&result);
	return 0;
}

static int laptop_profile_set(struct device *dev,
			      enum platform_profile_option profile)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);

	guard(mutex)(&data->profile_lock);

	return bitland_profile_set(data, profile,
				   !power_supply_is_system_supplied());
}

static int bitland_profile_cycle(struct bitland_mifs_wmi_data *data)
{
	enum platform_profile_option cur_profile, next_profile;
	bool on_battery = !power_supply_is_system_supplied();
	int candidate, ret, step;
	size_t i;

	guard(mutex)(&data->profile_lock);

	ret = bitland_profile_get(data, &cur_profile);
	if (ret)
		return ret;

	for (step = 1; step < PLATFORM_PROFILE_LAST; step++) {
		candidate = (cur_profile + step) % PLATFORM_PROFILE_LAST;
		if (candidate == PLATFORM_PROFILE_MAX_POWER ||
		    candidate == PLATFORM_PROFILE_CUSTOM)
			continue;
		next_profile = candidate;

		for (i = 0; i < data->num_profile_entries; i++) {
			if (!data->profile_entries[i].no_set &&
			    data->profile_entries[i].profile == next_profile)
				break;
		}
		if (i == data->num_profile_entries)
			continue;

		ret = bitland_profile_set(data, next_profile, on_battery);
		if (ret)
			return ret;
		platform_profile_notify(data->pp_dev);
		return 0;
	}

	return -EOPNOTSUPP;
}

static int platform_profile_probe(void *drvdata, unsigned long *choices)
{
	struct bitland_mifs_wmi_data *data = drvdata;
	size_t i;

	for (i = 0; i < data->num_profile_entries; i++) {
		if (!data->profile_entries[i].no_set)
			set_bit(data->profile_entries[i].profile, choices);
	}

	return 0;
}

static int bitland_mifs_wmi_suspend(struct device *dev)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	enum platform_profile_option profile;
	int ret;

	/* Skip event device */
	if (!data->pp_dev)
		return 0;

	ret = laptop_profile_get(data->pp_dev, &profile);
	data->profile_saved = !ret;
	if (ret) {
		dev_warn(dev, "Failed to save platform profile: %d\n", ret);
		return 0;
	}

	data->saved_profile = profile;

	return 0;
}

static int bitland_mifs_wmi_resume(struct device *dev)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	int ret;

	/* Skip event device, or nothing was saved on suspend */
	if (!data->pp_dev || !data->profile_saved)
		return 0;

	dev_dbg(dev, "Resuming, restoring profile %d\n", data->saved_profile);
	ret = laptop_profile_set(dev, data->saved_profile);
	if (ret == -EOPNOTSUPP &&
	    data->saved_profile != PLATFORM_PROFILE_BALANCED) {
		dev_dbg(dev, "Cannot restore profile %d, falling back to balanced\n",
			data->saved_profile);
		ret = laptop_profile_set(dev, PLATFORM_PROFILE_BALANCED);
		if (!ret) {
			data->saved_profile = PLATFORM_PROFILE_BALANCED;
			platform_profile_notify(data->pp_dev);
		}
	}
	if (ret)
		dev_warn(dev, "Failed to restore platform profile: %d\n", ret);

	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(bitland_mifs_wmi_pm_ops,
				bitland_mifs_wmi_suspend,
				bitland_mifs_wmi_resume);

static const struct platform_profile_ops laptop_profile_ops = {
	.probe = platform_profile_probe,
	.profile_get = laptop_profile_get,
	.profile_set = laptop_profile_set,
};

static const char *const fan_labels[] = {
	"CPU", /* 0 */
	"GPU", /* 1 */
	"SYS", /* 2 */
};

static int laptop_hwmon_read(struct device *dev, enum hwmon_sensor_types type,
			     u32 attr, int channel, long *val)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
	};
	struct bitland_mifs_output res;
	int ret;

	switch (type) {
	case hwmon_temp:
		input.function = WMI_FN_CPU_THERMOMETER;
		ret = bitland_mifs_wmi_call(data, &input, &res);
		if (!ret)
			*val = res.data[0] * MILLIDEGREE_PER_DEGREE;
		return ret;
	case hwmon_fan:
		input.function = WMI_FN_FAN_SPEEDS;
		ret = bitland_mifs_wmi_call(data, &input, &res);
		if (ret)
			return ret;

		switch (channel) {
		case 0: /* CPU */
			*val = get_unaligned_le16(&res.data[0]);
			return 0;
		case 1: /* GPU */
			*val = get_unaligned_le16(&res.data[2]);
			return 0;
		case 2: /* SYS */
			*val = get_unaligned_le16(&res.data[6]);
			return 0;
		default:
			return -EINVAL;
		}
	default:
		return -EINVAL;
	}
}

static int laptop_hwmon_read_string(struct device *dev,
				    enum hwmon_sensor_types type, u32 attr,
				    int channel, const char **str)
{
	if (type == hwmon_fan && attr == hwmon_fan_label) {
		if (channel >= 0 && channel < ARRAY_SIZE(fan_labels)) {
			*str = fan_labels[channel];
			return 0;
		}
	}
	return -EINVAL;
}

static const struct hwmon_channel_info *laptop_hwmon_info[] = {
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT),
	HWMON_CHANNEL_INFO(fan, HWMON_F_INPUT | HWMON_F_LABEL,
				HWMON_F_INPUT | HWMON_F_LABEL,
				HWMON_F_INPUT | HWMON_F_LABEL),
	NULL
};

static const struct hwmon_ops laptop_hwmon_ops = {
	.visible = 0444,
	.read = laptop_hwmon_read,
	.read_string = laptop_hwmon_read_string,
};

static const struct hwmon_chip_info laptop_chip_info = {
	.ops = &laptop_hwmon_ops,
	.info = laptop_hwmon_info,
};

static int laptop_kbd_led_set(struct led_classdev *led_cdev,
			      enum led_brightness value)
{
	struct bitland_mifs_wmi_data *data =
		container_of(led_cdev, struct bitland_mifs_wmi_data, kbd_led);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_RGB_KB_BRIGHTNESS,
	};

	input.payload[0] = (u8)value;

	return bitland_mifs_wmi_call(data, &input, NULL);
}

static enum led_brightness laptop_kbd_led_get(struct led_classdev *led_cdev)
{
	struct bitland_mifs_wmi_data *data =
		container_of(led_cdev, struct bitland_mifs_wmi_data, kbd_led);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
		.function = WMI_FN_RGB_KB_BRIGHTNESS,
	};
	struct bitland_mifs_output res;
	int ret;

	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;

	return res.data[0];
}

static const char *const gpu_mode_strings[] = {
	"hybrid",
	"discrete",
	"uma",
};

/* GPU Mode: 0:Hybrid, 1:Discrete, 2:UMA */
static ssize_t gpu_mode_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
		.function = WMI_FN_GPU_MODE,
	};
	struct bitland_mifs_output res;
	u8 mode_val;
	int ret;

	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;

	mode_val = res.data[0];
	if (mode_val >= ARRAY_SIZE(gpu_mode_strings))
		return -EPROTO;

	return sysfs_emit(buf, "%s\n", gpu_mode_strings[mode_val]);
}

static ssize_t gpu_mode_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_GPU_MODE,
	};
	int val;
	int ret;

	val = sysfs_match_string(gpu_mode_strings, buf);
	if (val < 0)
		return -EINVAL;

	input.payload[0] = (u8)val;

	ret = bitland_mifs_wmi_call(data, &input, NULL);
	if (ret)
		return ret;

	return count;
}

static const char *const kb_mode_strings[] = {
	"off",		/* 0 */
	"cyclic",	/* 1 */
	"fixed",	/* 2 */
	"custom",	/* 3 */
};

static ssize_t kb_mode_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
		.function = WMI_FN_RGB_KB_MODE,
	};
	struct bitland_mifs_output res;
	u8 mode_val;
	int ret;

	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;

	mode_val = res.data[0];
	if (mode_val >= ARRAY_SIZE(kb_mode_strings))
		return -EPROTO;

	return sysfs_emit(buf, "%s\n", kb_mode_strings[mode_val]);
}

static ssize_t kb_mode_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_RGB_KB_MODE,
	};
	// the wmi value (0, 1, 2 or 3)
	int val;
	int ret;

	val = sysfs_match_string(kb_mode_strings, buf);
	if (val < 0)
		return -EINVAL;

	input.payload[0] = (u8)val;

	ret = bitland_mifs_wmi_call(data, &input, NULL);
	if (ret)
		return ret;

	return count;
}

/* Fan Boost: 0:Normal, 1:Max Speed */
static ssize_t fan_boost_store(struct device *dev,
			       struct device_attribute *attr, const char *buf,
			       size_t count)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(dev);
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_MAX_FAN_SWITCH,
	};
	bool val;
	int ret;

	if (kstrtobool(buf, &val))
		return -EINVAL;

	input.payload[0] = 0;	/* CPU/GPU Fan */
	input.payload[1] = val;

	ret = bitland_mifs_wmi_call(data, &input, NULL);
	if (ret)
		return ret;

	return count;
}

static const DEVICE_ATTR_RW(gpu_mode);
static const DEVICE_ATTR_RW(kb_mode);
static const DEVICE_ATTR_WO(fan_boost);

static const struct attribute *const laptop_attrs[] = {
	&dev_attr_gpu_mode.attr,
	&dev_attr_kb_mode.attr,
	&dev_attr_fan_boost.attr,
	NULL,
};
ATTRIBUTE_GROUPS(laptop);

static int bitland_battery_check_response(const struct bitland_mifs_output *res)
{
	u16 return_code = get_unaligned_le16(&res->reserved1);

	switch (return_code) {
	case 0x8000:
		return 0;
	case 0xe000:
		return -EOPNOTSUPP;
	default:
		return -EIO;
	}
}

struct bitland_charge_limit_entry {
	u8 wmi_val;
	u8 percent;
};

static const struct bitland_charge_limit_entry bitland_charge_limit_map[] = {
	{ 0x00, 100 },
	{ 0x04, 90 },
	{ 0x01, 80 },
	{ 0x05, 70 },
	{ 0x06, 60 },
	{ 0x07, 50 },
	{ 0x08, 40 },
};

static int bitland_charge_limit_get(struct bitland_mifs_wmi_data *data, int *pct)
{
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_GET,
		.reserved2 = 0,
		.function = WMI_FN_BATTERY,
	};
	struct bitland_mifs_output res;
	u32 code;
	size_t i;
	int ret;

	guard(mutex)(&data->battery_lock);

	put_unaligned_le16(WMI_BAT_CHARGE_LIMIT, &input.payload[0]);
	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;

	ret = bitland_battery_check_response(&res);
	if (ret)
		return ret;

	code = get_unaligned_le32(&res.data[2]);
	for (i = 0; i < ARRAY_SIZE(bitland_charge_limit_map); i++) {
		if (bitland_charge_limit_map[i].wmi_val == code) {
			*pct = bitland_charge_limit_map[i].percent;
			return 0;
		}
	}

	return -EPROTO;
}

static int bitland_charge_limit_set(struct bitland_mifs_wmi_data *data, int pct)
{
	struct bitland_mifs_input input = {
		.reserved1 = 0,
		.operation = WMI_METHOD_SET,
		.reserved2 = 0,
		.function = WMI_FN_BATTERY,
	};
	struct bitland_mifs_output res;
	int rounded, code = -EINVAL;
	size_t i;
	int ret;

	if (pct < 0 || pct > 100)
		return -EINVAL;

	/* Round 0..100 to the nearest supported threshold (40%..100% in 10% steps) */
	rounded = clamp(DIV_ROUND_CLOSEST(pct, 10) * 10, 40, 100);
	for (i = 0; i < ARRAY_SIZE(bitland_charge_limit_map); i++) {
		if (bitland_charge_limit_map[i].percent == rounded) {
			code = bitland_charge_limit_map[i].wmi_val;
			break;
		}
	}
	if (code < 0)
		return -EINVAL;

	guard(mutex)(&data->battery_lock);

	put_unaligned_le16(WMI_BAT_CHARGE_LIMIT, &input.payload[0]);

	/* Reset to 100% (0x00) first so Q_EC.LONL latches when switching thresholds */
	put_unaligned_le32(0, &input.payload[2]);
	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;
	ret = bitland_battery_check_response(&res);
	if (ret)
		return ret;
	if (code == 0)
		return 0;

	msleep(80);
	put_unaligned_le32(code, &input.payload[2]);
	ret = bitland_mifs_wmi_call(data, &input, &res);
	if (ret)
		return ret;

	return bitland_battery_check_response(&res);
}

static int bitland_psy_ext_get_prop(struct power_supply *psy,
				    const struct power_supply_ext *ext,
				    void *drv_data,
				    enum power_supply_property psp,
				    union power_supply_propval *val)
{
	struct bitland_mifs_wmi_data *data = drv_data;

	if (psp != POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD)
		return -EINVAL;

	return bitland_charge_limit_get(data, &val->intval);
}

static int bitland_psy_ext_set_prop(struct power_supply *psy,
				    const struct power_supply_ext *ext,
				    void *drv_data,
				    enum power_supply_property psp,
				    const union power_supply_propval *val)
{
	struct bitland_mifs_wmi_data *data = drv_data;

	if (psp != POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD)
		return -EINVAL;

	return bitland_charge_limit_set(data, val->intval);
}

static int bitland_psy_prop_is_writeable(struct power_supply *psy,
					 const struct power_supply_ext *ext,
					 void *drv_data,
					 enum power_supply_property psp)
{
	return psp == POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD;
}

static const enum power_supply_property bitland_psy_ext_props[] = {
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
};

static const struct power_supply_ext bitland_battery_ext = {
	.name			= DRV_NAME,
	.properties		= bitland_psy_ext_props,
	.num_properties		= ARRAY_SIZE(bitland_psy_ext_props),
	.get_property		= bitland_psy_ext_get_prop,
	.set_property		= bitland_psy_ext_set_prop,
	.property_is_writeable	= bitland_psy_prop_is_writeable,
};

static int bitland_battery_add(struct power_supply *battery,
			       struct acpi_battery_hook *hook)
{
	struct bitland_mifs_wmi_data *data =
		container_of(hook, struct bitland_mifs_wmi_data, battery_hook);

	return power_supply_register_extension(battery, &bitland_battery_ext,
					       &data->wdev->dev, data);
}

static int bitland_battery_remove(struct power_supply *battery,
				  struct acpi_battery_hook *hook)
{
	power_supply_unregister_extension(battery, &bitland_battery_ext);
	return 0;
}

static const struct key_entry bitland_mifs_wmi_keymap[] = {
	{ KE_KEY, WMI_EVENT_SWITCHVIDEOMODE, { KEY_SWITCHVIDEOMODE } },
	{ KE_KEY, WMI_EVENT_KBD_BRIGHTNESS, { KEY_KBDILLUMTOGGLE } },
	{ KE_KEY, WMI_EVENT_CONFIG, { KEY_CONFIG } },
	{ KE_KEY, WMI_EVENT_MIC_MUTE, { KEY_MICMUTE } },
	{ KE_KEY, WMI_EVENT_OPEN_APP, { KEY_PROG1 } },
	{ KE_KEY, WMI_EVENT_CALCULATOR_START, { KEY_CALC } },
	{ KE_KEY, WMI_EVENT_BROWSER_START, { KEY_WWW } },
	{ KE_KEY, WMI_EVENT_MI_BUTTON_DOWN, { KEY_VENDOR } },
	{ KE_IGNORE, WMI_EVENT_MI_BUTTON_UP, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_J, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_F, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_0, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_1, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_2, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_3, { KEY_RESERVED } },
	{ KE_IGNORE, WMI_EVENT_FN_5, { KEY_RESERVED } },
	{ KE_END, 0 }
};

static void bitland_notifier_unregister(void *data)
{
	struct notifier_block *nb = data;

	blocking_notifier_chain_unregister(&bitland_notifier_list, nb);
}

static int bitland_notifier_callback(struct notifier_block *nb,
				     unsigned long action, void *data)
{
	struct bitland_mifs_wmi_data *data_ctx =
		container_of(nb, struct bitland_mifs_wmi_data, notifier);
	struct bitland_fan_notify_data *fan_info;
	u8 *brightness;

	switch (action) {
	case BITLAND_NOTIFY_KBD_BRIGHTNESS:
		brightness = data;
		led_classdev_notify_brightness_hw_changed(&data_ctx->kbd_led,
							  *brightness);
		break;
	case BITLAND_NOTIFY_PLATFORM_PROFILE:
		platform_profile_notify(data_ctx->pp_dev);
		break;
	case BITLAND_NOTIFY_PLATFORM_PROFILE_CYCLE: {
		int ret;

		if (!data_ctx->pp_dev)
			break;
		ret = bitland_profile_cycle(data_ctx);
		if (ret)
			dev_warn(&data_ctx->wdev->dev,
				 "Failed to cycle platform profile: %d\n", ret);
		break;
	}
	case BITLAND_NOTIFY_HWMON:
		fan_info = data;

		hwmon_notify_event(data_ctx->hwmon_dev, hwmon_fan,
				   hwmon_fan_input, fan_info->channel);
		break;
	}

	return NOTIFY_OK;
}

static int bitland_mifs_wmi_probe(struct wmi_device *wdev, const void *context)
{
	struct bitland_mifs_wmi_data *drv_data;
	enum bitland_wmi_device_type dev_type =
		(enum bitland_wmi_device_type)(unsigned long)context;
	struct led_init_data init_data = {
		.devicename = DRV_NAME,
		.default_label = ":" LED_FUNCTION_KBD_BACKLIGHT,
		.devname_mandatory = true,
	};
	int ret;

	drv_data = devm_kzalloc(&wdev->dev, sizeof(*drv_data), GFP_KERNEL);
	if (!drv_data)
		return -ENOMEM;

	drv_data->wdev = wdev;

	ret = devm_mutex_init(&wdev->dev, &drv_data->lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(&wdev->dev, &drv_data->battery_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(&wdev->dev, &drv_data->profile_lock);
	if (ret)
		return ret;

	drv_data->is_tm2424 = dmi_match(DMI_BOARD_NAME, "TM2424");
	if (drv_data->is_tm2424) {
		drv_data->profile_entries = bitland_tm2424_profile_entries;
		drv_data->num_profile_entries =
			ARRAY_SIZE(bitland_tm2424_profile_entries);
	} else {
		drv_data->profile_entries = bitland_default_profile_entries;
		drv_data->num_profile_entries =
			ARRAY_SIZE(bitland_default_profile_entries);
	}

	dev_set_drvdata(&wdev->dev, drv_data);

	if (dev_type == BITLAND_WMI_EVENT) {
		/* Register input device for hotkeys */
		drv_data->input_dev = devm_input_allocate_device(&wdev->dev);
		if (!drv_data->input_dev)
			return -ENOMEM;

		drv_data->input_dev->name = "Bitland MIFS WMI hotkeys";
		drv_data->input_dev->phys = "wmi/input0";
		drv_data->input_dev->id.bustype = BUS_HOST;
		drv_data->input_dev->dev.parent = &wdev->dev;

		ret = sparse_keymap_setup(drv_data->input_dev,
					  bitland_mifs_wmi_keymap, NULL);
		if (ret)
			return ret;

		return input_register_device(drv_data->input_dev);
	}

	/* Register platform profile */
	drv_data->pp_dev = devm_platform_profile_register(&wdev->dev, DRV_NAME, drv_data,
							  &laptop_profile_ops);
	if (IS_ERR(drv_data->pp_dev))
		return PTR_ERR(drv_data->pp_dev);

	/* Register hwmon */
	drv_data->hwmon_dev = devm_hwmon_device_register_with_info(&wdev->dev,
								   "bitland_mifs",
								   drv_data,
								   &laptop_chip_info,
								   NULL);
	if (IS_ERR(drv_data->hwmon_dev))
		return PTR_ERR(drv_data->hwmon_dev);

	/* Register keyboard LED */
	drv_data->kbd_led.max_brightness = 3;
	drv_data->kbd_led.brightness_set_blocking = laptop_kbd_led_set;
	drv_data->kbd_led.brightness_get = laptop_kbd_led_get;
	drv_data->kbd_led.brightness = laptop_kbd_led_get(&drv_data->kbd_led);
	drv_data->kbd_led.flags = LED_CORE_SUSPENDRESUME |
				  LED_BRIGHT_HW_CHANGED |
				  LED_REJECT_NAME_CONFLICT;
	ret = devm_led_classdev_register_ext(&wdev->dev, &drv_data->kbd_led, &init_data);
	if (ret)
		return ret;

	if (drv_data->is_tm2424) {
		drv_data->battery_hook.name = "Bitland MIFS Battery Hook";
		drv_data->battery_hook.add_battery = bitland_battery_add;
		drv_data->battery_hook.remove_battery = bitland_battery_remove;
		ret = devm_acpi_battery_hook_register(&wdev->dev,
						      &drv_data->battery_hook);
		if (ret)
			return ret;
	}

	drv_data->notifier.notifier_call = bitland_notifier_callback;
	ret = blocking_notifier_chain_register(&bitland_notifier_list, &drv_data->notifier);
	if (ret)
		return ret;

	return devm_add_action_or_reset(&wdev->dev,
				       bitland_notifier_unregister,
				       &drv_data->notifier);
}

static void bitland_mifs_wmi_notify(struct wmi_device *wdev,
				    const struct wmi_buffer *buffer)
{
	struct bitland_mifs_wmi_data *data = dev_get_drvdata(&wdev->dev);
	const struct bitland_mifs_event *event = buffer->data;
	struct bitland_fan_notify_data fan_data;

	/* Validate event type */
	if (event->event_type != WMI_EVENT_TYPE_HOTKEY)
		return;

	dev_dbg(&wdev->dev,
		"WMI event: id=0x%02x value_low=0x%02x value_high=0x%02x\n",
		event->event_id, event->value_low, event->value_high);

	switch (event->event_id) {
	case WMI_EVENT_PERFORMANCE_PLAN:
	case WMI_EVENT_PERFORMANCE_PLAN_ALT:
		blocking_notifier_call_chain(&bitland_notifier_list,
					     BITLAND_NOTIFY_PLATFORM_PROFILE,
					     NULL);
		break;

	case WMI_EVENT_PERFORMANCE_CYCLE:
		blocking_notifier_call_chain(&bitland_notifier_list,
					     BITLAND_NOTIFY_PLATFORM_PROFILE_CYCLE,
					     NULL);
		break;

	case WMI_EVENT_SWITCHVIDEOMODE:
	case WMI_EVENT_KBD_BRIGHTNESS:
	case WMI_EVENT_CONFIG:
	case WMI_EVENT_MIC_MUTE:
	case WMI_EVENT_OPEN_APP:
	case WMI_EVENT_CALCULATOR_START:
	case WMI_EVENT_BROWSER_START:
	case WMI_EVENT_MI_BUTTON_DOWN: {
		guard(mutex)(&data->lock);
		if (!sparse_keymap_report_event(data->input_dev,
						event->event_id, 1, true))
			dev_warn(&wdev->dev, "Unknown key pressed: 0x%02x\n",
				 event->event_id);
		break;
	}

	case WMI_EVENT_MI_BUTTON_UP:
		/* Release event for the Mi button, reported as a click on press */
		break;

	/*
	 * The device has 3 fans (CPU, GPU, SYS),
	 * but there are only the CPU and GPU fan has events
	 */
	case WMI_EVENT_CPU_FAN_SPEED:
	case WMI_EVENT_GPU_FAN_SPEED:
		if (event->event_id == WMI_EVENT_CPU_FAN_SPEED)
			fan_data.channel = 0;
		else
			fan_data.channel = 1;

		/* Fan speed is 16-bit value (value_low is LSB, value_high is MSB) */
		fan_data.speed = (event->value_high << 8) | event->value_low;
		blocking_notifier_call_chain(&bitland_notifier_list,
					     BITLAND_NOTIFY_HWMON,
					     &fan_data);
		break;

	case WMI_EVENT_AIRPLANE_MODE:
	case WMI_EVENT_TOUCHPAD_STATE:
	case WMI_EVENT_FNLOCK_STATE:
	case WMI_EVENT_KBD_MODE:
	case WMI_EVENT_CAPSLOCK_STATE:
	case WMI_EVENT_NUMLOCK_STATE:
	case WMI_EVENT_SCROLLLOCK_STATE:
	case WMI_EVENT_REFRESH_RATE:
		/* These events are informational or handled by firmware */
		dev_dbg(&wdev->dev, "State change event: id=%d value=%d\n",
			event->event_id, event->value_low);
		break;

	default:
		dev_dbg(&wdev->dev, "Unknown event: id=0x%02x value=0x%02x\n",
			event->event_id, event->value_low);
		break;
	}
}

static const struct wmi_device_id bitland_mifs_wmi_id_table[] = {
	{ BITLAND_MIFS_GUID, (void *)BITLAND_WMI_CONTROL },
	{ BITLAND_EVENT_GUID, (void *)BITLAND_WMI_EVENT },
	{}
};
MODULE_DEVICE_TABLE(wmi, bitland_mifs_wmi_id_table);

static struct wmi_driver bitland_mifs_wmi_driver = {
	.no_singleton = true,
	.driver = {
		.name = DRV_NAME,
		.dev_groups = laptop_groups,
		.pm = pm_sleep_ptr(&bitland_mifs_wmi_pm_ops),
	},
	.id_table = bitland_mifs_wmi_id_table,
	.min_event_size = sizeof(struct bitland_mifs_event),
	.probe = bitland_mifs_wmi_probe,
	.notify_new = bitland_mifs_wmi_notify,
};

module_wmi_driver(bitland_mifs_wmi_driver);

MODULE_AUTHOR("Mingyou Chen <qby140326@gmail.com>");
MODULE_DESCRIPTION("Bitland MIFS (MiInterface) WMI driver");
MODULE_LICENSE("GPL");
