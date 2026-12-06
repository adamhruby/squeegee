// Shared Squeegee logo drawing.
//
// The logo is traced from squeegee_S-01.svg into a nanoVG command stream by
// tools/svg2nvg.py (see SqueegeeLogo.hpp), so it can be filled with any colour.
#pragma once

#include <rack.hpp>
#include <algorithm>

#include "SqueegeeLogo.hpp"

namespace squeegee {


/** Replays the logo command stream, centred on (cx, cy), `size` px tall/wide. */
static void drawSqueegeeLogo(NVGcontext* vg, float cx, float cy, float size, NVGcolor col) {
	if (size < 4.f)
		return;

	float s = size / std::max(SQUEEGEE_LOGO_W, SQUEEGEE_LOGO_H);
	nvgSave(vg);
	nvgTranslate(vg, cx - SQUEEGEE_LOGO_W * s * 0.5f, cy - SQUEEGEE_LOGO_H * s * 0.5f);
	nvgScale(vg, s, s);

	nvgBeginPath(vg);
	for (int i = 0; i < SQUEEGEE_LOGO_CMD_LEN;) {
		int t = (int) SQUEEGEE_LOGO_CMDS[i++];
		if (t == 0) {
			nvgMoveTo(vg, SQUEEGEE_LOGO_CMDS[i], SQUEEGEE_LOGO_CMDS[i + 1]);
			i += 2;
		}
		else if (t == 1) {
			nvgLineTo(vg, SQUEEGEE_LOGO_CMDS[i], SQUEEGEE_LOGO_CMDS[i + 1]);
			i += 2;
		}
		else if (t == 2) {
			nvgBezierTo(vg, SQUEEGEE_LOGO_CMDS[i], SQUEEGEE_LOGO_CMDS[i + 1],
				SQUEEGEE_LOGO_CMDS[i + 2], SQUEEGEE_LOGO_CMDS[i + 3],
				SQUEEGEE_LOGO_CMDS[i + 4], SQUEEGEE_LOGO_CMDS[i + 5]);
			i += 6;
		}
		else {
			nvgClosePath(vg);
		}
	}
	nvgFillColor(vg, col);
	nvgFill(vg);

	nvgRestore(vg);
}


} // namespace squeegee
