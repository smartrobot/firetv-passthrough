// SPDX-License-Identifier: GPL-2.0-or-later
#include "mvc3d.h"
#include "video_sink/video_priv.h"

static unsigned int source_width, eye_height;
#define output_width 1920u
#define output_height 1080u

/* In MVC mode, T7 combines VD1/VD2 before the VD1 scaler. Place full
 * source eyes in that input canvas, then scale the combined image once. */
struct half_scale_call { struct scaler_setting_s setting; };
static int half_return(struct kretprobe_instance *ri, struct pt_regs *regs) { return 0; }
static bool half_active(struct pt_regs *regs)
{
	return READ_ONCE(mvc3d_packed_on) && mvc3d_output_half() && regs->regs[0] &&
		*(u8 *)regs->regs[0] < 2 && regs->regs[1];
}
static int half_mif_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct mif_pos_s *s = (void *)ri->data;
	if (!half_active(regs)) return 1;
	memcpy(s, (void *)regs->regs[1], sizeof(*s));
	s->src_w = source_width; s->src_h = eye_height;
	s->start_x_lines = s->start_y_lines = 0;
	s->end_x_lines = source_width - 1; s->end_y_lines = eye_height - 1;
	s->l_hs_luma = s->r_hs_luma = s->l_hs_chrm = s->r_hs_chrm = 0;
	s->l_he_luma = s->r_he_luma = source_width - 1;
	s->l_he_chrm = s->r_he_chrm = source_width / 2 - 1;
	s->l_vs_luma = s->r_vs_luma = s->l_vs_chrm = s->r_vs_chrm = 0;
	s->l_ve_luma = s->r_ve_luma = eye_height - 1;
	s->l_ve_chrm = s->r_ve_chrm = eye_height / 2 - 1;
	s->h_skip = s->hc_skip = s->v_skip = s->vc_skip = 0;
	regs->regs[1] = (unsigned long)s;
	return 0;
}
static int half_scale_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct half_scale_call *c = (void *)ri->data;
	struct scaler_setting_s *s = (void *)regs->regs[1];
	if (!half_active(regs) || *(u8 *)regs->regs[0] != 0) return 1;
	if (!s->support || !s->frame_par) { mvc3d_output_fault(-ENODEV); return 1; }
	memcpy(&c->setting, s, sizeof(*s));
	c->setting.sc_h_enable = c->setting.sc_v_enable = c->setting.sc_top_enable = true;
	regs->regs[1] = (unsigned long)&c->setting;
	return 0;
}
/* Both eyes keep preblend start 0: each describes one full eye in source space.
 * The second eye (id 1) is offset only through its postblend start (x for SBS,
 * y for TAB), still in source space; that is where this driver takes VD2's place
 * in the combined pre-scaler canvas. VD1's postblend covers the whole output.
 * Confirmed on PS7718 hardware: both eyes are placed correctly in TAB and SBS
 * with 1080p and 720p sources. */
static int half_blend_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct blend_setting_s *s = (void *)ri->data;
	unsigned int id;
	if (!half_active(regs)) return 1;
	id = *(u8 *)regs->regs[0];
	memcpy(s, (void *)regs->regs[1], sizeof(*s));
	s->preblend_h_start = s->preblend_v_start = 0;
	s->preblend_h_end = source_width - 1;
	s->preblend_v_end = eye_height - 1;
	s->preblend_h_size = mvc3d_output_mode() == MVC3D_TAB ?
		((eye_height * 2) << 16) | source_width :
		(eye_height << 16) | (source_width * 2);
	s->postblend_h_start = id && mvc3d_output_mode() == MVC3D_SBS ? source_width : 0;
	s->postblend_v_start = id && mvc3d_output_mode() == MVC3D_TAB ? eye_height : 0;
	s->postblend_h_end = s->postblend_h_start + (id ? source_width : output_width) - 1;
	s->postblend_v_end = s->postblend_v_start + (id ? eye_height : output_height) - 1;
	s->postblend_h_size = (output_height << 16) | output_width;
	regs->regs[1] = (unsigned long)s;
	return 0;
}
static struct kretprobe half_probes[] = {
	{ .kp.symbol_name = "vd_mif_setting", .entry_handler = half_mif_entry,
	  .handler = half_return, .data_size = sizeof(struct mif_pos_s), .maxactive = 4 },
	{ .kp.symbol_name = "vd_scaler_setting", .entry_handler = half_scale_entry,
	  .handler = half_return, .data_size = sizeof(struct half_scale_call), .maxactive = 4 },
	{ .kp.symbol_name = "vd_blend_setting", .entry_handler = half_blend_entry,
	  .handler = half_return, .data_size = sizeof(struct blend_setting_s), .maxactive = 4 },
};
/* PS7718's non-frame-packed MVC fetch uses 0x80/0x88 line skipping.
 * Our full-eye windows feed a scaler, so neither eye may skip source lines. */
