// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

// Offscreen rendering spike for the Android port (Phase 0 validation +
// Phase 4 regression tests).
//
// Renders linear/radial gradients, graphics paths, text, matrix transforms
// and an optional bitmap into a COffscreenContext and writes the result to
// a PNG file. Only platform independent APIs are used (IPlatformFactory,
// COffscreenContext, CDrawContext), so the exact same program validates
// the Cairo backend on the host (Linux) and, once the Android platform
// layer exists, on device.
//
// Regression coverage (fork's custom fixes):
//   - fillRadialGradient with CPoint radius (elliptical) overload
//   - fillLinearGradient with CGraphicsTransform
//   - Cairo::Path addEllipse fix (stroked ellipse)
//   - Matrix transformation via CDrawContext::Transform
//
// Usage: android_spike <output.png> [bitmap-to-draw.png]

#include "lib/platform/platformfactory.h"
#include "lib/coffscreencontext.h"
#include "lib/cbitmap.h"
#include "lib/cfont.h"
#include "lib/cgradient.h"
#include "lib/cgraphicspath.h"
#include "lib/cgraphicstransform.h"
#include <fstream>
#include <cmath>

using namespace VSTGUI;

namespace {

//-----------------------------------------------------------------------------
bool savePlatformBitmapPNG (const PlatformBitmapPtr& platformBitmap, const std::string& path)
{
	auto buffer = getPlatformFactory ().createBitmapMemoryPNGRepresentation (platformBitmap);
	if (buffer.empty ())
		return false;
	std::ofstream file (path, std::ios::binary | std::ios::trunc);
	if (!file)
		return false;
	file.write (reinterpret_cast<const char*> (buffer.data ()),
		static_cast<std::streamsize> (buffer.size ()));
	return file.good ();
}

//-----------------------------------------------------------------------------
void drawTestPattern (CDrawContext& context)
{
	// 1. background: vertical linear gradient (exercises the fork's
	//    fillLinearGradient implementation in cairocontext.cpp)
	{
		auto gradient =
			owned (CGradient::create (0.0, 1.0, MakeCColor (24, 28, 48, 255), MakeCColor (96, 44, 96, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addRect (CRect (0, 0, 600, 400));
		context.fillLinearGradient (path.get (), *gradient, CPoint (0, 0), CPoint (0, 400));
	}

	// 2. radial gradient (exercises the fork's fillRadialGradient)
	{
		auto gradient = owned (
			CGradient::create (0.0, 1.0, MakeCColor (255, 210, 60, 255), MakeCColor (200, 30, 30, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addEllipse (CRect (360, 30, 560, 230));
		context.fillRadialGradient (path.get (), *gradient, CPoint (460, 130), 100);
	}

	// 3. stroked graphics path with ellipse + rect (exercises the fork's
	//    Cairo::Path addEllipse fix); strokes use the frame color
	{
		auto path = owned (context.createGraphicsPath ());
		path->addEllipse (CRect (40, 40, 240, 200));
		path->addRect (CRect (150, 130, 330, 270));
		context.setLineWidth (5.0);
		context.setFrameColor (MakeCColor (255, 255, 255, 255));
		context.drawGraphicsPath (path.get (), CDrawContext::kPathStroked);
	}

	// 4. text (exercises Cairo::Font + platform string)
	{
		auto font = owned (new CFontDesc ("Arial", 22.0, 0));
		context.setFont (font.get ());
		context.setFontColor (MakeCColor (255, 255, 255, 255));
		context.drawString ("VSTGUI Android port spike", CRect (10, 8, 590, 36), kLeftText);
		context.drawString ("gradients - paths - text", CRect (10, 364, 590, 392), kLeftText);
	}

	// 5. REGRESSION: fillRadialGradient with CPoint radius (elliptical) -
	//    this is the fork's added overload (cdrawcontext.h line 226). The
	//    Cairo::Context implementation uses cairo_pattern_add_color_stop +
	//    cairo_matrix_scale to produce an elliptical gradient.
	{
		auto gradient = owned (
			CGradient::create (0.0, 1.0, MakeCColor (60, 255, 210, 255), MakeCColor (30, 30, 200, 255)));
		auto path = owned (context.createGraphicsPath ());
		// ellipse clip path: 140x80 centered at (200, 310)
		path->addEllipse (CRect (130, 270, 270, 350));
		// elliptical radial gradient: CPoint radius (rx=70, ry=40)
		context.fillRadialGradient (path.get (), *gradient, CPoint (200, 310), CPoint (70, 40));
	}

	// 6. REGRESSION: fillLinearGradient with CGraphicsTransform -
	//    exercises the fork's matrix handling in the Cairo gradient path.
	//    A rotated linear gradient from (0,0) to (0,200) applied at 30 degrees.
	{
		auto gradient = owned (
			CGradient::create (0.0, 1.0, MakeCColor (255, 160, 60, 255), MakeCColor (60, 60, 255, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addRect (CRect (300, 260, 580, 380));
		// rotation transform: 30 degrees around the gradient start point
		CGraphicsTransform transform;
		transform.translate (300, 260);
		transform.rotate (30.0);
		transform.translate (-300, -260);
		context.fillLinearGradient (path.get (), *gradient, CPoint (300, 260), CPoint (300, 380),
									false, &transform);
	}

	// 7. REGRESSION: CDrawContext::Transform stack object -
	//    exercises the fork's matrix push/pop in Cairo::Context. Draws a
	//    filled rectangle under a combined scale + rotation transform.
	{
		CGraphicsTransform transform;
		transform.translate (450, 100);
		transform.scale (0.8, 0.5);
		transform.rotate (15.0);
		CDrawContext::Transform scopedTransform (context, transform);
		context.setFillColor (MakeCColor (100, 200, 100, 200));
		context.drawRect (CRect (-40, -40, 40, 40), kDrawFilled);
		context.setFrameColor (MakeCColor (255, 255, 255, 255));
		context.setLineWidth (2.0);
		context.drawRect (CRect (-40, -40, 40, 40), kDrawStroked);
	}

	// 8. REGRESSION: fillRadialGradient (CCoord radius) with CGraphicsTransform -
	//    exercises the fork's combined gradient + matrix path.
	{
		auto gradient = owned (
			CGradient::create (0.0, 1.0, MakeCColor (255, 255, 100, 255), MakeCColor (100, 30, 200, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addEllipse (CRect (100, 130, 260, 250));
		CGraphicsTransform transform;
		transform.translate (180, 190);
		transform.scale (1.2, 0.8);
		transform.translate (-180, -190);
		context.fillRadialGradient (path.get (), *gradient, CPoint (180, 190), 80,
									CPoint (0, 0), false, &transform);
	}
}

//-----------------------------------------------------------------------------
} // namespace

//-----------------------------------------------------------------------------
int main (int argc, char* argv[])
{
	if (argc < 2)
	{
		fprintf (stderr, "Usage: android_spike <output.png> [bitmap.png]\n");
		return 1;
	}

	initPlatform (nullptr);

	const CPoint size (600, 400);
	const double scaleFactor = 2.0;
	auto offscreen = COffscreenContext::create (size, scaleFactor);
	if (!offscreen)
	{
		fprintf (stderr, "ERROR: could not create offscreen context\n");
		exitPlatform ();
		return 1;
	}

	CDrawContext& context = *offscreen;
	context.beginDraw ();
	drawTestPattern (context);

	// 5. optional bitmap (exercises Cairo::Bitmap image decoding)
	if (argc > 2)
	{
		if (auto platformBitmap = getPlatformFactory ().createBitmapFromPath (argv[2]))
		{
			CBitmap bitmap (platformBitmap);
			context.drawBitmap (&bitmap, CRect (420, 260, 580, 380));
		}
		else
			fprintf (stderr, "WARN: could not load bitmap '%s'\n", argv[2]);
	}

	context.endDraw ();

	auto platformBitmap = offscreen->getBitmap ()->getPlatformBitmap ();
	if (!platformBitmap || !savePlatformBitmapPNG (platformBitmap, argv[1]))
	{
		fprintf (stderr, "ERROR: failed to save PNG\n");
		exitPlatform ();
		return 1;
	}

	printf ("OK: wrote %s (%dx%d @%.1fx)\n", argv[1], static_cast<int> (size.x),
		static_cast<int> (size.y), scaleFactor);
	exitPlatform ();
	return 0;
}