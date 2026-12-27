#include "stdafx.h"
#include "CRadioProgram.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#define DR_MP3_NO_STDIO
#define DR_WAV_NO_STDIO
#define STB_VORBIS_HEADER_ONLY
#include "audio/dr_mp3.h"
#include "audio/dr_wav.h"
#include "audio/stb_vorbis.h"

static constexpr int SEEK_POINTS_PER_HOUR = 1800;
static constexpr int MAX_SEEK_POINTS = 20000;
static constexpr uint32_t MIN_RATE = 8000;
static constexpr uint32_t MAX_RATE = 48000;

static FILE* OpenForReading(const std::wstring& path)
{
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return fopen(std::string(path.begin(), path.end()).c_str(), "rb");
#endif
}

struct CRadioFile::SDecoders
{
    FILE* pFile = nullptr;
    uint32_t rate = 0;
    uint32_t channels = 0;

    drmp3 mp3{};
    bool isMp3 = false;
    drwav wav{};
    bool isWav = false;
    stb_vorbis* pVorbis = nullptr;

    std::vector<int16_t> buffer;  // if it isn't stereo
};

static size_t ReadFile_Callback(void* pUser, void* pOut, size_t size)
{ return fread(pOut, 1, size, static_cast<FILE*>(pUser)); }

static drmp3_bool32 SeekMp3_Callback(void* pUser, int offset, drmp3_seek_origin origin)
{
    int from = origin == DRMP3_SEEK_SET ? SEEK_SET : (origin == DRMP3_SEEK_CUR ? SEEK_CUR : SEEK_END);
    return fseek(static_cast<FILE*>(pUser), offset, from) == 0;
}

static drmp3_bool32 TellMp3_Callback(void* pUser, drmp3_int64* pCursor)
{
    *pCursor = ftell(static_cast<FILE*>(pUser));
    return *pCursor >= 0;
}

static drwav_bool32 SeekWav_Callback(void* pUser, int offset, drwav_seek_origin origin)
{
    int from = origin == DRWAV_SEEK_SET ? SEEK_SET : (origin == DRWAV_SEEK_CUR ? SEEK_CUR : SEEK_END);
    return fseek(static_cast<FILE*>(pUser), offset, from) == 0;
}

static drwav_bool32 TellWav_Callback(void* pUser, drwav_int64* pCursor)
{
    *pCursor = ftell(static_cast<FILE*>(pUser));
    return *pCursor >= 0;
}

static bool HasExtension(const std::wstring& path, const wchar_t* extension)
{
    size_t length = wcslen(extension);
    if (path.size() < length)
    {
        return false;
    }
    for (size_t i = 0; i < length; i++)
    {
        if (towlower(path[path.size() - length + i]) != extension[i])
        {
            return false;
        }
    }
    return true;
}

CRadioFile::CRadioFile() {}

CRadioFile::~CRadioFile()
{ Close(); }

void CRadioFile::Close()
{
    if (!m_pDecoders)
    {
        return;
    }
    if (m_pDecoders->isMp3)
    {
        drmp3_uninit(&m_pDecoders->mp3);
    }
    if (m_pDecoders->isWav)
    {
        drwav_uninit(&m_pDecoders->wav);
    }
    if (m_pDecoders->pVorbis)
    {
        stb_vorbis_close(m_pDecoders->pVorbis);
    }
    if (m_pDecoders->pFile)
    {
        fclose(m_pDecoders->pFile);
    }
    m_pDecoders.reset();
}

bool CRadioFile::OpenFile(const std::wstring& path)
{
    Close();
    m_pDecoders = std::make_unique<SDecoders>();
    SDecoders& decoders = *m_pDecoders;
    decoders.pFile = OpenForReading(path);
    if (!decoders.pFile)
    {
        Close();
        return false;
    }

    if (HasExtension(path, L".mp3"))
    {
        decoders.isMp3 = drmp3_init(&decoders.mp3, ReadFile_Callback, SeekMp3_Callback, TellMp3_Callback, nullptr,
            decoders.pFile, nullptr);
        // don't believe in the length which is written in the file, it is wrong if several songs were joined or it was cut
        decoders.mp3.totalPCMFrameCount = DRMP3_UINT64_MAX;
        decoders.mp3.delayInPCMFrames = 0;
        decoders.mp3.paddingInPCMFrames = 0;
        decoders.rate = decoders.mp3.sampleRate;
        decoders.channels = decoders.mp3.channels;
    }
    else if (HasExtension(path, L".wav"))
    {
        decoders.isWav =
            drwav_init(&decoders.wav, ReadFile_Callback, SeekWav_Callback, TellWav_Callback, decoders.pFile, nullptr);
        decoders.rate = decoders.wav.sampleRate;
        decoders.channels = decoders.wav.channels;
    }
    else if (HasExtension(path, L".ogg"))
    {
        int error = 0;
        decoders.pVorbis = stb_vorbis_open_file(decoders.pFile, 0, &error, nullptr);
        if (decoders.pVorbis)
        {
            stb_vorbis_info info = stb_vorbis_get_info(decoders.pVorbis);
            decoders.rate = info.sample_rate;
            decoders.channels = info.channels;
        }
    }

    if ((!decoders.isMp3 && !decoders.isWav && !decoders.pVorbis) || decoders.rate < MIN_RATE || decoders.rate > MAX_RATE ||
        decoders.channels == 0 || decoders.channels > 8)
    {
        Close();
        return false;
    }
    return true;
}

