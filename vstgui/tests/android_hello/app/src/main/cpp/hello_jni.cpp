// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

// JNI bridge for the VSTGUI Android Hello World app.
//
// Renders a small VSTGUI scene (gradient background, stroked path, FreeType
// text) through the Cairo backend into an offscreen bitmap and returns it as
// a PNG byte array. Demonstrates the Android platform layer end to end:
// AndroidFactory, Cairo::Context, Cairo::Bitmap and Cairo::Font.

#include <jni.h>

#include "lib/platform/platformfactory.h"
#include "lib/platform/android/androidfactory.h"
#include "lib/coffscreencontext.h"
#include "lib/cbitmap.h"
#include "lib/cfont.h"
#include "lib/cgradient.h"
#include "lib/cgraphicspath.h"

using namespace VSTGUI;

namespace {

//-----------------------------------------------------------------------------
void drawHelloScene (CDrawContext& context, const CPoint& size)
{
	// 1. background: vertical linear gradient
	{
		auto gradient =
			owned (CGradient::create (0.0, 1.0, MakeCColor (24, 28, 48, 255), MakeCColor (96, 44, 96, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addRect (CRect (0, 0, size.x, size.y));
		context.fillLinearGradient (path.get (), *gradient, CPoint (0, 0), CPoint (0, size.y));
	}

	// 2. radial "knob" accent
	const auto center = CPoint (size.x * 0.5, size.y * 0.42);
	const CCoord radius = size.x < size.y ? size.x * 0.22 : size.y * 0.22;
	{
		auto gradient = owned (
			CGradient::create (0.0, 1.0, MakeCColor (255, 210, 60, 255), MakeCColor (200, 30, 30, 255)));
		auto path = owned (context.createGraphicsPath ());
		path->addEllipse (CRect (center.x - radius, center.y - radius, center.x + radius, center.y + radius));
		context.fillRadialGradient (path.get (), *gradient, center, radius);
	}

	// 3. stroked accent ring around the knob
	{
		const CCoord ringRadius = radius * 1.25;
		auto path = owned (context.createGraphicsPath ());
		path->addEllipse (CRect (center.x - ringRadius, center.y - ringRadius,
								 center.x + ringRadius, center.y + ringRadius));
		context.setLineWidth (3.0);
		context.setFrameColor (MakeCColor (255, 255, 255, 200));
		context.drawGraphicsPath (path.get (), CDrawContext::kPathStroked);
	}

	// 4. text via FreeType (font resolved from <resPath>/Fonts/DejaVuSans.ttf)
	{
		auto font = owned (new CFontDesc ("DejaVuSans", size.y * 0.09, 0));
		context.setFont (font.get ());
		context.setFontColor (MakeCColor (255, 255, 255, 255));
		context.drawString ("Hello VSTGUI!", CRect (0, size.y * 0.08, size.x, size.y * 0.24), kCenterText);

		auto smallFont = owned (new CFontDesc ("DejaVuSans", size.y * 0.045, 0));
		context.setFont (smallFont.get ());
		context.setFontColor (MakeCColor (220, 220, 235, 255));
		context.drawString ("rendered by the Cairo backend on Android",
							CRect (0, size.y * 0.8, size.x, size.y * 0.92), kCenterText);
	}
}

} // namespace

//-----------------------------------------------------------------------------
extern "C"
{

JNIEXPORT void JNICALL
Java_com_steinberg_vstguihello_MainActivity_nativeInit (JNIEnv* env, jclass, jstring resourcePath)
{
	// Create the platform factory once (the JNI host owns initialization).
	static bool initialized = false;
	if (!initialized)
	{
		initPlatform (nullptr);
		initialized = true;
	}

	const char* path = env->GetStringUTFChars (resourcePath, nullptr);
	if (auto factory = getPlatformFactory ().asAndroidFactory ())
		factory->setResourcePath (path);
	env->ReleaseStringUTFChars (resourcePath, path);
}

JNIEXPORT jbyteArray JNICALL
Java_com_steinberg_vstguihello_MainActivity_nativeRenderHello (JNIEnv* env, jclass,
															   jint width, jint height, jfloat scaleFactor)
{
	auto& factory = getPlatformFactory ();
	auto offscreen = factory.createOffscreenContext (CPoint (width, height), (double)scaleFactor);
	if (!offscreen)
		return nullptr;

	CDrawContext& context = *offscreen;
	context.beginDraw ();
	drawHelloScene (context, CPoint (width, height));
	context.endDraw ();

	auto platformBitmap = offscreen->getBitmap ()->getPlatformBitmap ();
	if (!platformBitmap)
		return nullptr;

	auto png = factory.createBitmapMemoryPNGRepresentation (platformBitmap);
	if (png.empty ())
		return nullptr;

	jbyteArray result = env->NewByteArray (static_cast<jsize> (png.size ()));
	if (result)
		env->SetByteArrayRegion (result, 0, static_cast<jsize> (png.size ()),
								 reinterpret_cast<const jbyte*> (png.data ()));
	return result;
}

} // extern "C"