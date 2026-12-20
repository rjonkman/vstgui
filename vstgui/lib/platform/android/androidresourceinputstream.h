// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../iplatformresourceinputstream.h"
#include <string>

#if defined(__ANDROID__)
#include <android/asset_manager.h>

//-----------------------------------------------------------------------------
namespace VSTGUI {

//-----------------------------------------------------------------------------
//! @brief AAssetManager-backed resource input stream for Android.
//!
//! Reads resources directly from the APK's assets/ directory via the NDK
//! AAsset API, without requiring unpacking to internal storage. This is the
//! preferred path when the host has set an AAssetManager on the AndroidFactory;
//! otherwise the factory falls back to FileResourceInputStream.
//!
//! Asset names are relative to the assets/ root (e.g. "Fonts/DejaVuSans.ttf",
//! "bitmaps/knob.png"). Use forward slashes; Android asset paths are not
//! OS-dependent.
//-----------------------------------------------------------------------------
class AndroidResourceInputStream : public IPlatformResourceInputStream
{
public:
	/** Create a stream for the named asset.
	 *  @param assetManager  the AAssetManager obtained from the host (JNI layer)
	 *  @param assetName     path relative to assets/ (e.g. "Fonts/DejaVuSans.ttf")
	 *  @return stream or nullptr if the asset could not be opened
	 */
	static PlatformResourceInputStreamPtr create (AAssetManager* assetManager,
												  const std::string& assetName);

	~AndroidResourceInputStream () noexcept override;

	uint32_t readRaw (void* buffer, uint32_t size) override;
	int64_t seek (int64_t pos, SeekMode mode) override;
	int64_t tell () override;

private:
	AndroidResourceInputStream (AAsset* asset);

	AAsset* asset;
};

//-----------------------------------------------------------------------------
} // VSTGUI

#endif // __ANDROID__