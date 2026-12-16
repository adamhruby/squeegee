#pragma once
// Shared panel helpers in the Squeegee style: a flat background and a foreground colour picked
// from the Squeegee crayon palette, lettering in iA Writer Duo S whose colour follows the
// background, and the controller silhouette drawn in the foreground colour.
//
// DualSense and DualSense Gates are borderless like the Squeegee panels, so two attached
// modules read as one panel. A colour picked on either one is applied to both while attached.
#include "DualSenseFamily.hpp"
#include "Swatches.hpp"
#include "Logo.hpp"

namespace panelkit {

using squeegee::findSwatch;
using squeegee::swatchColor;

const int DEFAULT_BG = 0x531b93;  // Eggplant
const int DEFAULT_FG = 0xff2f92;  // Strawberry

/** Panel colours of a module, as indices into the Squeegee palette. */
struct Painted {
	int bgId = findSwatch(DEFAULT_BG);
	int fgId = findSwatch(DEFAULT_FG);

	void coloursToJson(json_t* rootJ) {
		json_object_set_new(rootJ, "bgHex", json_string(squeegee::hexString(bgId).c_str()));
		json_object_set_new(rootJ, "fgHex", json_string(squeegee::hexString(fgId).c_str()));
	}

	void coloursFromJson(json_t* rootJ) {
		json_t* bgJ = json_object_get(rootJ, "bgHex");
		if (json_is_string(bgJ))
			bgId = findSwatch(squeegee::parseHex(json_string_value(bgJ)));
		json_t* fgJ = json_object_get(rootJ, "fgHex");
		if (json_is_string(fgJ))
			fgId = findSwatch(squeegee::parseHex(json_string_value(fgJ)));
	}
};

inline Painted* painted(Module* m) {
	return dynamic_cast<Painted*>(m);
}

/** Colours of a module; the defaults without one (module browser). */
inline NVGcolor bgColor(Module* m) {
	Painted* p = painted(m);
	return swatchColor(p ? p->bgId : findSwatch(DEFAULT_BG));
}

inline NVGcolor fgColor(Module* m) {
	Painted* p = painted(m);
	return swatchColor(p ? p->fgId : findSwatch(DEFAULT_FG));
}

/** WCAG relative luminance, 0 (black) to 1 (white). */
inline float luminance(NVGcolor c) {
	auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
	return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
}

/** True when white lettering reads better than black (the contrast ratios cross at 0.18). */
inline bool isDark(NVGcolor bg) {
	return luminance(bg) < 0.18f;
}

/** Lettering: light grey on dark backgrounds, dark grey on light ones. */
inline NVGcolor ink(NVGcolor bg) {
	return isDark(bg) ? nvgRGBAf(1.f, 1.f, 1.f, 0.85f) : nvgRGBAf(0.f, 0.f, 0.f, 0.72f);
}

/** Thin rules between groups of controls: white on dark backgrounds, black on light ones. */
inline NVGcolor ruleColor(NVGcolor bg) {
	return isDark(bg) ? nvgRGBAf(1.f, 1.f, 1.f, 0.25f) : nvgRGBAf(0.f, 0.f, 0.f, 0.25f);
}

inline std::shared_ptr<window::Font> font(bool bold) {
	std::shared_ptr<window::Font> f = APP->window->loadFont(asset::plugin(pluginInstance,
		bold ? "res/fonts/iAWriterDuoS-Bold.ttf" : "res/fonts/iAWriterDuoS-Regular.ttf"));
	if (!f || f->handle < 0)
		f = APP->window->loadFont(asset::system("res/fonts/DejaVuSans.ttf"));
	return f;
}

/** Text at a position in px, centred by default. Uses the current fill colour. */
inline void text(NVGcontext* vg, bool bold, float size, float x, float y, const char* s, int align = NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE) {
	std::shared_ptr<window::Font> f = font(bold);
	if (!f || f->handle < 0)
		return;
	nvgFontFaceId(vg, f->handle);
	nvgFontSize(vg, size);
	nvgTextLetterSpacing(vg, 0.f);
	nvgTextAlign(vg, align);
	nvgText(vg, x, y, s, NULL);
}

/** Draws every shape of an SVG in one colour, keeping each shape's own opacity and stroke. */
inline void drawTinted(NVGcontext* vg, window::Svg* svg, NVGcolor col) {
	if (!svg || !svg->handle)
		return;
	for (NSVGshape* sh = svg->handle->shapes; sh; sh = sh->next) {
		if (!(sh->flags & NSVG_FLAGS_VISIBLE))
			continue;
		nvgBeginPath(vg);
		for (NSVGpath* p = sh->paths; p; p = p->next) {
			nvgMoveTo(vg, p->pts[0], p->pts[1]);
			for (int i = 1; i + 2 < p->npts; i += 3) {
				float* q = &p->pts[i * 2];
				nvgBezierTo(vg, q[0], q[1], q[2], q[3], q[4], q[5]);
			}
			if (p->closed)
				nvgClosePath(vg);
		}
		if (sh->fill.type == NSVG_PAINT_COLOR) {
			float a = ((sh->fill.color >> 24) & 0xff) / 255.f * sh->opacity;
			nvgFillColor(vg, nvgTransRGBAf(col, col.a * a));
			nvgFill(vg);
		}
		if (sh->stroke.type == NSVG_PAINT_COLOR && sh->strokeWidth > 0.f) {
			float a = ((sh->stroke.color >> 24) & 0xff) / 255.f * sh->opacity;
			nvgStrokeColor(vg, nvgTransRGBAf(col, col.a * a));
			nvgStrokeWidth(vg, sh->strokeWidth);
			nvgLineCap(vg, sh->strokeLineCap == NSVG_CAP_ROUND ? NVG_ROUND : sh->strokeLineCap == NSVG_CAP_SQUARE ? NVG_SQUARE : NVG_BUTT);
			nvgLineJoin(vg, sh->strokeLineJoin == NSVG_JOIN_ROUND ? NVG_ROUND : sh->strokeLineJoin == NSVG_JOIN_BEVEL ? NVG_BEVEL : NVG_MITER);
			nvgMiterLimit(vg, sh->miterLimit);
			nvgStroke(vg);
		}
	}
}

/** m and the modules joined to it on either side whose model is in `models` (a row of
DualSense, Gates and Feedback panels). */
inline std::vector<Module*> chain(Module* m, const std::vector<Model*>& models) {
	std::vector<Module*> v;
	if (!m)
		return v;
	auto in = [&](Module* x) {
		return x && std::find(models.begin(), models.end(), x->model) != models.end();
	};
	v.push_back(m);
	for (Module* x = m->leftExpander.module; in(x) && v.size() < 8; x = x->leftExpander.module)
		v.push_back(x);
	for (Module* x = m->rightExpander.module; in(x) && v.size() < 8; x = x->rightExpander.module)
		v.push_back(x);
	return v;
}

/** Sets a colour on every module in `mods` as one undo step. */
inline void setColour(std::vector<Module*> mods, bool fg, int id, const std::string& name) {
	history::ComplexAction* c = new history::ComplexAction;
	c->name = name;
	for (Module* m : mods) {
		Painted* p = painted(m);
		if (!p)
			continue;
		history::ModuleChange* h = new history::ModuleChange;
		h->name = name;
		h->moduleId = m->id;
		h->oldModuleJ = APP->engine->moduleToJson(m);
		(fg ? p->fgId : p->bgId) = id;
		h->newModuleJ = APP->engine->moduleToJson(m);
		c->push(h);
	}
	APP->history->push(c);
}

/** Background and Foreground submenus with the whole Squeegee palette. */
inline void appendColourMenu(ui::Menu* menu, Module* m, std::vector<Model*> family) {
	Painted* p = painted(m);
	if (!p)
		return;
	auto colourMenu = [=](const char* title, bool fg) {
		return createSubmenuItem(title, squeegee::swatchName(fg ? p->fgId : p->bgId), [=](ui::Menu* menu) {
			for (int i = 0; i < squeegee::NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(squeegee::swatchName(i), "",
					[=]() { return (fg ? p->fgId : p->bgId) == i; },
					[=]() {
						std::vector<Module*> mods = chain(m, family);
						setColour(mods, fg, i, fg ? "set DualSense foreground" : "set DualSense background");
					});
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		});
	};
	menu->addChild(colourMenu("Background", false));
	menu->addChild(colourMenu("Foreground", true));
}

/** Squeegee logo at the bottom centre of every panel: the same 16 px as in Typo and
Backdrop, in the foreground colour at Typo's opacity. */
const float LOGO_SIZE = 16.f;
const float LOGO_Y = 365.4f;    // centre
const float LOGO_ALPHA = 0.45f;

inline void drawLogo(NVGcontext* vg, float width, NVGcolor fg) {
	fg.a *= LOGO_ALPHA;
	squeegee::drawSqueegeeLogo(vg, width / 2, LOGO_Y, LOGO_SIZE, fg);
}

/** Panel artwork, drawn inside the panel's framebuffer: the background, `paint`, the logo. */
struct Art : widget::Widget {
	Module* module = NULL;
	std::function<void(NVGcontext*, NVGcolor bg, NVGcolor fg)> paint;
	int seenBg = -1, seenFg = -1;

	void draw(const DrawArgs& args) override {
		NVGcolor bg = bgColor(module);
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
		nvgFillColor(args.vg, bg);
		nvgFill(args.vg);
		NVGcolor fg = fgColor(module);
		if (paint)
			paint(args.vg, bg, fg);
		drawLogo(args.vg, box.size.x, fg);
	}
};

/** Replaces the panel's border with the artwork; call after setPanel(). */
inline Art* installArt(ModuleWidget* mw, std::function<void(NVGcontext*, NVGcolor, NVGcolor)> paint) {
	app::SvgPanel* panel = dynamic_cast<app::SvgPanel*>(mw->getPanel());
	if (!panel)
		return NULL;
	panel->panelBorder->visible = false;
	Art* art = new Art;
	art->module = mw->module;
	art->box.size = panel->box.size;
	art->paint = paint;
	panel->fb->addChild(art);
	return art;
}

/** UI thread, every step: redraw the cached panel when a colour changed. */
inline void updateArt(ModuleWidget* mw, Art* art) {
	Painted* p = painted(mw->module);
	if (!art || !p)
		return;
	if (p->bgId == art->seenBg && p->fgId == art->seenFg)
		return;
	art->seenBg = p->bgId;
	art->seenFg = p->fgId;
	if (app::SvgPanel* panel = dynamic_cast<app::SvgPanel*>(mw->getPanel()))
		panel->fb->setDirty();
}

} // namespace panelkit
