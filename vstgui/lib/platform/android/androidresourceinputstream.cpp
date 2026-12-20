// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#if defined(__ANDROID__)

#include "androidresourceinputstream.h"

//-----------------------------------------------------------------------------
namespace VSTGUI {

//-----------------------------------------------------------------------------
PlatformResourceInputStreamPtr
AndroidResourceInputStream::create (AAssetManager* assetManager, const std::string& assetName)
{
	if (!assetManager || assetName.empty ())
		return nullptr;
	auto a = AAssetManager_open (assetManager, assetName.c_str (), AASSET_MODE_BUFFER);
	if (!a)
		return nullptr;
	return PlatformResourceInputStreamPtr (new AndroidResourceInputStream (a));
}

//-----------------------------------------------------------------------------
AndroidResourceInputStream::AndroidResourceInputStream (AAsset* a) : asset (a) {}

//-----------------------------------------------------------------------------
AndroidResourceInputStream::~AndroidResourceInputStream () noexcept
{
	if (asset)
		AAsset_close (asset);
}

//-----------------------------------------------------------------------------
uint32_t AndroidResourceInputStream::readRaw (void* buffer, uint32_t size)
{
	ssize_t result = AAsset_read (asset, buffer, size);
	if (result < 0)
		return kStreamIOError;
	return static_cast<uint32_t> (result);
}

//-----------------------------------------------------------------------------
int64_t AndroidResourceInputStream::seek (int64_t pos, SeekMode mode)
{
	int whence;
	switch (mode)
	{
		case SeekMode::Set:
			whence = SEEK_SET;
			break;
		case SeekMode::Current:
			whence = SEEK_CUR;
			break;
		case SeekMode::End:
		default:
			whence = SEEK_END;
			break;
	}
	off64_t result = AAsset_seek (asset, pos, whence);
	if (result < 0)
		return kStreamSeekError;
	return static_cast<int64_t> (result);
}

//-----------------------------------------------------------------------------
int64_t AndroidResourceInputStream::tell ()
{
	off64_t result = AAsset_seek (asset, 0, SEEK_CUR);
	if (result < 0)
		return kStreamSeekError;
	return static_cast<int64_t> (result);
}

//-----------------------------------------------------------------------------
} // VSTGUI

#endif // __ANDROID__