bool CRadioFile::Open(const SRadioTrack& track)
{
    if (!OpenFile(track.path))
    {
        return false;
    }
    if (m_pDecoders->rate != track.rate || m_pDecoders->channels != track.channels)
    {
        Close();  // it has been replaced while the game was running
        return false;
    }
    if (m_pDecoders->isMp3 && track.seekPointCount != 0)
    {
        // it is only read
        drmp3_bind_seek_table(&m_pDecoders->mp3, track.seekPointCount,
            reinterpret_cast<drmp3_seek_point*>(const_cast<uint64_t*>(track.seekTable.data())));
    }
    return true;
}

bool CRadioFile::Examine(SRadioTrack& track)
{
    CRadioFile file;
    if (!file.OpenFile(track.path))
    {
        return false;
    }
    SDecoders& decoders = *file.m_pDecoders;
    track.rate = decoders.rate;
    track.channels = decoders.channels;

    if (decoders.isMp3)
    {
        track.frames = drmp3_get_pcm_frame_count(&decoders.mp3);
        uint64_t wanted = track.frames / track.rate * SEEK_POINTS_PER_HOUR / 3600 + 2;
        drmp3_uint32 count = static_cast<drmp3_uint32>(std::min<uint64_t>(wanted, MAX_SEEK_POINTS));
        track.seekTable.assign((count * sizeof(drmp3_seek_point) + 7) / 8, 0);
        if (!drmp3_calculate_seek_points(
                &decoders.mp3, &count, reinterpret_cast<drmp3_seek_point*>(track.seekTable.data())))
        {
            return false;
        }
        track.seekPointCount = count;
    }
    else if (decoders.isWav)
    {
        drwav_uint64 frames = 0;
        drwav_get_length_in_pcm_frames(&decoders.wav, &frames);
        track.frames = frames;
    }
    else
    {
        track.frames = stb_vorbis_stream_length_in_samples(decoders.pVorbis);
    }

    fseek(decoders.pFile, 0, SEEK_END);
    track.fileSize = static_cast<uint32_t>(ftell(decoders.pFile));
    return track.frames >= track.rate / 5;  // there has to be something
}

bool CRadioFile::Seek(uint64_t frame)
{
    if (!m_pDecoders)
    {
        return false;
    }
    if (m_pDecoders->isMp3)
    {
        return drmp3_seek_to_pcm_frame(&m_pDecoders->mp3, frame) != 0;
    }
    if (m_pDecoders->isWav)
    {
        return drwav_seek_to_pcm_frame(&m_pDecoders->wav, frame) != 0;
    }
    return stb_vorbis_seek(m_pDecoders->pVorbis, static_cast<unsigned int>(frame)) != 0;
}

int CRadioFile::Read(int16_t* pStereo, int count)
{
    if (!m_pDecoders)
    {
        return 0;
    }
    SDecoders& decoders = *m_pDecoders;
    int channels = static_cast<int>(decoders.channels);
    int16_t* pOut = pStereo;
    if (channels != 2)
    {
        decoders.buffer.resize(static_cast<size_t>(count) * channels);
        pOut = decoders.buffer.data();
    }

    int read = 0;
    if (decoders.isMp3)
    {
        read = static_cast<int>(drmp3_read_pcm_frames_s16(&decoders.mp3, count, pOut));
    }
    else if (decoders.isWav)
    {
        read = static_cast<int>(drwav_read_pcm_frames_s16(&decoders.wav, count, pOut));
    }
    else
    {
        read = stb_vorbis_get_samples_short_interleaved(decoders.pVorbis, channels, pOut, count * channels);
    }

    if (channels != 2)
    {
        for (int i = 0; i < read; i++)
        {
            pStereo[i * 2] = pOut[i * channels];
            pStereo[i * 2 + 1] = pOut[i * channels + (channels > 1 ? 1 : 0)];
        }
    }
    return read;
}

