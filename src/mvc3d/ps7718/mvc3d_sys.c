// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * mvc3d: the display of a frame packed session, set up and put back in-kernel.
 *
 * What a root script did around each 3D session (save the HDMI mode and colour attribute, the UI
 * planes and the video layer state, switch to 1080p24 frame packed, hide the UI planes; all of it
 * back afterwards) is done here, at MVC3D_HW_START and at the session's stop or the last close of its
 * file (an app that crashes included). Players then need no root.
 *
 * The sysfs attributes are written through their own sysfs_ops (the same store/show functions a
 * write or read of the file calls): SELinux does not let a kernel thread open these files, and an
 * ioctl caller is an app. The attribute is found from the sysfs root (reached from this module's own
 * directory) by its path, following symlinks; the classes and devices used here (display, video,
 * graphics fb0-2, amhdmitx0) exist for the whole uptime.
 */
#include "mvc3d.h"

#define SYS_MODE "class/display/mode"
#define SYS_ATTR "class/amhdmitx/amhdmitx0/attr"
#define SYS_VGO "class/video/video_global_output"
#define SYS_DISABLE "class/video/disable_video"
#define FP_MODE "1080p24hz"

static int own_display = 1;
module_param(own_display, int, 0644);
MODULE_PARM_DESC(
	own_display,
	"1: a frame packed session's display (mode, UI planes, video layer) is set up and put back by the module");

bool mvc3d_own_display(void)
{
	return READ_ONCE(own_display) != 0;
}

/* the sysfs root: the top of our own /sys/module/mvc3d */
static struct kernfs_node *sys_root(void)
{
	struct kernfs_node *kn = THIS_MODULE->mkobj.kobj.sd;

	while (kn && kn->parent)
		kn = kn->parent;
	return kn;
}

/* "class/display/mode": its node, symlinks followed, with a reference; NULL if not there */
static struct kernfs_node *sys_lookup(const char *path)
{
	struct kernfs_node *kn = sys_root(), *next;
	char buf[96], *p = buf, *name;

	if (!kn || strscpy(buf, path, sizeof(buf)) < 0)
		return NULL;
	kernfs_get(kn);
	while ((name = strsep(&p, "/"))) {
		if (!*name)
			continue;
		next = kernfs_find_and_get(kn, name);
		kernfs_put(kn);
		if (!next)
			return NULL;
		if (kernfs_type(next) == KERNFS_LINK) {
			struct kernfs_node *t = next->symlink.target_kn;

			kernfs_get(t);
			kernfs_put(next);
			next = t;
		}
		kn = next;
	}
	return kn;
}

/* set: the value written (as a shell's echo, with its newline); get: the value read, one line */
static ssize_t sys_attr(const char *path, const char *set, char *get, size_t gsz)
{
	struct kernfs_node *kn = sys_lookup(path);
	const struct sysfs_ops *ops;
	struct kobject *kobj;
	struct attribute *attr;
	ssize_t r = -EINVAL;

	if (get && gsz)
		get[0] = 0;
	if (!kn)
		return -ENOENT;
	if (kernfs_type(kn) == KERNFS_FILE && kn->priv && kn->parent && kn->parent->priv) {
		kobj = kn->parent->priv;
		attr = kn->priv;
		ops = kobj->ktype ? kobj->ktype->sysfs_ops : NULL;
		if (ops) {
			kobject_get(kobj);
			if (set) {
				char v[64];

				snprintf(v, sizeof(v), "%s\n", set);
				r = ops->store ? ops->store(kobj, attr, v, strlen(v)) : -EPERM;
			} else {
				char *b = (char *)get_zeroed_page(GFP_KERNEL);

				r = -ENOMEM;
				if (b) {
					r = ops->show ? ops->show(kobj, attr, b) : -EPERM;
					if (r >= 0 && get && gsz) {
						strscpy(get, b, gsz);
						get[strcspn(get, "\n")] = 0;
					}
					free_page((unsigned long)b);
				}
			}
			kobject_put(kobj);
		}
	}
	kernfs_put(kn);
	return r;
}