static int half_skip_pre(struct kprobe *p, struct pt_regs *regs)
{
	if (READ_ONCE(mvc3d_packed_on) && mvc3d_output_half()) regs->regs[21] = 0;
	return 0;
}
static struct kprobe half_skip_probes[2] = {
	{ .pre_handler = half_skip_pre }, { .pre_handler = half_skip_pre },
};
static unsigned int half_skip_count;
static unsigned int half_probe_count;
int mvc3d_half_prepare(unsigned int width, unsigned int height)
{
	static const u32 heads[][4] = {
		{ 0xd10203ff, 0xf800865e, 0xa9027bfd, 0xa9036ffc },
		{ 0xd102c3ff, 0xf800865e, 0xa9057bfd, 0xa9066ffc },
		{ 0xf800865e, 0xa9bc7bfd, 0xa9015ff8, 0xa90257f6 },
	};
	unsigned int i;
	source_width = width; eye_height = height;
	BUILD_BUG_ON(sizeof(struct mif_pos_s) != 144);
	BUILD_BUG_ON(sizeof(struct scaler_setting_s) != 32);
	BUILD_BUG_ON(sizeof(struct blend_setting_s) != 64);
	for (i = 0; i < ARRAY_SIZE(half_probes); i++) {
		struct kretprobe *p = &half_probes[i];
		u32 actual[4];
		unsigned long address = kallsyms_lookup_name(p->kp.symbol_name);
		int r;
		if (!address || probe_kernel_read(actual, (void *)address, sizeof(actual)) ||
		    memcmp(actual, heads[i], sizeof(actual))) return -ENODEV;
		p->kp.addr = NULL; p->kp.flags = 0;
		r = register_kretprobe(p);
		if (r) return r;
		half_probe_count++;
	}
	{
		static const unsigned int offsets[] = { 0xec8, 0xfe8 };
		static const u32 expected[][4] = {
			{ 0x7100011f, 0x1a9f17e8, 0x53196115, 0x52800228 },
			{ 0x7100013f, 0x52801109, 0x1a9f0135, 0x2a1503e1 },
		};
		unsigned long base = kallsyms_lookup_name("vd1_set_dcu");
		for (i = 0; i < 2; i++) {
			u32 actual[4];
			int r;
			if (!base || probe_kernel_read(actual, (void *)(base + offsets[i] - 12), sizeof(actual)) ||
			    memcmp(actual, expected[i], sizeof(actual))) return -ENODEV;
			half_skip_probes[i].addr = (kprobe_opcode_t *)(base + offsets[i]);
			half_skip_probes[i].flags = 0;
			r = register_kprobe(&half_skip_probes[i]);
			if (r) return r;
			half_skip_count++;
		}
	}
	return 0;
}

void mvc3d_half_stop(void)
{
	while (half_skip_count) unregister_kprobe(&half_skip_probes[--half_skip_count]);
	while (half_probe_count) unregister_kretprobe(&half_probes[--half_probe_count]);
}
