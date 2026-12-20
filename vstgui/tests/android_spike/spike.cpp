// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

// Offscreen rendering spike for the Android port (Phase 0 validation).
//
// Renders linear/radial gradients, graphics paths, text and an optional
// bitmap into a COffscreenContext and writes the result to a PNG file.
// Only platform independent APIs are used (IPlatformFactory,
// COffscreenContext, CDrawContext), so the exact same program validates
// the Cairo backend on the host (Linux) and, once the Android platform
// layer exists, on device.
//
// Usage: android_spike <output.png> [bitmap-to-draw.png]

#include "lib/platform/platformfactory.h"
#include "lib/coffscreencontext.h"
#include "lib/cbitmap.h"
#include "lib/cfont.h"
#include "lib/cgradient.h"
#include "lib/cgraphicspath.h"
#include <fstream>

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