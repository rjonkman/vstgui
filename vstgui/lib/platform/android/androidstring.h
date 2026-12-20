// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../../vstguibase.h"
#include "../iplatformstring.h"
#include <string>

//------------------------------------------------------------------------
namespace VSTGUI {

//------------------------------------------------------------------------
//! @brief UTF-8 string object for Android (UTF-8 native)
//-----------------------------------------------------------------------------
class AndroidString : public IPlatformString
{
public:
	AndroidString (UTF8StringPtr utf8String = nullptr);
	void setUTF8String (UTF8StringPtr utf8String) override;

	const std::string& get () const { return str; }
private:
	std::string str;
};

//------------------------------------------------------------------------
} // VSTGUI