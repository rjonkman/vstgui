// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#include "androidstring.h"

//------------------------------------------------------------------------
namespace VSTGUI {

//------------------------------------------------------------------------
AndroidString::AndroidString (UTF8StringPtr utf8String) : str (utf8String ? utf8String : "") {}

//------------------------------------------------------------------------
void AndroidString::setUTF8String (UTF8StringPtr utf8String)
{
	str = utf8String ? utf8String : "";
}

//------------------------------------------------------------------------
} // VSTGUI