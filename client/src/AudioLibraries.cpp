#include "stdafx.h"

// The implementations of the audio decoders, all of them are public domain:
// https://github.com/mackron/dr_libs, https://github.com/nothings/stb
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "audio/dr_mp3.h"
#include "audio/dr_wav.h"
#include "audio/stb_vorbis.h"