bool SRadioProgram::Load(const std::vector<std::wstring>& paths, std::vector<std::wstring>& failed)
{
    tracks.clear();
    rate = 0;
    frames = 0;
    fingerprint = 2166136261u;

    for (const std::wstring& path : paths)
    {
        SRadioTrack track;
        track.path = path;
        if (!CRadioFile::Examine(track))
        {
            failed.push_back(path);
            continue;
        }
        // the best of them, or a voice recorded with a bad quality would spoil the songs
        rate = std::max(rate, track.rate);

        for (uint32_t value : {track.rate, track.channels, static_cast<uint32_t>(track.frames), track.fileSize})
        {
            fingerprint = (fingerprint ^ value) * 16777619u;
            fingerprint ^= fingerprint >> 13;
        }
        tracks.push_back(std::move(track));
    }

    for (SRadioTrack& track : tracks)
    {
        track.begin = frames;
        track.length = track.frames * rate / track.rate;
        frames += track.length;
    }
    return !tracks.empty();
}

double CRadioReader::GetPosition() const
{
    const SRadioTrack& track = m_program.tracks[m_nTrack];
    return static_cast<double>(track.begin) + m_fPosition * m_program.rate / track.rate;
}

bool CRadioReader::OpenTrack(size_t index, uint64_t frame)
{
    m_aBuffer.resize(BUFFER_SIZE * 2);
    m_nBufferCount = 0;
    m_nBufferBegin = static_cast<int64_t>(frame);

    if (index != m_nTrack || !m_pFile)
    {
        m_nTrack = index;
        m_pFile = std::make_unique<CRadioFile>();
        if (!m_pFile->Open(m_program.tracks[index]))
        {
            return false;  // it is silent then, but the time goes on
        }
    }
    return m_pFile->Seek(frame);
}

void CRadioReader::Seek(double frame)
{
    double total = static_cast<double>(m_program.frames);
    frame = fmod(frame, total);
    if (frame < 0.0)
    {
        frame += total;
    }

    size_t index = 0;
    while (index + 1 < m_program.tracks.size() && frame >= static_cast<double>(m_program.tracks[index + 1].begin))
    {
        index++;
    }
    const SRadioTrack& track = m_program.tracks[index];
    m_fPosition = floor((frame - static_cast<double>(track.begin)) * track.rate / m_program.rate);
    OpenTrack(index, static_cast<uint64_t>(m_fPosition));
}

// `frame` and the next one will be in the buffer
void CRadioReader::Fill(int64_t frame)
{
    int64_t end = m_nBufferBegin + m_nBufferCount;
    int kept = static_cast<int>(std::max<int64_t>(end - frame, 0));
    int skipped = static_cast<int>(std::max<int64_t>(frame - end, 0));  // the step is up to 6 frames
    if (kept > 0)
    {
        memmove(m_aBuffer.data(), m_aBuffer.data() + (frame - m_nBufferBegin) * 2, kept * 2 * sizeof(int16_t));
    }

    int count = kept;
    if (skipped > 0)
    {
        m_pFile->Read(m_aBuffer.data(), std::min(skipped, BUFFER_SIZE));
    }
    count += m_pFile->Read(m_aBuffer.data() + count * 2, BUFFER_SIZE - count);
    if (count < BUFFER_SIZE)
    {
        // the end of the file, or it can't be read
        memset(m_aBuffer.data() + count * 2, 0, (BUFFER_SIZE - count) * 2 * sizeof(int16_t));
    }
    m_nBufferBegin = frame;
    m_nBufferCount = BUFFER_SIZE;
}

void CRadioReader::Read(int16_t* pStereo, int count, double speed)
{
    if (!m_pFile)
    {
        Seek(0.0);
    }

    bool isExact = speed == 1.0;
    if (isExact && m_program.tracks[m_nTrack].rate == m_program.rate)
    {
        m_fPosition = floor(m_fPosition + 0.5);
    }

    for (int i = 0; i < count; i++)
    {
        const SRadioTrack& track = m_program.tracks[m_nTrack];
        if (m_fPosition >= static_cast<double>(track.frames))
        {
            double rest = (m_fPosition - static_cast<double>(track.frames)) / track.rate;
            size_t next = (m_nTrack + 1) % m_program.tracks.size();
            m_fPosition = floor(rest * m_program.tracks[next].rate);
            OpenTrack(next, static_cast<uint64_t>(m_fPosition));
            i--;
            continue;
        }

        int64_t frame = static_cast<int64_t>(m_fPosition);
        if (frame + 1 >= m_nBufferBegin + m_nBufferCount)
        {
            Fill(frame);
        }
        const int16_t* pFrame = m_aBuffer.data() + (frame - m_nBufferBegin) * 2;
        float fraction = static_cast<float>(m_fPosition - static_cast<double>(frame));
        for (int channel = 0; channel < 2; channel++)
        {
            float a = pFrame[channel];
            float b = pFrame[channel + 2];
            pStereo[i * 2 + channel] = static_cast<int16_t>(a + (b - a) * fraction);
        }
        m_fPosition += static_cast<double>(track.rate) / m_program.rate * speed;
    }
}
