// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../iplatformfont.h"
#include "../platformfactory.h"
#include <memory>

//------------------------------------------------------------------------
namespace VSTGUI {

//------------------------------------------------------------------------
//! @brief FreeType based font for Android (replaces the Pango based Cairo::Font)
//!
//! Uses FreeType directly with a shared static library instance that loads faces
//! from the factory resource path. Shaping/bidi (which Pango provides on Linux)
//! is not supported here; text is drawn glyph by glyph in logical order.
//-----------------------------------------------------------------------------
class AndroidFont
: public IPlatformFont
, public IFontPainter
{
public:
	AndroidFont (UTF8StringPtr name, const CCoord& size, const int32_t& style);
	~AndroidFont ();

	bool valid () const;

	double getAscent () const override;
	double getDescent () const override;
	double getLeading () const override;
	double getCapHeight () const override;
	const IFontPainter* getPainter () const override;

	void drawString (CDrawContext* context, IPlatformString* string, const CPoint& p,
					 bool antialias = true) const override;
	CCoord getStringWidth (CDrawContext* context, IPlatformString* string,
						   bool antialias = true) const override;

	//! @brief Enumerate all families found in the factory resource path "Fonts/" directory.
	static bool getAllFamilies (const FontFamilyCallback& callback);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

//------------------------------------------------------------------------
} // VSTGUI