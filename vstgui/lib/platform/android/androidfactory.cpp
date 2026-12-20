// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#ifndef _GNU_SOURCE
#define _GNU_SOURCE // required for dlinfo (RTLD_DI_LINKMAP)
#endif
#include "../linux/cairobitmap.h"
#include "../../cresourcedescription.h"
#include "../linux/cairogradient.h"
#include "../linux/cairocontext.h"
#include "androidtimer.h"
#include "androidframe.h"
#include "../../cframe.h"
#include "../iplatformframecallback.h"
#include "../common/fileresourceinputstream.h"
#include "../iplatformresourceinputstream.h"
#if defined(__ANDROID__)
#include "androidresourceinputstream.h"
#endif
#include "androidstring.h"
#include "androidfont.h"
#include "androidfactory.h"
#include <list>
#include <memory>
#include <chrono>
#include <dlfcn.h>
#include <link.h>

//-----------------------------------------------------------------------------
namespace VSTGUI {

//-----------------------------------------------------------------------------
struct AndroidFactory::Impl
{
	std::string resPath;
#if defined(__ANDROID__)
	void* assetManager = nullptr;
#endif

	void setupResPath (void* handle)
	{
#if !defined(__ANDROID__)
		// Infer resource path from the shared library location. On Android the
		// host layer sets the resource path explicitly via setResourcePath ()
		// and reads resources through the AAssetManager instead.
		if (handle && resPath.empty ())
		{
			struct link_map* map;
			if (dlinfo (handle, RTLD_DI_LINKMAP, &map) == 0)
			{
				auto path = std::string (map->l_name);
				for (int i = 0; i < 3; i++)
				{
					int delPos = path.find_last_of ('/');
					if (delPos == -1)
					{
						fprintf (stderr, "Could not determine bundle location.\n");
						return; // unexpected
					}
					path.erase (delPos, path.length () - delPos);
				}
				auto rp = realpath (path.data (), nullptr);
				path = rp;
				free (rp);
				path += "/Contents/Resources/";
				std::swap (resPath, path);
			}
		}
#endif
	}
};

//-----------------------------------------------------------------------------
AndroidFactory::AndroidFactory (void* soHandle)
{
	impl = std::unique_ptr<Impl> (new Impl);
	impl->setupResPath (soHandle);
}

//-----------------------------------------------------------------------------
void AndroidFactory::setResourcePath (const std::string& path) const noexcept
{
	impl->resPath = path;
}

//-----------------------------------------------------------------------------
std::string AndroidFactory::getResourcePath () const noexcept
{
	return impl->resPath;
}

//-----------------------------------------------------------------------------
uint64_t AndroidFactory::getTicks () const noexcept
{
	using namespace std::chrono;
	return duration_cast<milliseconds> (steady_clock::now ().time_since_epoch ()).count ();
}

//-----------------------------------------------------------------------------
PlatformFramePtr AndroidFactory::createFrame (IPlatformFrameCallback* frameCallback, const CRect&,
													  void*, PlatformType,
													  IPlatformFrameConfig*) const noexcept
{
	auto cFrame = dynamic_cast<CFrame*> (frameCallback);
	vstgui_assert (cFrame);
	if (!cFrame)
		return {};
	return makeOwned<AndroidFrame> (cFrame);
}

//-----------------------------------------------------------------------------
PlatformFontPtr AndroidFactory::createFont (const UTF8String& name, const CCoord& size,
										  const int32_t& style) const noexcept
{
	return makeOwned<AndroidFont> (name, size, style);
}

//-----------------------------------------------------------------------------
bool AndroidFactory::getAllFontFamilies (const FontFamilyCallback& callback) const noexcept
{
	return AndroidFont::getAllFamilies (callback);
}

//-----------------------------------------------------------------------------
PlatformBitmapPtr AndroidFactory::createBitmap (const CPoint& size) const noexcept
{
	return makeOwned<Cairo::Bitmap> (size);
}

//-----------------------------------------------------------------------------
PlatformBitmapPtr AndroidFactory::createBitmap (const CResourceDescription& desc) const noexcept
{
#if defined(__ANDROID__)
	// Try loading from the APK assets/ directory first (no unpacking needed)
	if (auto am = static_cast<AAssetManager*> (impl->assetManager))
	{
		std::vector<uint8_t> buffer;
		std::string assetName;
		if (desc.type == CResourceDescription::kIntegerType)
		{
			char filename[64];
			snprintf (filename, sizeof (filename), "bmp%05d.png", (int32_t)desc.u.id);
			assetName = filename;
		}
		else
			assetName = desc.u.name;
		if (loadAssetToMemory (assetName, buffer) && !buffer.empty ())
		{
			if (auto bitmap = makeOwned<Cairo::Bitmap> ())
			{
				if (bitmap->load (buffer.data (), buffer.size ()))
					return bitmap;
			}
		}
	}
#endif
	// Fallback: file-based loading via the resource path
	auto path = resolveResourcePath (desc);
	if (path.empty ())
		return nullptr;
	if (auto bitmap = makeOwned<Cairo::Bitmap> ())
	{
		if (bitmap->load (path.c_str ()))
			return bitmap;
	}
	return nullptr;
}

//-----------------------------------------------------------------------------
PlatformBitmapPtr AndroidFactory::createBitmapFromPath (UTF8StringPtr absolutePath) const noexcept
{
	return Cairo::Bitmap::create (absolutePath);
}

//-----------------------------------------------------------------------------
PlatformBitmapPtr AndroidFactory::createBitmapFromMemory (const void* ptr,
														uint32_t memSize) const noexcept
{
	return Cairo::Bitmap::create (ptr, memSize);
}

//-----------------------------------------------------------------------------
PNGBitmapBuffer AndroidFactory::createBitmapMemoryPNGRepresentation (
	const PlatformBitmapPtr& bitmap) const noexcept
{
	if (auto cairoBitmap = dynamic_cast<Cairo::Bitmap*> (bitmap.get ()))
	{
		return cairoBitmap->createMemoryPNGRepresentation ();
	}
	return {};
}

//-----------------------------------------------------------------------------
PlatformResourceInputStreamPtr
	AndroidFactory::createResourceInputStream (const CResourceDescription& desc) const noexcept
{
	if (desc.type == CResourceDescription::kIntegerType)
		return {};
#if defined(__ANDROID__)
	// Prefer direct AAssetManager access when the host has provided one;
	// this avoids the need to unpack assets to internal storage.
	if (auto am = static_cast<AAssetManager*> (impl->assetManager))
	{
		auto stream = AndroidResourceInputStream::create (am, desc.u.name);
		if (stream)
			return stream;
	}
#endif
	// Fallback: file-based access via the resource path (set by the host)
	auto path = impl->resPath;
	path += desc.u.name;
	return FileResourceInputStream::create (path);
}

//-----------------------------------------------------------------------------
PlatformStringPtr AndroidFactory::createString (UTF8StringPtr utf8String) const noexcept
{
	return makeOwned<AndroidString> (utf8String);
}

//-----------------------------------------------------------------------------
PlatformTimerPtr AndroidFactory::createTimer (IPlatformTimerCallback* callback) const noexcept
{
	return makeOwned<AndroidTimer> (callback);
}

//-----------------------------------------------------------------------------
// Desktop-only features stubbed for Android (Phase 4).
//
// The following IPlatformFactory methods have no Android implementation yet:
//   - setClipboard/getClipboard: Android clipboard requires JNI calls to
//     android.content.ClipboardManager. Currently returns false/nullptr,
//     so CClipboard operations degrade gracefully (no crash).
//   - createFileSelector: Android file picking requires JNI calls to
//     Intent.ACTION_OPEN_DOCUMENT. Currently returns nullptr, so CFileSelector
//     degrades gracefully (no-op).
//   - doDrag: Native drag & drop requires JNI calls to android.view.DragEvent.
//     Currently returns false, so CDropSource degrades gracefully (no-op).
//   - setMouseCursor/showTooltip: Not applicable on touch-only devices.
//     Currently no-op.
//-----------------------------------------------------------------------------
bool AndroidFactory::setClipboard (const DataPackagePtr& data) const noexcept
{
	return false; // Android clipboard requires JNI (android.content.ClipboardManager)
}

//-----------------------------------------------------------------------------
auto AndroidFactory::getClipboard () const noexcept -> DataPackagePtr
{
	return {}; // Android clipboard requires JNI (android.content.ClipboardManager)
}

//------------------------------------------------------------------------
auto AndroidFactory::createOffscreenContext (const CPoint& size, double scaleFactor) const noexcept
	-> COffscreenContextPtr
{
	auto bitmap = new Cairo::Bitmap (size * scaleFactor);
	bitmap->setScaleFactor (scaleFactor);
	auto context = owned (new Cairo::Context (bitmap));
	bitmap->forget ();
	if (context->valid ())
		return context;
	return nullptr;
}

//-----------------------------------------------------------------------------
PlatformGradientPtr AndroidFactory::createGradient () const noexcept
{
	return std::make_unique<Cairo::Gradient> ();
}

//-----------------------------------------------------------------------------
PlatformFileSelectorPtr AndroidFactory::createFileSelector (PlatformFileSelectorStyle,
																IPlatformFrame*) const noexcept
{
	return {}; // Android file picker requires JNI (Intent.ACTION_OPEN_DOCUMENT)
}

//-----------------------------------------------------------------------------
#if defined(__ANDROID__)
void AndroidFactory::setAssetManager (void* assetManager) const
{
	impl->assetManager = assetManager;
}

//-----------------------------------------------------------------------------
void* AndroidFactory::getAssetManager () const
{
	return impl->assetManager;
}

//-----------------------------------------------------------------------------
bool AndroidFactory::loadAssetToMemory (const std::string& assetName,
										 std::vector<uint8_t>& buffer) const
{
	buffer.clear ();
	auto am = static_cast<AAssetManager*> (impl->assetManager);
	if (!am || assetName.empty ())
		return false;
	auto a = AAssetManager_open (am, assetName.c_str (), AASSET_MODE_BUFFER);
	if (!a)
		return false;
	auto len = AAsset_getLength (a);
	if (len <= 0)
	{
		AAsset_close (a);
		return false;
	}
	buffer.resize (static_cast<size_t> (len));
	auto read = AAsset_read (a, buffer.data (), static_cast<size_t> (len));
	AAsset_close (a);
	if (read <= 0)
	{
		buffer.clear ();
		return false;
	}
	return true;
}
#endif

//-----------------------------------------------------------------------------
std::string AndroidFactory::resolveFontPath (const UTF8String& family) const
{
	if (family.empty ())
		return {};
	auto base = impl->resPath;
	if (base.empty ())
		return {};
	if (base.back () != '/')
		base += '/';
	auto dir = base + "Fonts/";
	for (const char* ext : {".ttf", ".otf", ".TTF", ".OTF"})
	{
		auto path = dir + family.getString () + ext;
		if (FILE* f = fopen (path.c_str (), "rb"))
		{
			fclose (f);
			return path;
		}
	}
	return {};
}

//-----------------------------------------------------------------------------
std::string AndroidFactory::resolveResourcePath (const CResourceDescription& desc) const
{
	auto base = impl->resPath;
	if (base.empty ())
		return {};
	if (base.back () != '/')
		base += '/';
	if (desc.type == CResourceDescription::kIntegerType)
	{
		char filename[64];
		snprintf (filename, sizeof (filename), "bmp%05d.png", (int32_t)desc.u.id);
		return base + filename;
	}
	return base + desc.u.name;
}

//-----------------------------------------------------------------------------
} // VSTGUI