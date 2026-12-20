// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#include "../../cdrawcontext.h"
#include "../../cfont.h"
#include "../../cstring.h"
#include "../linux/cairocontext.h"
#include "androidfont.h"
#include "androidstring.h"
#include "androidfactory.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cairo-ft.h>
#include <set>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/asset_manager.h>
#endif

//------------------------------------------------------------------------
namespace VSTGUI {

//------------------------------------------------------------------------
namespace {

//------------------------------------------------------------------------
struct FontLibrary
{
	FontLibrary ()
	{
		if (FT_Init_FreeType (&lib) != 0)
		{
			lib = nullptr;
			return;
		}
#if defined(__ANDROID__)
		if (auto am = static_cast<AAssetManager*> (getPlatformFactory ().asAndroidFactory ()->getAssetManager ()))
			scanAssets (am);
#endif
	}

	~FontLibrary ()
	{
		if (lib)
			FT_Done_FreeType (lib);
	}

#if defined(__ANDROID__)
	void scanAssets (AAssetManager* am)
	{
		// Try both casings since Android asset paths are case-sensitive;
		// Gradle projects typically use "Fonts" (capital F) but be robust.
		for (const char* dir : {"Fonts", "fonts"})
		{
			AAssetDir* assetDir = AAssetManager_openDir (am, dir);
			if (!assetDir)
				continue;
			const char* name;
			while ((name = AAssetDir_getNextFileName (assetDir)) != nullptr)
			{
				auto path = std::string (dir) + "/" + name;
				if (path.size () < 5)
					continue;
				auto ext = path.substr (path.size () - 4);
				if (ext != ".ttf" && ext != ".otf")
					continue;
				if (auto asset = AAssetManager_open (am, path.c_str (), AASSET_MODE_BUFFER))
				{
					FT_Face face;
					if (FT_New_Memory_Face (lib,
											reinterpret_cast<const FT_Byte*> (AAsset_getBuffer (asset)),
											AAsset_getLength (asset), 0, &face) == 0)
					{
						if (face->family_name)
							families.insert (face->family_name);
						FT_Done_Face (face);
					}
					AAsset_close (asset);
				}
			}
			AAssetDir_close (assetDir);
		}
	}

	/** Try to load a font face from the APK assets/ directory by font name.
	 *  Tries "Fonts/<name>.ttf", "Fonts/<name>.otf", "fonts/<name>.ttf",
	 *  "fonts/<name>.otf" in order. Returns nullptr if not found.
	 */
	FT_Face loadFaceFromAsset (const std::string& name, AAssetManager* am)
	{
		if (!am || name.empty ())
			return nullptr;
		for (const char* dir : {"Fonts", "fonts"})
		{
			for (const char* ext : {".ttf", ".otf"})
			{
				auto assetPath = std::string (dir) + "/" + name + ext;
				auto asset = AAssetManager_open (am, assetPath.c_str (), AASSET_MODE_BUFFER);
				if (!asset)
					continue;
				FT_Face face = nullptr;
				if (FT_New_Memory_Face (lib,
										reinterpret_cast<const FT_Byte*> (AAsset_getBuffer (asset)),
										AAsset_getLength (asset), 0, &face) == 0)
				{
					AAsset_close (asset);
					return face; // caller must call FT_Done_Face
				}
				AAsset_close (asset);
			}
		}
		return nullptr;
	}
#endif

	FT_Library lib = nullptr;
	std::set<std::string> families;
};

//------------------------------------------------------------------------
FontLibrary& fontLibrary ()
{
	static FontLibrary lib;
	return lib;
}

//------------------------------------------------------------------------
std::vector<uint32_t> utf8Sequence (UTF8StringPtr utf8)
{
	std::vector<uint32_t> result;
	if (!utf8)
		return result;
	auto p = reinterpret_cast<const uint8_t*> (utf8);
	while (*p)
	{
		uint32_t c;
		if ((*p & 0x80) == 0)
		{
			c = *p;
			++p;
		}
		else if ((*p & 0xE0) == 0xC0 && p[1])
		{
			c = ((*p & 0x1F) << 6) | (p[1] & 0x3F);
			p += 2;
		}
		else if ((*p & 0xF0) == 0xE0 && p[1] && p[2])
		{
			c = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
			p += 3;
		}
		else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3])
		{
			c = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
			p += 4;
		}
		else
		{
			++p;
			continue;
		}
		result.push_back (c);
	}
	return result;
}

//------------------------------------------------------------------------
} // anonymous
//------------------------------------------------------------------------
struct AndroidFont::Impl
{
	FT_Face face = nullptr;
	cairo_font_face_t* faceHandle = nullptr;
	CCoord size = 0;
	int32_t style = 0;
	double ascent = -1;
	double descent = -1;
	double leading = -1;
	double capHeight = -1;
};

