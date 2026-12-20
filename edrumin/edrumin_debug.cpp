// ------------------------------------------------------------------------------
// Debug introspection for the Android harness (Phase A validation).
//
//   edrumin_debug_dump_views(editor) : walks the frame's view tree and logs
//                                       each view (demangled type, rect,
//                                       visibility, mouse state)
//   edrumin_debug_hit_test(editor,x,y): logs the frontmost deep view at a
//                                       logical (frame-point) position
//
// Compiled only into the Android editor library; the desktop builds never
// reference these entry points.
// ------------------------------------------------------------------------------
#include <android/log.h>
#include <cxxabi.h>
#include <cstdlib>
#include <string>

#include "edrumin_editor_api.h"

#include "vstgui/lib/cframe.h"
#include "vstgui/lib/cview.h"
#include "vstgui/lib/cviewcontainer.h"

#define EDRUMIN_DBG_TAG "EDRUMIN-DBG"

namespace {

std::string demangle (const char* name)
{
	int status = 0;
	char* d = abi::__cxa_demangle (name, nullptr, nullptr, &status);
	std::string result = (status == 0 && d) ? std::string (d) : std::string (name);
	std::free (d);
	return result;
}

void dumpView (VSTGUI::CView* v, int depth)
{
	if (!v || depth > 14)
		return;
	const VSTGUI::CRect r = v->getViewSize ();
	__android_log_print (ANDROID_LOG_INFO, EDRUMIN_DBG_TAG,
		"%*s%s rect=(%d,%d %dx%d) vis=%d mouse=%d alpha=%.2f",
		depth * 2, "", demangle (typeid (*v).name ()).c_str (),
		static_cast<int> (r.left), static_cast<int> (r.top),
		static_cast<int> (r.getWidth ()), static_cast<int> (r.getHeight ()),
		static_cast<int> (v->isVisible ()),
		static_cast<int> (v->getMouseEnabled ()), v->getAlphaValue ());
	if (auto* c = dynamic_cast<VSTGUI::CViewContainer*> (v))
	{
		for (uint32_t i = 0; i < c->getNbViews (); ++i)
			dumpView (c->getView (i), depth + 1);
	}
}

} // namespace

extern "C" void edrumin_debug_dump_views (void* editor)
{
	auto* frame = edrumin_get_frame (editor);
	if (!frame)
	{
		__android_log_print (ANDROID_LOG_INFO, EDRUMIN_DBG_TAG, "dump: no frame");
		return;
	}
	const VSTGUI::CRect s = frame->getViewSize ();
	__android_log_print (ANDROID_LOG_INFO, EDRUMIN_DBG_TAG,
		"dump: frame %dx%d top-level views: %d",
		static_cast<int> (s.getWidth ()), static_cast<int> (s.getHeight ()),
		static_cast<int> (frame->getNbViews ()));
	dumpView (frame, 0);
}

extern "C" void edrumin_debug_hit_test (void* editor, float x, float y)
{
	auto* frame = edrumin_get_frame (editor);
	if (!frame)
		return;
	auto* v = frame->getViewAt (VSTGUI::CPoint (x, y),
		VSTGUI::GetViewOptions ().deep ());
	if (!v)
	{
		__android_log_print (ANDROID_LOG_INFO, EDRUMIN_DBG_TAG,
			"hit (%.1f,%.1f) -> none", x, y);
		return;
	}
	const VSTGUI::CRect r = v->getViewSize ();
	__android_log_print (ANDROID_LOG_INFO, EDRUMIN_DBG_TAG,
		"hit (%.1f,%.1f) -> %s rect=(%d,%d %dx%d) vis=%d mouse=%d",
		x, y, demangle (typeid (*v).name ()).c_str (),
		static_cast<int> (r.left), static_cast<int> (r.top),
		static_cast<int> (r.getWidth ()), static_cast<int> (r.getHeight ()),
		static_cast<int> (v->isVisible ()),
		static_cast<int> (v->getMouseEnabled ()));
}