// SPDX-License-Identifier: GPL-2.0-only
#include <linux/compiler.h>
#include <linux/cred.h>
#include <linux/errno.h>
#include <linux/gfp.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/umh.h>

#define DIRTYWRAP_PATH_CAPACITY 256

struct dirtywrap_selinux_state {
	bool enforcing;
};

typedef unsigned long (*dirtywrap_kallsyms_lookup_name_fn)(const char *name);
typedef struct subprocess_info *(*dirtywrap_umh_setup_fn)(
		const char *path, char **argv, char **envp, gfp_t gfp_mask,
		int (*init)(struct subprocess_info *info, struct cred *new),
		void (*cleanup)(struct subprocess_info *info), void *data);
typedef int (*dirtywrap_umh_exec_fn)(struct subprocess_info *info, int wait);

static char dirtywrap_forwarder_path[DIRTYWRAP_PATH_CAPACITY] =
	"DIRTYWRAP_PLACEHOLDER_FORWARDER_PATH";
static char dirtywrap_root_script_path[DIRTYWRAP_PATH_CAPACITY] =
	"DIRTYWRAP_PLACEHOLDER_ROOT_SCRIPT_PATH";
static char dirtywrap_gate_dir_path[DIRTYWRAP_PATH_CAPACITY] =
	"DIRTYWRAP_PLACEHOLDER_GATE_DIR_PATH";

static int __init __nocfi dirtywrap_init(void)
{
#ifndef CONFIG_SECURITY_SELINUX_DEVELOP
	return -EOPNOTSUPP;
#else
	struct kprobe kp = {
		.symbol_name = "kallsyms_lookup_name",
	};
	dirtywrap_kallsyms_lookup_name_fn lookup_name;
	dirtywrap_umh_setup_fn umh_setup;
	dirtywrap_umh_exec_fn umh_exec;
	struct dirtywrap_selinux_state *selinux;
	struct subprocess_info *info;
	char *argv[] = {
		"/system/bin/sh",
		dirtywrap_forwarder_path,
		dirtywrap_root_script_path,
		dirtywrap_gate_dir_path,
		NULL,
	};
	char *envp[] = {
		"PATH=/system/bin",
		NULL,
	};
	void *selinux_addr;
	void *setup_addr;
	void *exec_addr;
	bool original_enforcing;
	int ret;

	ret = register_kprobe(&kp);
	if (ret)
		return ret;
	lookup_name = (dirtywrap_kallsyms_lookup_name_fn)(void *)kp.addr;
	unregister_kprobe(&kp);
	if (!lookup_name)
		return -ENOENT;

	selinux_addr = (void *)lookup_name("selinux_state");
	setup_addr = (void *)lookup_name("call_usermodehelper_setup");
	exec_addr = (void *)lookup_name("call_usermodehelper_exec");
	if (!selinux_addr || !setup_addr || !exec_addr)
		return -ENOENT;

	selinux = (struct dirtywrap_selinux_state *)selinux_addr;
	umh_setup = (dirtywrap_umh_setup_fn)setup_addr;
	umh_exec = (dirtywrap_umh_exec_fn)exec_addr;

	original_enforcing = READ_ONCE(selinux->enforcing);
	if (!original_enforcing)
		return -EINVAL;

	WRITE_ONCE(selinux->enforcing, false);
	if (READ_ONCE(selinux->enforcing))
		return -EFAULT;

	info = umh_setup("/system/bin/sh", argv, envp, GFP_KERNEL,
			 NULL, NULL, NULL);
	if (!info) {
		WRITE_ONCE(selinux->enforcing, true);
		return -ENOMEM;
	}

	/*
	 * CONFIG_STATIC_USERMODEHELPER replaces the caller-supplied path with
	 * CONFIG_STATIC_USERMODEHELPER_PATH (empty on Android), turning
	 * call_usermodehelper_exec() into a silent no-op. Restore our
	 * interpreter on the freshly allocated subprocess_info before dispatch.
	 */
	info->path = "/system/bin/sh";

	/*
	 * call_usermodehelper_exec consumes and frees info on every return
	 * path. Returning an error from init makes the temporary module fail
	 * to load and unload immediately instead of being retained.
	 */
	ret = umh_exec(info, UMH_WAIT_EXEC);
	if (ret) {
		WRITE_ONCE(selinux->enforcing, true);
		return ret;
	}
	return -ENODEV;
#endif
}

static void __exit dirtywrap_exit(void)
{
}

module_init(dirtywrap_init);
module_exit(dirtywrap_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("LSPrivilege DirtyWrap temporary UMH forwarder");
