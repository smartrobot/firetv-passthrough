// SPDX-License-Identifier: GPL-2.0-or-later
#include "mvc3d.h"
#include "void3d_format.h"
#include <linux/fb.h>
#include <linux/io.h>
#include "osd/osd.h"
#include "osd/osd_fb.h"

#define MARKER_BYTES (VOID3D_MARKER_WIDTH * VOID3D_MARKER_HEIGHT * 4)
#define MARKER_PAGES (MARKER_BYTES / PAGE_SIZE)

bool mvc3d_packed_on;
static struct file *marker_file;
static unsigned long backup[MARKER_PAGES];
static unsigned long marker_phys;
static unsigned char __iomem *marker_mapping;
static int (*allocate_framebuffer)(struct fb_info *);
static struct void3d_layout layout;
static bool probe_on, want_ui, marker_written;
static unsigned int eye_height, output_width, output_height;
static unsigned int eye_width, display_eye_height, right_x, right_y;
static bool has_marker;
static int output_error;
static unsigned int frames;
static bool layout_ready;

bool mvc3d_packed_ready(void) { return READ_ONCE(layout_ready) && !READ_ONCE(output_error); }

int mvc3d_packed_error(void) { return READ_ONCE(output_error); }
unsigned int mvc3d_packed_eye_height(void) { return eye_height; }

static void fault(int error)
{
	if (!cmpxchg(&output_error, 0, error)) {
		pr_err("Packed 3D output failed: %d\n", error);
		mvc3d_output_fault(error);
	}
}

static void layout_timeout_fn(struct work_struct *work)
{
	if (READ_ONCE(mvc3d_packed_on) && !mvc3d_packed_ready()) {
		pr_err("Packed 3D stereo UI did not become ready within 5 seconds\n");
		fault(-ETIMEDOUT);
	}
}
static DECLARE_DELAYED_WORK(layout_timeout, layout_timeout_fn);

void mvc3d_packed_started(void)
{
	if (!mvc3d_packed_ready()) {
		pr_info("Packed 3D output pending: waiting for the player's stereo UI\n");
		schedule_delayed_work(&layout_timeout, msecs_to_jiffies(5000));
	}
}

struct osd_call {
	struct osd_layers_fence_map_s *map;
	struct display_flip_info_s display;
	struct layer_fence_map_s layers[3];
	bool ready;
	int ui_index;
};