int mvc3d_sys_read(const char *path, char *buf, size_t size)
{
	ssize_t r = sys_attr(path, NULL, buf, size);

	if (r < 0)
		pr_warn("read %s: %zd\n", path, r);
	return r < 0 ? r : 0;
}

int mvc3d_sys_write(const char *path, const char *val)
{
	ssize_t r = sys_attr(path, val, NULL, 0);

	if (r < 0)
		pr_warn("%s <- %s: %zd\n", path, val, r);
	return r < 0 ? r : 0;
}

/* the display as it was before the session */
static struct {
	bool taken;
	char mode[32], attr[32], vgo[8], dis[8], fps[8], dve[8], osd[3][8];
	char target[32], background[64];
	bool packed;
	int osd_on[3]; /* the plane's enable (osd_status), -1: not read */
} disp;

static DEFINE_MUTEX(disp_lock);

/* osd_display_debug as the script kept it: its first digits (at most 3), else 0 */
static void osd_get(int i, char *v, size_t vsz)
{
	char path[48], raw[64], *s;
	size_t n = 0;

	snprintf(path, sizeof(path), "class/graphics/fb%d/osd_display_debug", i);
	sys_attr(path, NULL, raw, sizeof(raw));
	for (s = raw; *s && n < 3 && n + 1 < vsz; s++)
		if (*s >= '0' && *s <= '9')
			v[n++] = *s;
	if (!n)
		v[n++] = '0';
	v[n] = 0;
}

/* the plane's enable from its osd_status ("osd[0] enable: 1"), -1 if not read */
static int osd_on_get(int i)
{
	char path[48], raw[64], *e;
	int on;

	snprintf(path, sizeof(path), "class/graphics/fb%d/osd_status", i);
	if (sys_attr(path, NULL, raw, sizeof(raw)) < 0)
		return -1;
	e = strstr(raw, "enable:");
	if (!e || kstrtoint(strim(e + 7), 0, &on))
		return -1;
	return !!on;
}

static int osd_set(int i, const char *debug, const char *blank)
{
	char path[48];

	snprintf(path, sizeof(path), "class/graphics/fb%d/osd_display_debug", i);
	if (sys_attr(path, debug, NULL, 0) < 0)
		return -EIO;
	snprintf(path, sizeof(path), "class/graphics/fb%d/blank", i);
	return sys_attr(path, blank, NULL, 0) < 0 ? -EIO : 0;
}

/*
 * The display mode is set only when its name changes: 2D 1080p24hz and frame packed 1080p24hz have the
 * same name. A player that switches the display to the film's rate first (Wholphin's refresh rate
 * switching, 2026-11-26) leaves it at 1080p24hz, and setting 1080p24hz again did not turn frame packing
 * on; back to 2D from frame packing would not turn it off. So when the name stays the same, the mode
 * goes through another mode first: dummy_l, the mode Android itself passes through between two modes
 * (no HDMI mode of its own: the display sees one mode change, not two with an HDCP authentication
 * each); 1080p60hz (the Cube's usual mode) if that cannot be set.
 */
static char via_mode[16] = "dummy_l";
module_param_string(via_mode, via_mode, sizeof(via_mode), 0644);
MODULE_PARM_DESC(via_mode,
		 "the mode set first when the mode name stays the same (dummy_l: no HDMI mode of its own, as Android does it; 1080p60hz: a second HDMI mode set, as before .26)");

static void mode_change_via(const char *from, const char *to)
{
	const char *via = via_mode[0] ? via_mode : "1080p60hz";
	bool dummy = !strncmp(via, "dummy", 5);

	if (strcmp(from, to))
		return;
	pr_info("display: %s again, through %s for a real mode set\n", to, via);
	if (mvc3d_sys_write(SYS_MODE, via) && dummy) {
		via = "1080p60hz";
		dummy = false;
		pr_info("display: no %s, through %s\n", via_mode, via);
		mvc3d_sys_write(SYS_MODE, via);
	}
	msleep(dummy ? 100 : 2000);
}

