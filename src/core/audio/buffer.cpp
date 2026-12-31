/****************************************************************************

    AstroMenace
    Hardcore 3D space scroll-shooter with spaceship upgrade possibilities.
    Copyright (C) 2006-2025 Mikhail Kurinnoi, Viewizard


    AstroMenace is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    AstroMenace is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with AstroMenace. If not, see <https://www.gnu.org/licenses/>.


    Website: https://viewizard.com/
    Project: https://github.com/viewizard/astromenace
    E-mail: viewizard@viewizard.com

*****************************************************************************/

// TODO move StreamBuffersMap.second to std::shared_ptr/std::weak_ptr

// FIXME something wrong with ReadOggBlock() for sure, why we call CheckALError() in order to
//       reset errors, and after that, check it on caller? why we don't check result in caller?

/*
Note, stream buffers have limitation of usage and can't be used more than one time
simultaneously.
From one side, we don't need more then one stream for same source (file name), from
another side, in this way we can reuse already created stream buffers.
*/

#include "buffer.h"
#ifdef __EMSCRIPTEN__
#include "SDL2/SDL.h"
#endif // __EMSCRIPTEN__

namespace viewizard {

constexpr unsigned NUM_OF_DYNBUF{20};   // (stream) num buffers in queue
constexpr unsigned DYNBUF_SIZE{16384};  // (stream) buffer size

struct sStreamBuffer {
    std::array<ALuint, NUM_OF_DYNBUF> Buffers{};
    std::unique_ptr<cFILE> File{};
    OggVorbis_File mVF{};
    vorbis_info *mInfo{nullptr};
};

namespace {

std::unordered_map<std::string, ALuint> SoundBuffersMap;
std::unordered_map<std::string, sStreamBuffer> StreamBuffersMap;

} // unnamed namespace


/*
 * Vorbis callback functions.
 */
static size_t VorbisRead(void *ptr, size_t byteSize, size_t sizeToRead, void *datasource)
{
    // https://xiph.org/vorbis/doc/vorbisfile/callbacks.html
    // The following behaviors are also expected:
    //   - a return of '0' indicates end-of-data (if the by-thread errno is unset)
    //   - short reads mean nothing special (short reads are not treated as error conditions)
    //   - a return of zero with the by-thread errno set to nonzero indicates a read error

    cFILE *vorbisData = static_cast<cFILE *>(datasource);
    return vorbisData->fread(ptr, byteSize, sizeToRead);
}
static int VorbisSeek(void *datasource, ogg_int64_t offset, int whence)
{
    // https://xiph.org/vorbis/doc/vorbisfile/callbacks.html
    // If the seek function is non-NULL, libvorbisfile mandates the following behavior:
    //  - The seek function must always return -1 (failure) if the given data abstraction is not seekable. It may choose to always return -1 if the application desires libvorbisfile to treat the Vorbis data strictly as a stream (which makes for a less expensive open operation).
    //  - If the seek function initially indicates seekability, it must always succeed upon being given a valid seek request.
    //  - The seek function must implement all of SEEK_SET, SEEK_CUR and SEEK_END. The implementation of SEEK_END should set the access cursor one past the last byte of accessible data, as would stdio fseek()

    cFILE *vorbisData = static_cast<cFILE *>(datasource);
    return FAILED(vorbisData->fseek(offset, whence)) ? -1 : 0;
}
static int VorbisClose([[gnu::unused, maybe_unused]] void *datasource)
{
    return 1;
}
static long VorbisTell(void *datasource)
{
    cFILE *vorbisData = static_cast<cFILE *>(datasource);
    return vorbisData->ftell();
}

/*
 * Read OGG block.
 */
static bool ReadOggBlock(ALuint BufID, int Size, OggVorbis_File &mVF, ALsizei Freq, ALenum Format)
{
    if (!Size) {
        std::cerr << __func__ << "(): " << "wrong Size parameter" << "\n";
        return false;
    }

    std::vector<char> PCM(Size);
    int TotalRet{0};
    long ret{0};
    // read loop
    while (TotalRet < Size) {
        ret = ov_read(&mVF, PCM.data() + TotalRet, Size - TotalRet, 0, 2, 1, nullptr);

        // if end of file or read limit exceeded
        if (ret == 0) {
            break;
        } else if (ret > 0) {
            // we are safe with static_cast here, since ret is 'actual number of bytes read'
            // that will not exceed 'int' in our case for sure
            TotalRet += static_cast<int>(ret);
        }
    }

    if (TotalRet > 0) {
        alBufferData(BufID, Format, PCM.data(), TotalRet, Freq);
        CheckALError(__func__); // reset errors
    }

    return (ret > 0);
}

/*
 * Find stream buffer by name.
 */
static sStreamBuffer *FindStreamBufferByName(const std::string &Name)
{
    if (Name.empty()) {
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return nullptr;
    }

    auto tmpBuffers = StreamBuffersMap.find(Name);
    if (tmpBuffers != StreamBuffersMap.end()) {
        return &tmpBuffers->second;
    }

    return nullptr;
}

/*
 * Reset queued stream buffers by stream source.
 */
static sStreamBuffer *ResetStreamBuffers(sStreamBuffer *StreamBuffer)
{
    if (!StreamBuffer) {
        std::cerr << __func__ << "(): " << "nullptr StreamBuffer parameter" << "\n";
        return nullptr;
    }

    // set current position to 0
    ov_pcm_seek(&StreamBuffer->mVF, 0);
    // fill all buffers with proper data
    for (unsigned i = 0; i < NUM_OF_DYNBUF; i++) {
        // we are safe with static_cast here, since Rate is 'the frequency of the audio data'
        // that will not exceed 'ALsizei' in our case for sure (usually, frequency <1000 Hz)
        ReadOggBlock(StreamBuffer->Buffers[i], DYNBUF_SIZE,
                     StreamBuffer->mVF, static_cast<ALsizei>(StreamBuffer->mInfo->rate),
                     (StreamBuffer->mInfo->channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16);
        if (!CheckALError(__func__)) {
            return nullptr;
        }
    }
    return StreamBuffer;
}

/*
 * Set stream buffer source.
 */
static bool SetStreamBufferSource(sStreamBuffer *StreamBuffer, const std::string &FileName)
{
    if (!StreamBuffer || FileName.empty()) {
        std::cerr << __func__ << "(): " << "wrong parameters" << "\n";
        return false;
    }

    vw_fclose(StreamBuffer->File);

    StreamBuffer->File = vw_fopen(FileName);
    if (!StreamBuffer->File) {
        return false;
    }

    // OggVorbis specific structures
    ov_callbacks cb;
    // fill cb struct
    cb.close_func = VorbisClose;
    cb.read_func = VorbisRead;
    cb.seek_func = VorbisSeek;
    cb.tell_func = VorbisTell;
    // generate local buffers
    if (ov_open_callbacks(StreamBuffer->File.get(), &StreamBuffer->mVF, nullptr, 0, cb) < 0) {
        return false; // this is not ogg bitstream
    }

    return true;
}

/*
 * Create stream buffers from OGG file.
 */
sStreamBuffer *vw_CreateStreamBufferFromOGG(const std::string &Name, const std::string &LoopFileName)
{
    if (Name.empty()) { // LoopFileName could be empty
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return nullptr;
    }

    sStreamBuffer *StreamBuffer = FindStreamBufferByName(Name);
    if (StreamBuffer) {
        // we could have an issue, if stream switched to 'loop' part
        // so, if call have a LoopFileName, reset stream source just in case
        if (!LoopFileName.empty()) {
            SetStreamBufferSource(StreamBuffer, Name);
        }
        // caller wait from us new stream buffer, that start playing from 0
        return ResetStreamBuffers(StreamBuffer);
    }

    if (!SetStreamBufferSource(&StreamBuffersMap[Name], Name)) { // create entry on first access
        StreamBuffersMap.erase(Name);
        return nullptr;
    }

    // return pointer to vorbis_info structures
    StreamBuffersMap[Name].mInfo = ov_info(&StreamBuffersMap[Name].mVF, -1);

    // create buffers
    alGenBuffers(NUM_OF_DYNBUF, StreamBuffersMap[Name].Buffers.data());
    if (!CheckALError(__func__)) {
        ov_clear(&StreamBuffersMap[Name].mVF);
        StreamBuffersMap.erase(Name);
        return nullptr;
    }

    for (unsigned i = 0; i < NUM_OF_DYNBUF; i++) {
        // we are safe with static_cast here, since Rate is 'the frequency of the audio data'
        // that will not exceed 'ALsizei' in our case for sure (usually, frequency <1000 Hz)
        ReadOggBlock(StreamBuffersMap[Name].Buffers[i], DYNBUF_SIZE,
                     StreamBuffersMap[Name].mVF, static_cast<ALsizei>(StreamBuffersMap[Name].mInfo->rate),
                     (StreamBuffersMap[Name].mInfo->channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16);
        if (!CheckALError(__func__)) {
            ov_clear(&StreamBuffersMap[Name].mVF);
            StreamBuffersMap.erase(Name);
            return nullptr;
        }
    }

    return &StreamBuffersMap[Name];
}

/*
 * Read and queue stream buffer.
 */
static bool ReadAndQueueStreamBuffer(sStreamBuffer *StreamBuffer, ALuint Source, ALuint bufferID)
{
    if (!StreamBuffer) {
        std::cerr << __func__ << "(): " << "nullptr StreamBuffer parameter" << "\n";
        return false;
    }

    // we are safe with static_cast here, since Rate is 'the frequency of the audio data'
    // that will not exceed 'ALsizei' in our case for sure (usually, frequency <1000 Hz)
    if (ReadOggBlock(bufferID, DYNBUF_SIZE, StreamBuffer->mVF, static_cast<ALsizei>(StreamBuffer->mInfo->rate),
                     (StreamBuffer->mInfo->channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16)) {
        alSourceQueueBuffers(Source, 1, &bufferID);
        CheckALError(__func__);
        return true;
    }

    return false;
}

/*
 * Queue stream buffer.
 */
bool vw_QueueStreamBuffer(sStreamBuffer *StreamBuffer, ALuint Source)
{
    if (!StreamBuffer) {
        std::cerr << __func__ << "(): " << "nullptr StreamBuffer parameter" << "\n";
        return false;
    }

    for (unsigned i = 0; i < NUM_OF_DYNBUF; i++) {
        alSourceQueueBuffers(Source, 1, StreamBuffer->Buffers.data() + i);
        if (!CheckALError(__func__)) {
            return false;
        }
    }

    return true;
}

/*
 * Unqueue stream buffer.
 */
bool vw_UnqueueStreamBuffer(sStreamBuffer *StreamBuffer, ALuint Source)
{
    if (!StreamBuffer) {
        std::cerr << __func__ << "(): " << "nullptr StreamBuffer parameter" << "\n";
        return false;
    }

    int Queued;
    alGetSourcei(Source, AL_BUFFERS_QUEUED, &Queued);
    while (Queued--) {
        ALuint tmpBuffer;
        alSourceUnqueueBuffers(Source, 1, &tmpBuffer);
    }
    ResetALError();
    return true;
}

/*
 * Update stream buffer.
 */
void vw_UpdateStreamBuffer(sStreamBuffer *StreamBuffer, ALuint Source, bool &Looped, std::string &LoopPart)
{
    if (!StreamBuffer) {
        std::cerr << __func__ << "(): " << "nullptr StreamBuffer parameter" << "\n";
        return;
    }

    // get info, how many buffers were used and should be refilled now
    int Processed{0};
    alGetSourcei(Source, AL_BUFFERS_PROCESSED, &Processed);

    while (Processed--) {
        // re-use previous buffers
        ALuint bufferID;
        alSourceUnqueueBuffers(Source, 1, &bufferID);
        if (!CheckALError(__func__)) {
            return;
        }

        if (!ReadAndQueueStreamBuffer(StreamBuffer, Source, bufferID)) {
            // we don't have data from our stream source to fill buffers any more,
            // for looped music - change the current stream source position to 0
            if (Looped) {
                ov_pcm_seek(&StreamBuffer->mVF, 0);
                // we unqueued buffer, should again read and queue it
                if (!ReadAndQueueStreamBuffer(StreamBuffer, Source, bufferID)) {
                    return;
                }
            } else if (!LoopPart.empty()) {
                // if we have "main" part and "loop" part of music (2 files) -
                // switch to "loop" part and make it looped
                SetStreamBufferSource(StreamBuffer, LoopPart);
                Looped = true; // "loop" part always looped
                LoopPart.clear(); // from now "loop" part is current
                // we unqueued buffer, should again read and queue it
                if (!ReadAndQueueStreamBuffer(StreamBuffer, Source, bufferID)) {
                    return;
                }
            }
        }
    }
}

/*
 * Release all stream buffers.
 */
void vw_ReleaseAllStreamBuffers()
{
    for (auto &tmpStream : StreamBuffersMap) {
        ov_clear(&tmpStream.second.mVF);
        alDeleteBuffers(NUM_OF_DYNBUF, tmpStream.second.Buffers.data());
    }
    StreamBuffersMap.clear();
    ResetALError();
}

/*
 * Create sound buffer from OGG file.
 */
ALuint vw_CreateSoundBufferFromOGG(const std::string &Name)
{
    if (Name.empty()) {
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return 0;
    }

    ALuint Buffer = vw_FindSoundBufferIDByName(Name);
    if (Buffer) {
        return Buffer;
    }

    std::unique_ptr<cFILE> file = vw_fopen(Name);
    if (!file) {
        return 0;
    }

    // OggVorbis specific structures
    ov_callbacks cb;
    // fill cb struct
    cb.close_func = VorbisClose;
    cb.read_func = VorbisRead;
    cb.seek_func = VorbisSeek;
    cb.tell_func = VorbisTell;
    // OggVorbis_File struct
    OggVorbis_File mVF;
    // generate local buffers
    if (ov_open_callbacks(file.get(), &mVF, nullptr, 0, cb) < 0) {
        return 0; // this is not ogg bitstream
    }

    // return vorbis_info structures
    vorbis_info *mInfo = ov_info(&mVF, -1);

    // create buffers
    alGenBuffers(1, &Buffer);
    if (!CheckALError(__func__)) {
        ov_clear(&mVF);
        return 0;
    }

    // read all data into buffer
    // we are safe with static_cast here, since ov_pcm_total return
    // 'the total pcm samples of the physical bitstream or a specified logical bitstream'
    // that will not exceed 'int' in our case for sure
    int BlockSize = static_cast<int>(ov_pcm_total(&mVF, -1)) * 4;
    // we are safe with static_cast here, since Rate is 'the frequency of the audio data'
    // that will not exceed 'ALsizei' in our case for sure (usually, frequency <1000 Hz)
    ReadOggBlock(Buffer, BlockSize, mVF, static_cast<ALsizei>(mInfo->rate),
                 (mInfo->channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16);
    if (!CheckALError(__func__)) {
        ov_clear(&mVF);
        return 0;
    }

    vw_fclose(file);
    ov_clear(&mVF);

    if (Buffer) {
        SoundBuffersMap.emplace(Name, Buffer);
        std::cout << "Buffer ... " << Name << "\n";
    }

    return Buffer;
}

#ifdef __EMSCRIPTEN__
/*
 * Create sound buffer from WAV file, that was loaded into memory.
 */
static ALuint CreateBufferFromWAVImage(const uint8_t *Data, int Size)
{
    SDL_AudioSpec Spec;
    Uint8 *Samples{nullptr};
    Uint32 Length{0};
    if (!SDL_LoadWAV_RW(SDL_RWFromConstMem(Data, Size), 1, &Spec, &Samples, &Length)) {
        std::cerr << __func__ << "(): " << "SDL_LoadWAV_RW() failed: " << SDL_GetError() << "\n";
        return 0;
    }

    ALenum Format{0};
    if (Spec.format == AUDIO_S16LSB) {
        Format = (Spec.channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;
    } else if (Spec.format == AUDIO_U8) {
        Format = (Spec.channels == 1) ? AL_FORMAT_MONO8 : AL_FORMAT_STEREO8;
    } else {
        std::cerr << __func__ << "(): " << "WAV format not supported.\n";
        SDL_FreeWAV(Samples);
        return 0;
    }

    ALuint Buffer{0};
    alGenBuffers(1, &Buffer);
    alBufferData(Buffer, Format, Samples, static_cast<ALsizei>(Length), Spec.freq);
    SDL_FreeWAV(Samples);
    if (!CheckALError(__func__)) {
        return 0;
    }
    return Buffer;
}
#endif // __EMSCRIPTEN__

/*
 * Create sound buffer from WAV file.
 */
ALuint vw_CreateSoundBufferFromWAV(const std::string &Name)
{
    if (Name.empty()) {
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return 0;
    }

    ALuint Buffer = vw_FindSoundBufferIDByName(Name);
    if (Buffer) {
        return Buffer;
    }

    std::unique_ptr<cFILE> file = vw_fopen(Name);
    if (!file) {
        return 0;
    }

#ifdef __EMSCRIPTEN__ // no ALUT for web
    Buffer = CreateBufferFromWAVImage(file->GetData(), static_cast<int>(file->GetSize()));
    if (!Buffer) {
        return 0;
    }
#else
    Buffer = alutCreateBufferFromFileImage(file->GetData(), static_cast<ALsizei>(file->GetSize()));
    if (!CheckALUTError(__func__)) {
        return 0;
    }
#endif // __EMSCRIPTEN__

    vw_fclose(file);

    if (Buffer) {
        SoundBuffersMap.emplace(Name, Buffer);
        std::cout << "Buffer ... " << Name << "\n";
    }

    return Buffer;
}

/*
 * Find sound buffer by name.
 */
ALuint vw_FindSoundBufferIDByName(const std::string &Name)
{
    if (Name.empty()) {
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return 0;
    }

    auto tmpBuffer = SoundBuffersMap.find(Name);
    if (tmpBuffer != SoundBuffersMap.end()) {
        return tmpBuffer->second;
    }

    return 0;
}

/*
 * Release all sound buffers.
 */
void vw_ReleaseAllSoundBuffers()
{
    for (auto &tmpBuffer : SoundBuffersMap) {
        if (tmpBuffer.second) {
            alDeleteBuffers(1, &tmpBuffer.second);
        }
    }
    SoundBuffersMap.clear();
    ResetALError();
}

/*
 * Release sound buffer.
 * Note, since this function should be global, we declare it in audio.h header instead of buffer.h
 */
void vw_ReleaseSoundBuffer(const std::string &Name)
{
    if (Name.empty()) {
        std::cerr << __func__ << "(): " << "empty Name parameter" << "\n";
        return;
    }

    auto tmpBuffer = SoundBuffersMap.find(Name);
    if (tmpBuffer == SoundBuffersMap.end()) {
        return;
    }

    if (tmpBuffer->second) {
        alDeleteBuffers(1, &tmpBuffer->second);
        ResetALError();
    }

    SoundBuffersMap.erase(tmpBuffer);
}

} // viewizard namespace