/* Keep the OSD driver's buffer/fence ownership. Only empty slots may be borrowed. */
static int osd_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct osd_call *call = (void *)ri->data;
	struct osd_layers_fence_map_s *fm = (void *)regs->regs[2];
	struct vinfo_s *vi = (void *)regs->regs[1];
	struct layer_fence_map_s *a, *b, *marker;
	unsigned int split, bottom;

	call->map = NULL;
	if (!READ_ONCE(mvc3d_packed_on) || regs->regs[0] != VIU1)
		return 1;
	if (!vi || vi->width != output_width || vi->height != output_height || vi->field_height != output_height) {
		if (mvc3d_dev && READ_ONCE(mvc3d_dev->started)) fault(-ERANGE);
		return 1;
	}
	if (!fm || !virt_addr_valid(fm)) { fault(-EFAULT); return 1; }
	a = &fm->layer_map[0];
	b = &fm->layer_map[1];
	marker = &fm->layer_map[2];
	/* Both UI eyes require planes 0/1; only Void3D uses plane 2 for metadata. */
	if (marker->enable || marker->buf_file || marker->in_fence) {
		if (!READ_ONCE(output_error))
			pr_err("Packed 3D spare slot occupied: en=%u fb=%u buffer=%d fence=%d addr=%lx ours=%lx\n",
				marker->enable, marker->fb_index, !!marker->buf_file, !!marker->in_fence,
				(unsigned long)marker->ext_addr, marker_phys);
		fault(-EBUSY);
		return 1;
	}
	/* Wholphin moves its unused SurfaceView into the packed frame's gap AFTER
	 * START returns. That gap has no image in these output modes, so its pixels are clipped.
	 * Keep each original slot's buffer and fence ownership even when its scanout
	 * geometry is replaced by the second eye of the UI. */
	{
		int i, ui = -1, active = 0;
		/* HWC destinations are physical output pixels, not Android background pixels. */
		unsigned int bh = vi->field_height;
		for (i = 0; i < 2; i++) {
			struct layer_fence_map_s *l = &fm->layer_map[i];
			if (!l->enable) continue;
			if (bh && bh <= 4096 && l->dst_h && l->dst_h <= 4 &&
			    l->dst_w <= 4 && l->dst_y * 2205 >= bh * 1080 &&
			    (l->dst_y + l->dst_h) * 2205 <= bh * 1125)
				continue;
			ui = i;
			active++;
		}
		call->ui_index = active == 1 ? ui : -1;
		call->ready = !want_ui || active == 0 || (active == 1 &&
			fm->layer_map[ui].fb_index == ui && fm->layer_map[ui].ext_addr &&
			fm->layer_map[ui].src_h >= 720 && fm->layer_map[ui].src_h <= 2160 &&
			fm->layer_map[ui].src_w <= 3840 &&
			!fm->layer_map[ui].src_x && !fm->layer_map[ui].src_y &&
			!fm->layer_map[ui].dst_x && !fm->layer_map[ui].dst_y &&
			!fm->layer_map[ui].dim_layer && !fm->layer_map[ui].secure_enable);
		if (!call->ready && READ_ONCE(layout_ready) && mvc3d_dev && READ_ONCE(mvc3d_dev->started)) {
			pr_err("Packed 3D UI changed after ready: active=%d ui=%d\n", active, ui);
			fault(-EBUSY);
			return 1;
		}
		if (!call->ready) WRITE_ONCE(layout_ready, false);
	}
	call->map = fm;
	call->display = fm->disp_info;
	memcpy(call->layers, fm->layer_map, sizeof(call->layers));
	fm->disp_info.background_w = fm->disp_info.fullscreen_w = output_width;
	fm->disp_info.background_h = fm->disp_info.fullscreen_h = output_height;
	fm->disp_info.position_x = fm->disp_info.position_y = 0;
	fm->disp_info.position_w = output_width;
	fm->disp_info.position_h = output_height;
	if (want_ui && call->ready && call->ui_index >= 0) {
		unsigned int ui = call->ui_index;
		a = &fm->layer_map[0];
		b = &fm->layer_map[1];
		memcpy(a, &call->layers[ui], sizeof(*a));
		/* Existing clients draw a 1080/45/1080 packed GUI into their surface. */
		split = a->src_h * 1080 / 2205;
		bottom = a->src_h * 1125 / 2205;
		memcpy(b, &call->layers[ui], sizeof(*b));
		b->fb_index = 1;
		a->fb_index = 0;
		/* The driver waits both input fences before programming the blend and
		 * retains the original buffers until the following composition. */
		a->buf_file = call->layers[0].buf_file;
		a->in_fence = call->layers[0].in_fence;
		a->in_fd = call->layers[0].in_fd;
		a->out_fd = call->layers[0].out_fd;
		b->buf_file = call->layers[1].buf_file;
		b->in_fence = call->layers[1].in_fence;
		b->in_fd = call->layers[1].in_fd;
		b->out_fd = call->layers[1].out_fd;
		b->src_y = bottom;
		b->src_h = a->src_h - bottom;
		a->src_h = split;
		a->dst_w = b->dst_w = eye_width;
		a->dst_h = b->dst_h = display_eye_height;
		a->dst_y = 0;
		a->dst_x = 0;
		b->dst_x = right_x;
		b->dst_y = right_y;
		a->zorder = 1;
		b->zorder = 2;
	} else {
		/* No video is presented while the player's stereo UI is pending. */
		a->enable = b->enable = 0;
	}
	memset(marker, 0, sizeof(*marker));
	marker->fb_index = 2;
	marker->enable = has_marker;
	marker->in_fd = marker->out_fd = -1;
	marker->ext_addr = marker_phys;
	marker->format = 1; /* Android HAL_PIXEL_FORMAT_RGBA_8888 */
	marker->compose_type = DIRECT_COMPOSE_MODE;
	marker->fb_width = marker->src_w = marker->dst_w = VOID3D_MARKER_WIDTH;
	marker->fb_height = marker->src_h = marker->dst_h = VOID3D_MARKER_HEIGHT;
	marker->dst_x = VOID3D_MARKER_X;
	marker->byte_stride = VOID3D_MARKER_WIDTH * 4;
	marker->pxiel_stride = VOID3D_MARKER_WIDTH;
	marker->plane_alpha = 0x100;
	marker->blend_mode = BLEND_MODE_NONE;
	marker->zorder = 3;
	return 0;
}