/*
 * (disp_lock held) everything back as it was: the count of settings that could not be put back. A
 * plane is shown again only if it was on before (osd_status; not read: shown, as before).
 */
static int display_restore(void)
{
	char v[32];
	int i, bad = 0;

	for (i = 0; i < 3; i++)
		bad += !!osd_set(i, disp.osd[i], disp.osd_on[i] == 0 ? "1" : "0");
	if (disp.vgo[0])
		bad += !!mvc3d_sys_write(SYS_VGO, disp.vgo);
	bad += !!mvc3d_sys_write(SYS_DISABLE, disp.dis[0] ? disp.dis : "0");
	/* the next mode set is 2D */
	mvc3d_fp_arm(false);
	msleep(1000);
	mode_change_via(disp.target, disp.mode);
	bad += !!mvc3d_sys_write(SYS_MODE, disp.mode);
	msleep(2000);
	if (disp.attr[0] && !mvc3d_sys_read(SYS_ATTR, v, sizeof(v)) && strcmp(v, disp.attr))
		bad += !!mvc3d_sys_write(SYS_ATTR, disp.attr);
	if (disp.fps[0])
		bad += !!mvc3d_kparam("aml_media", "framepacking_support", disp.fps, NULL, 0);
	if (disp.dve[0] && !mvc3d_kparam("aml_media", "dolby_vision_enable", NULL, v, sizeof(v)) &&
	    strcmp(v, disp.dve))
		bad += !!mvc3d_kparam("aml_media", "dolby_vision_enable", disp.dve, NULL, 0);
	if (disp.packed && disp.background[0])
		bad += !!mvc3d_sys_write("class/video/video_background", disp.background);
	disp.taken = false;
	mvc3d_sys_read(SYS_MODE, v, sizeof(v));
	if (strcmp(v, disp.mode)) {
		pr_err("display back: mode %s, not %s\n", v, disp.mode);
		bad++;
	}
	pr_info("display back: mode %s%s\n", v, bad ? " (not everything put back)" : "");
	return bad;
}

/*
 * (process context; frame packing hooks on) the display saved, 1080p24 frame packed, UI planes
 * hidden, the video layer on: 0, or an error with everything put back
 */
