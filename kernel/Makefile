# SPDX-License-Identifier: GPL-2.0-or-later
#
# Predator Sensei - kernel module build
#
#   make            build predator_sensei.ko for the running kernel
#   make clean      remove build artifacts
#   make load       sign with the machine MOK key and insmod (needs sudo)
#   make unload     rmmod (needs sudo)

obj-m += predator_sensei.o

KERNELDIR ?= /lib/modules/$(shell uname -r)/build
PWD       := $(shell pwd)

# Secure Boot: sign with the MOK key Ubuntu/Mint created when a driver was installed
MOK_KEY   ?= /var/lib/shim-signed/mok/MOK.priv
MOK_CERT  ?= /var/lib/shim-signed/mok/MOK.der

all: module

module:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) clean

sign: module
	sudo kmodsign sha512 $(MOK_KEY) $(MOK_CERT) predator_sensei.ko

load: sign
	sudo insmod predator_sensei.ko

unload:
	sudo rmmod predator_sensei

.PHONY: all module clean sign load unload

.PHONY: check-fans
check-fans: load
	@set -e; trap 'sudo rmmod predator_sensei' EXIT; ../tools/sensei check-fans

# Explicit diagnostic only. The regular load target remains read-only.
TRIALS := test-slot0 test-slot3 calibrate-cpu calibrate-gpu calibrate-cpu80 calibrate-gpu80 calibrate-cpu30 calibrate-gpu30 calibrate-cpu15 calibrate-gpu15
ifneq ($(word 2,$(filter $(TRIALS),$(MAKECMDGOALS))),)
$(error Run one fan trial at a time and verify Auto recovery before continuing)
endif
.PHONY: $(TRIALS)
test-slot0: private trial := 0
test-slot3: private trial := 3
calibrate-cpu: private trial := cpu90
calibrate-gpu: private trial := gpu90
calibrate-cpu80: private trial := cpu80
calibrate-gpu80: private trial := gpu80
calibrate-cpu30: private trial := cpu30
calibrate-gpu30: private trial := gpu30
calibrate-cpu15: private trial := cpu15
calibrate-gpu15: private trial := gpu15
$(TRIALS): sign
	@set -e; \
	sudo insmod predator_sensei.ko enable_fan_test=1; \
	trap 'sudo rmmod predator_sensei' EXIT; \
	node=/sys/devices/platform/predator-sensei/fan_test; \
	result=0; \
	printf '%s\n' '$(trial)' | sudo tee "$$node" >/dev/null || result=1; \
	sudo cat "$$node"; \
	if [ "$$result" -eq 0 ]; then \
		../tools/sensei check-fans --recovery || result=1; \
	fi; \
	../tools/sensei; \
	exit "$$result"

# Delegate only the temporary controls to the launching desktop user.
.PHONY: dashboard
dashboard: private SUBMAKE := $(MAKE)
dashboard:
	@set -e; \
	test "$$(id -u)" != 0 || { echo "Run dashboard as your desktop user."; exit 1; }; \
	exec 9<../tools/dashboard.py; \
	flock -n -E 42 9 || { code=$$?; test "$$code" = 42 || exit "$$code"; echo "A Predator Sensei dashboard is already running."; exit 0; }; \
	nodes=/sys/devices/platform/predator-sensei; \
	if [ -d /sys/module/predator_sensei ]; then \
		if [ ! -w "$$nodes/coolboost" ] || [ ! -r "$$nodes/quick_key" ] || [ ! -w "$$nodes/fan_mode" ] || [ ! -w "$$nodes/keyboard_rgb" ]; then \
			echo "Loaded module lacks current fan controls or permissions. Close any active session first."; \
			echo "If unused, run make -C kernel unload from the project root and retry."; \
			exit 1; \
		fi; \
		echo "Reusing loaded module. It will remain loaded after closing."; \
		exec ../tools/sensei gui; \
	fi; \
	$(SUBMAKE) sign; \
	sudo insmod predator_sensei.ko enable_fan_control=1 enable_quick_keys=1; \
	trap 'sudo rmmod predator_sensei || { echo "Unload failed. Run make -C kernel unload from the project root."; exit 1; }' EXIT; \
	sudo chown "$$(id -u)" "$$nodes/fan_mode" "$$nodes/keyboard_rgb" "$$nodes/quick_key" "$$nodes/coolboost"; \
	../tools/sensei gui

# Temporarily replace the installed service with a development build.
.PHONY: probe-boost try-boost
probe-boost try-boost: sign
	@set -e; \
	restore=0; loaded=0; \
	if systemctl is-active --quiet predator-sensei.service; then \
		grep -q "slot0=1 .*slot3=1 " /sys/devices/platform/predator-sensei/fan_slots || { echo "Return both fans to Auto first."; exit 1; }; \
		sudo systemctl stop predator-sensei.service; restore=1; \
	fi; \
	trap 'if [ "$$loaded" = 1 ]; then sudo rmmod predator_sensei; fi; if [ "$$restore" = 1 ]; then sudo systemctl start predator-sensei.service; fi' EXIT; \
	if [ "$@" = try-boost ]; then \
		sudo insmod predator_sensei.ko enable_fan_control=1 enable_quick_keys=1; loaded=1; \
		nodes=/sys/devices/platform/predator-sensei; \
		sudo chown "$$(id -u)" "$$nodes/fan_mode" "$$nodes/keyboard_rgb" "$$nodes/quick_key" "$$nodes/coolboost"; \
	else \
		sudo insmod predator_sensei.ko; loaded=1; \
	fi; \
	cat /sys/devices/platform/predator-sensei/boost_probe; \
	../tools/sensei status; \
	if [ "$@" = try-boost ]; then \
		../tools/sensei gui; \
		../tools/sensei status; \
	fi