static int osd_return(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct osd_call *call = (void *)ri->data;
	if (call->map) {
		memcpy(call->map->layer_map, call->layers, sizeof(call->layers));
		call->map->disp_info = call->display;
		WRITE_ONCE(frames, READ_ONCE(frames) + 1);
		if (call->ready && !READ_ONCE(layout_ready)) {
			WRITE_ONCE(layout_ready, true);
			pr_info("Packed 3D layout ready: stereo UI composed\n");
		}
	}
	return 0;
}

static struct kretprobe osd_probe = {
	.kp.symbol_name = "_osd_pan_display_layers_fence",
	.entry_handler = osd_entry, .handler = osd_return,
	.data_size = sizeof(struct osd_call), .maxactive = 8,
};

struct marker_io { int result; bool close; };

/* Use fb_open's existing allocation and reference, never allocate another scanout buffer. */
static void marker_io(void *arg)
{
	struct marker_io *io = arg;
	struct fb_info *info;
	struct osd_fb_dev_s *owner;
	unsigned int i, p;
	unsigned char *page = NULL;


	io->result = 0;
	if (io->close) {
		if (marker_file && marker_written)
			for (i = 0; i < MARKER_PAGES; i++) {
				for (p = 0; p < PAGE_SIZE; p++)
					WRITE_ONCE(*(u8 __force *)(marker_mapping + i * PAGE_SIZE + p), ((u8 *)backup[i])[p]);
				wmb();
			}
		if (marker_file) filp_close(marker_file, NULL);
		marker_file = NULL;
		marker_written = false;
		for (i = 0; i < MARKER_PAGES; i++) {
			if (backup[i]) free_page(backup[i]);
			backup[i] = 0;
		}
		return;
	}
	/* fb_open stores a referenced fb_info in file->private_data on PS7718. */
	BUILD_BUG_ON(offsetof(struct file, private_data) != 200);
	BUILD_BUG_ON(offsetof(struct fb_info, fbops) != 768);
	BUILD_BUG_ON(offsetof(struct fb_info, par) != 840);
	BUILD_BUG_ON(offsetof(struct osd_fb_dev_s, fb_mem_paddr) != 48);
	BUILD_BUG_ON(offsetof(struct osd_fb_dev_s, fb_mem_vaddr) != 56);
	BUILD_BUG_ON(offsetof(struct osd_fb_dev_s, fb_len) != 64);
	marker_file = filp_open("/dev/graphics/fb2", O_RDONLY, 0);
	if (IS_ERR(marker_file)) {
		io->result = PTR_ERR(marker_file); marker_file = NULL; return;
	}
	info = marker_file->private_data;
	if (info && info->node == 2 && !info->fix.smem_start) {
		/* The driver's mmap path normally performs this lazy allocation. */
		mutex_lock(&info->lock);
		if (!info->fix.smem_start) io->result = allocate_framebuffer(info);
		mutex_unlock(&info->lock);
		if (io->result) return;
	}
	owner = info ? info->par : NULL;
	if (!owner || owner->fb_info != info || owner->fb_index != 2 ||
	    owner->fb_len < MARKER_BYTES || !owner->fb_mem_paddr ||
	    (unsigned long)owner->fb_mem_vaddr < PAGE_OFFSET) {
		pr_err("Void3D: framebuffer owner has no CPU-accessible marker allocation\n");
		io->result = -ENODEV; return;
	}
	marker_phys = owner->fb_mem_paddr;
	marker_mapping = owner->fb_mem_vaddr;
	for (i = 0; i < MARKER_PAGES; i++) {
		backup[i] = get_zeroed_page(GFP_KERNEL);
		if (!backup[i]) { io->result = -ENOMEM; return; }
		if (probe_kernel_read((void *)backup[i],
				      (void __force *)(marker_mapping + i * PAGE_SIZE), PAGE_SIZE)) {
			io->result = -EFAULT; return;
		}
	}
	page = (void *)get_zeroed_page(GFP_KERNEL);
	if (!page) { io->result = -ENOMEM; return; }
	/* From here every changed byte has a backup, including a short write. */
	marker_written = true;
	for (i = 0; i < MARKER_PAGES; i++) {
		for (p = 0; p < PAGE_SIZE / 4; p++) {
			unsigned int x = (i * (PAGE_SIZE / 4) + p) % VOID3D_MARKER_WIDTH;
			unsigned char c = void3d_marker_white(&layout, x) ? 255 : 0;
			page[p * 4] = page[p * 4 + 1] = page[p * 4 + 2] = c;
			page[p * 4 + 3] = 255;
		}
		for (p = 0; p < PAGE_SIZE; p++)
			WRITE_ONCE(*(u8 __force *)(marker_mapping + i * PAGE_SIZE + p), page[p]);
		wmb();
	}
	free_page((unsigned long)page);
}

