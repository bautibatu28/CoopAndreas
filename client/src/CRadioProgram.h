#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

// The audio files of the own radio station and how they are read. It doesn't know anything about the game

struct SRadioTrack
{
    std::wstring path;
    uint32_t rate = 0;
    uint32_t channels = 0;
    uint64_t frames = 0;     // of the file
    uint64_t begin = 0;      // where it is in the program, in frames of the program
    uint64_t length = 0;     // the same
    uint32_t fileSize = 0;
    std::vector<uint64_t> seekTable;  // only for mp3, it is impossible to know where a second begins otherwise
    uint32_t seekPointCount = 0;
};

// One file or several of them, one after another and over again
struct SRadioProgram
{
    std::vector<SRadioTrack> tracks;
    uint32_t rate = 0;
    uint64_t frames = 0;
    uint32_t fingerprint = 0;  // different if somebody has other files

    // reads all the files, it may take several seconds
    bool Load(const std::vector<std::wstring>& paths, std::vector<std::wstring>& failed);

    uint32_t GetDurationMs() const { return rate ? static_cast<uint32_t>(frames * 1000 / rate) : 0; }
};

class CRadioFile
{
public:
    CRadioFile();
    ~CRadioFile();
    CRadioFile(const CRadioFile&) = delete;
    CRadioFile& operator=(const CRadioFile&) = delete;

    bool Open(const SRadioTrack& track);
    bool Seek(uint64_t frame);
    int Read(int16_t* pStereo, int count);  // less than `count` - the end

    // fills everything but the path
    static bool Examine(SRadioTrack& track);

private:
    struct SDecoders;

    bool OpenFile(const std::wstring& path);
    void Close();

    std::unique_ptr<SDecoders> m_pDecoders;
};

class CRadioReader
{
public:
    explicit CRadioReader(const SRadioProgram& program) : m_program(program) {}

    void Seek(double frame);  // of the program
    double GetPosition() const;

    // `speed` is almost 1, to catch up without anybody noticing it
    void Read(int16_t* pStereo, int count, double speed);

private:
    bool OpenTrack(size_t index, uint64_t frame);
    void Fill(int64_t frame);

    static constexpr int BUFFER_SIZE = 4096;

    const SRadioProgram& m_program;
    std::unique_ptr<CRadioFile> m_pFile;
    size_t m_nTrack = 0;
    double m_fPosition = 0.0;  // in frames of the file

    std::vector<int16_t> m_aBuffer;
    int64_t m_nBufferBegin = 0;  // in frames of the file
    int m_nBufferCount = 0;
};