//------------------------------------------------------------------------
AndroidFont::AndroidFont (UTF8StringPtr name, const CCoord& size, const int32_t& style)
{
	impl = std::unique_ptr<Impl> (new Impl);
	impl->size = size;
	impl->style = style;

	auto& lib = fontLibrary ();
	if (!lib.lib)
		return;

	// 1. Try file-based font resolution (via AndroidFactory::resolveFontPath)
	std::string path;
	if (auto factory = getPlatformFactory ().asAndroidFactory ())
		path = factory->resolveFontPath (name);

	if (!path.empty ())
	{
		if (FT_New_Face (lib.lib, path.c_str (), 0, &impl->face) != 0)
			return;
	}
#if defined(__ANDROID__)
	else
	{
		// 2. Fallback: load font face directly from the APK assets/ directory
		//    via FreeType's memory API (FT_New_Memory_Face). This avoids the
		//    need to unpack font files to internal storage.
		if (auto factory = getPlatformFactory ().asAndroidFactory ())
		{
			if (auto am = static_cast<AAssetManager*> (factory->getAssetManager ()))
			{
				impl->face = lib.loadFaceFromAsset (name ? name : "", am);
				if (!impl->face)
					return;
			}
			else
				return;
		}
		else
			return;
	}
#else
	else
		return;
#endif

	FT_Select_Charmap (impl->face, FT_ENCODING_UNICODE);
	impl->faceHandle = cairo_ft_font_face_create_for_ft_face (impl->face, 0);

	FT_Set_Pixel_Sizes (impl->face, 0, static_cast<FT_UInt> (size));

	if (impl->face->units_per_EM > 0)
	{
		auto scale = static_cast<double> (size) / impl->face->units_per_EM;
		impl->ascent = impl->face->ascender * scale;
		impl->descent = -impl->face->descender * scale;
		impl->leading = impl->face->height * scale - impl->ascent - impl->descent;
		if (impl->leading < 0)
			impl->leading = 0;
	}

	if (FT_Load_Char (impl->face, 'H', FT_LOAD_DEFAULT) == 0)
		impl->capHeight = impl->face->glyph->metrics.horiBearingY / 64.;
}

//------------------------------------------------------------------------
AndroidFont::~AndroidFont ()
{
	if (impl)
	{
		if (impl->faceHandle)
			cairo_font_face_destroy (impl->faceHandle);
		if (impl->face)
			FT_Done_Face (impl->face);
	}
}

//------------------------------------------------------------------------
bool AndroidFont::valid () const
{
	return impl && impl->face != nullptr && impl->faceHandle != nullptr;
}

//------------------------------------------------------------------------
double AndroidFont::getAscent () const { return impl ? impl->ascent : -1.; }
double AndroidFont::getDescent () const { return impl ? impl->descent : -1.; }
double AndroidFont::getLeading () const { return impl ? impl->leading : -1.; }
double AndroidFont::getCapHeight () const { return impl ? impl->capHeight : -1.; }

//------------------------------------------------------------------------
const IFontPainter* AndroidFont::getPainter () const
{
	return valid () ? this : nullptr;
}

//------------------------------------------------------------------------
void AndroidFont::drawString (CDrawContext* context, IPlatformString* string, const CPoint& p,
							  bool antialias) const
{
	if (!valid () || !string)
		return;
	auto androidString = dynamic_cast<AndroidString*> (string);
	if (!androidString)
		return;
	auto text = androidString->get ().c_str ();
	if (!text || !*text)
		return;

	if (auto cairoContext = dynamic_cast<Cairo::Context*> (context))
	{
		if (auto cd = Cairo::DrawBlock::begin (*cairoContext))
		{
			const auto& cr = cairoContext->getCairo ();
			auto color = cairoContext->getFontColor ();
			auto alpha = color.normAlpha<double> () * cairoContext->getGlobalAlpha ();
			cairo_set_source_rgba (cr, color.normRed<double> (), color.normGreen<double> (),
								   color.normBlue<double> (), alpha);
			cairo_set_antialias (cr, antialias ? CAIRO_ANTIALIAS_BEST : CAIRO_ANTIALIAS_NONE);
			cairo_set_font_face (cr, impl->faceHandle);
			cairo_set_font_size (cr, impl->size);
			cairo_move_to (cr, p.x, p.y);
			cairo_show_text (cr, text);
		}
	}
}

//------------------------------------------------------------------------
CCoord AndroidFont::getStringWidth (CDrawContext* context, IPlatformString* string,
									bool antialias) const
{
	if (!valid () || !string)
		return 0.;
	auto androidString = dynamic_cast<AndroidString*> (string);
	if (!androidString)
		return 0.;
	auto text = androidString->get ().c_str ();
	if (!text || !*text)
		return 0.;

	if (auto cairoContext = dynamic_cast<Cairo::Context*> (context))
	{
		if (auto cd = Cairo::DrawBlock::begin (*cairoContext))
		{
			const auto& cr = cairoContext->getCairo ();
			cairo_set_font_face (cr, impl->faceHandle);
			cairo_set_font_size (cr, impl->size);
			cairo_text_extents_t extents;
			cairo_text_extents (cr, text, &extents);
			return extents.x_advance;
		}
	}
	return 0.;
}

//------------------------------------------------------------------------
bool AndroidFont::getAllFamilies (const FontFamilyCallback& callback)
{
	for (const auto& family : fontLibrary ().families)
		if (!callback (family))
			break;
	return true;
}

//------------------------------------------------------------------------
} // VSTGUI