int mvc3d_display_take(void)
{
	int i, r = 0;

	mutex_lock(&disp_lock);
	if (disp.taken)
		goto out;
	if (mvc3d_sys_read(SYS_MODE, disp.mode, sizeof(disp.mode)) || !disp.mode[0]) {
		r = -EIO;
		goto out;
	}
	mvc3d_sys_read(SYS_ATTR, disp.attr, sizeof(disp.attr));
	mvc3d_sys_read(SYS_VGO, disp.vgo, sizeof(disp.vgo));
	if (mvc3d_sys_read(SYS_DISABLE, disp.dis, sizeof(disp.dis)))
		disp.dis[0] = 0;
	mvc3d_kparam("aml_media", "framepacking_support", NULL, disp.fps, sizeof(disp.fps));
	mvc3d_kparam("aml_media", "dolby_vision_enable", NULL, disp.dve, sizeof(disp.dve));
	for (i = 0; i < 3; i++) {
		osd_get(i, disp.osd[i], sizeof(disp.osd[i]));
		disp.osd_on[i] = osd_on_get(i);
	}
	pr_info("display before: mode %s attr %s video_global_output %s disable_video %s framepacking_support %s dolby_vision_enable %s osd %s %s %s (on %d %d %d)\n",
		disp.mode, disp.attr, disp.vgo, disp.dis, disp.fps, disp.dve, disp.osd[0],
		disp.osd[1], disp.osd[2], disp.osd_on[0], disp.osd_on[1], disp.osd_on[2]);
	disp.packed = mvc3d_dev && mvc3d_dev->packed;
	strscpy(disp.target, mvc3d_output_half() ? (mvc3d_packed_eye_height() == 720 ? "1080p60hz" : "1080p24hz") : disp.packed ? (mvc3d_packed_eye_height() == 720 ? "2160p60hz" : "2160p24hz") : FP_MODE, sizeof(disp.target));
	disp.background[0] = 0;
	if (disp.packed) {
		char raw[96];
		unsigned int channel, no_channel;
		if (mvc3d_sys_read("class/video/video_background", raw, sizeof(raw)) ||
		    sscanf(raw, "channel_bg(0x%x) no_channel_bg(0x%x)", &channel, &no_channel) != 2) {
			r = -EIO;
			goto out;
		}
		snprintf(disp.background, sizeof(disp.background), "%u %u", channel, no_channel);
	}
	disp.taken = true;
	/* before arming: the intermediate mode is 2D */
	mode_change_via(disp.mode, disp.target);
	mvc3d_fp_arm(true);
	msleep(1000);
	if (disp.packed) {
		r = mvc3d_sys_write(SYS_ATTR, "444,8bit");
		if (!r) r = mvc3d_sys_write("class/video/video_background", "17858688 17858688");
		if (r) goto failed;
	}
	r = mvc3d_sys_write(SYS_MODE, disp.target);
	/*
	 * Packed output: the write must succeed. Frame packing: as before Void3D, its result is not used;
	 * the frame packing hooks act on this mode set and mvc3d_fp_on below is the check.
	 */
	if (r && disp.packed) goto failed;
	r = 0;
	/* frame packing on: 3 s as always, up to 6 s for a slow mode set */
	for (i = 0; i < 6; i++) {
		msleep(1000);
		if (i >= 2) {
			char observed_mode[32];
			if (disp.packed) {
				if (!mvc3d_sys_read(SYS_MODE, observed_mode, sizeof(observed_mode)) &&
				    !strcmp(observed_mode, disp.target)) break;
			} else if (READ_ONCE(mvc3d_fp_on)) break;
		}
	}
	if (!disp.packed && !READ_ONCE(mvc3d_fp_on)) {
		pr_warn("display: frame packing did not come on\n");
		display_restore();
		r = -EIO;
		goto out;
	}
	/*
	 * The UI: over both eyes for a player that draws it per eye (ui_3d: the frame packing hooks
	 * stretch its planes), else off (HWC frames no longer switch the planes on). The video layer on.
	 */
	if (!disp.packed && !mvc3d_ui3d_active())
		for (i = 0; i < 3; i++)
			osd_set(i, "1", "1");
	mvc3d_sys_write(SYS_DISABLE, "0");
	mvc3d_sys_write(SYS_VGO, "1");
	{
		char v[32], a[32];

		mvc3d_sys_read(SYS_MODE, v, sizeof(v));
		mvc3d_sys_read(SYS_ATTR, a, sizeof(a));
		pr_info("display %s: mode %s attr %s, UI %s\n",
			mvc3d_output_name(), v, a,
			disp.packed ? "managed by packed output" : mvc3d_ui3d_active() ? "over both eyes" : "hidden");
	}
	if (disp.packed) {
		char mode[32], attr[32];
		if (mvc3d_sys_read(SYS_MODE, mode, sizeof(mode)) || strcmp(mode, disp.target) ||
		    mvc3d_sys_read(SYS_ATTR, attr, sizeof(attr)) || strcmp(attr, "444,8bit")) {
			r = -EIO;
			goto failed;
		}
	}
	goto out;
failed:
	if (disp.packed) mvc3d_packed_quiesce();
	display_restore();

out:
	mutex_unlock(&disp_lock);
	return r;
}

/*
 * (process context) the display as it was before mvc3d_display_take(): the count of settings that
 * could not be put back
 */
int mvc3d_display_give_back(void)
{
	int bad = 0;

	mutex_lock(&disp_lock);
	if (disp.taken)
		bad = display_restore();
	mutex_unlock(&disp_lock);
	return bad;
}