int mvc3d_packed_prepare(unsigned int width, unsigned int height, bool ui)
{
	struct marker_io io = {0};
	int r;
	static const u32 expected[] = { 0xd10303ff, 0xf800865e, 0xa9067bfd, 0xa9076ffc };
	u32 actual[ARRAY_SIZE(expected)];
	unsigned long address = kallsyms_lookup_name("_osd_pan_display_layers_fence");
	if (!address || probe_kernel_read(actual, (void *)address, sizeof(actual)) ||
	    memcmp(actual, expected, sizeof(actual))) return -ENODEV;
	has_marker = mvc3d_output_mode() == MVC3D_VOID3D;
	if (has_marker) {
		allocate_framebuffer = (void *)kallsyms_lookup_name("malloc_osd_memory");
		if (!allocate_framebuffer || probe_kernel_read(actual, (void *)allocate_framebuffer, sizeof(actual)) ||
		    actual[0] != 0xd10203ff || actual[1] != 0xf800865e ||
		    actual[2] != 0xa9027bfd || actual[3] != 0xa9036ffc) return -ENODEV;
	}
	BUILD_BUG_ON(offsetof(struct osd_layers_fence_map_s, disp_info) != 24);
	BUILD_BUG_ON(offsetof(struct osd_layers_fence_map_s, layer_map) != 56);
	if (void3d_layout_init(&layout, width, height, 0)) return -EINVAL;
	WRITE_ONCE(output_error, 0);
	WRITE_ONCE(frames, 0);
	WRITE_ONCE(layout_ready, false);
	want_ui = ui;
	eye_height = height;
	output_width = has_marker ? 3840 : 1920;
	output_height = has_marker ? 2160 : 1080;
	eye_width = has_marker ? width : mvc3d_output_mode() == MVC3D_SBS ? 960 : 1920;
	display_eye_height = has_marker ? height : mvc3d_output_mode() == MVC3D_TAB ? 540 : 1080;
	right_x = mvc3d_output_mode() == MVC3D_SBS ? 960 : 0;
	right_y = has_marker ? 1080 : mvc3d_output_mode() == MVC3D_TAB ? 540 : 0;
	if (has_marker) mvc3d_in_worker(marker_io, &io);
	if (io.result) { r = io.result; goto fail; }
	osd_probe.kp.addr = NULL;
	osd_probe.kp.flags = 0;
	r = register_kretprobe(&osd_probe);
	if (r) goto fail;
	probe_on = true;
	if (mvc3d_output_half()) { r = mvc3d_half_prepare(width, height); if (r) goto fail; }
	WRITE_ONCE(mvc3d_packed_on, true);
	return 0;
fail:
	mvc3d_packed_stop();
	return r;
}

int mvc3d_packed_wait(void)
{
	unsigned int i;
	for (i = 0; i < 100; i++) {
		if (READ_ONCE(output_error)) return READ_ONCE(output_error);
		if (READ_ONCE(frames)) return 0;
		msleep(50);
	}
	return -ETIMEDOUT;
}

void mvc3d_packed_quiesce(void)
{
	WRITE_ONCE(mvc3d_packed_on, false);
	cancel_delayed_work_sync(&layout_timeout);
	if (probe_on) unregister_kretprobe(&osd_probe);
	probe_on = false;
	mvc3d_half_stop();
}

void mvc3d_packed_stop(void)
{
	struct marker_io io = { .close = true };
	mvc3d_packed_quiesce();
	mvc3d_in_worker(marker_io, &io);
	if (io.result) pr_err("Void3D framebuffer restore failed: %d\n", io.result);
}
