#include "Audio.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <audiosessiontypes.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

// Not declared by the MinGW 12.2 headers, but exported by mfplat.dll since
// Windows 7 and present in the Windows SDK's mfidl.h.
extern "C" HRESULT WINAPI MFCreateMFByteStreamOnStream(IStream* pStream, IMFByteStream** ppByteStream);

namespace cat {
namespace {

// ---------------------------------------------------------------------------
// GUIDs (declared locally so no uuid/mfuuid import library is needed)
// ---------------------------------------------------------------------------

constexpr GUID kIidUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidStream = {0x0000000c, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidSequentialStream = {0x0c733a30, 0x2a1c, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};

constexpr GUID kMfMtMajorType = {0x48eba18e, 0xf8c9, 0x4687, {0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f}};
constexpr GUID kMfMtSubtype = {0xf7e34c9a, 0x42e8, 0x4714, {0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5}};
constexpr GUID kMfMediaTypeAudio = {0x73647561, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
constexpr GUID kMfAudioFormatPcm = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
constexpr GUID kMfAudioFormatFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
constexpr GUID kMfMtAudioNumChannels = {0x37e48bf5, 0x645e, 0x4c5b, {0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a}};
constexpr GUID kMfMtAudioSamplesPerSecond = {0x5faeeae7, 0x0290, 0x4c31, {0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba}};
constexpr GUID kMfMtAudioBitsPerSample = {0xf2deb57f, 0x40fa, 0x4764, {0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69}};

constexpr GUID kClsidMMDeviceEnumerator = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
constexpr GUID kIidMMDeviceEnumerator = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
constexpr GUID kIidAudioEndpointVolume = {0x5cdf2c82, 0x841e, 0x4546, {0x97, 0x22, 0x0c, 0xf7, 0x40, 0x78, 0x22, 0x9a}};

bool sameGuid(REFIID a, const GUID& b) noexcept {
    return std::memcmp(&a, &b, sizeof(GUID)) == 0;
}

// ---------------------------------------------------------------------------
// Constants and small helpers
// ---------------------------------------------------------------------------

constexpr int kResourceFirstId = 101;
constexpr int kSoundCount = 14;
constexpr int kOneShotVoices = 6;
constexpr int kLoopChannelCount = 3;
constexpr uint32_t kEngineRate = 44100;
constexpr double kPurrPreviewSeconds = 2.4;

enum SoundId : int {
    SoundDrop = 0,
    SoundFall,
    SoundMeow1,
    SoundMeow2,
    SoundMeow3,
    SoundMeow4,
    SoundMew1,
    SoundMew2,
    SoundPat,
    SoundPats,
    SoundPurr,
    SoundRoll,
    SoundRub,
    SoundSleep,
};

enum LoopId : int {
    LoopPurr = 0,
    LoopRoll,
    LoopSleep,
};

constexpr int kLoopSound[kLoopChannelCount] = {SoundPurr, SoundRoll, SoundSleep};

// Exact loop windows from JV.loops / SoundEngine.SoundID.loopWindow.
constexpr double kLoopStart[kSoundCount] = {
    // drop fall meow1 meow2 meow3 meow4 mew1 mew2 pat pats purr roll rub sleep
    0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.1, 0.1, 0.0, 0.1,
};
constexpr double kLoopDuration[kSoundCount] = {
    // drop  fall   meow1  meow2  meow3  meow4  mew1   mew2   pat    pats   purr     roll  rub sleep
    0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 8.03263, 0.46, 0.0, 5.37363,
};

enum GroupId : int {
    GroupMeow = 0,
    GroupPat,
    GroupPats,
    GroupRollOneShot,
    GroupWake,
    GroupRub,
    GroupDrop,
    GroupFall,
    kGroupCount,
};

double nowSeconds() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

template <class Fn>
void loadProc(HMODULE module, const char* name, Fn& fn) noexcept {
    FARPROC proc = GetProcAddress(module, name);
    static_assert(sizeof(Fn) == sizeof(proc), "function pointer size mismatch");
    std::memcpy(&fn, &proc, sizeof(fn));
}

template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }

    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    T* get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

    T** put() noexcept {
        reset();
        return &ptr_;
    }

    void reset(T* ptr = nullptr) noexcept {
        if (ptr_ != ptr) {
            if (ptr_) ptr_->Release();
            ptr_ = ptr;
        }
    }

    T* release() noexcept {
        T* ptr = ptr_;
        ptr_ = nullptr;
        return ptr;
    }

private:
    T* ptr_ = nullptr;
};

// Lightweight Win32 lock (keeps the object free of libwinpthread imports).
class SrwLock {
public:
    SrwLock() noexcept { InitializeSRWLock(&lock_); }
    SrwLock(const SrwLock&) = delete;
    SrwLock& operator=(const SrwLock&) = delete;

    void lock() noexcept { AcquireSRWLockExclusive(&lock_); }
    void unlock() noexcept { ReleaseSRWLockExclusive(&lock_); }

private:
    SRWLOCK lock_{};
};

class SrwGuard {
public:
    explicit SrwGuard(SrwLock& lock) noexcept : lock_(lock) { lock_.lock(); }
    ~SrwGuard() { lock_.unlock(); }
    SrwGuard(const SrwGuard&) = delete;
    SrwGuard& operator=(const SrwGuard&) = delete;

private:
    SrwLock& lock_;
};

// ---------------------------------------------------------------------------
// Thread-safe read-only in-memory IStream for Media Foundation
// ---------------------------------------------------------------------------

class MemStream final : public IStream {
public:
    explicit MemStream(std::vector<BYTE>&& bytes) : bytes_(std::move(bytes)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (sameGuid(riid, kIidUnknown) || sameGuid(riid, kIidStream) || sameGuid(riid, kIidSequentialStream)) {
            *ppvObject = static_cast<IStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return refs_.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG old = refs_.fetch_sub(1, std::memory_order_acq_rel);
        if (old == 1) {
            delete this;
            return 0;
        }
        return old - 1;
    }

    HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead) override {
        if (pcbRead) *pcbRead = 0;
        if (cb > 0 && !pv) return STG_E_INVALIDPOINTER;
        SrwGuard guard(lock_);
        if (pos_ >= bytes_.size()) return S_OK;
        const size_t available = bytes_.size() - pos_;
        const ULONG count = static_cast<ULONG>(std::min<size_t>(static_cast<size_t>(cb), available));
        if (count > 0) std::memcpy(pv, bytes_.data() + pos_, count);
        pos_ += count;
        if (pcbRead) *pcbRead = count;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG* pcbWritten) override {
        if (pcbWritten) *pcbWritten = 0;
        return STG_E_ACCESSDENIED;
    }

    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) override {
        SrwGuard guard(lock_);
        LONGLONG base = 0;
        switch (dwOrigin) {
        case STREAM_SEEK_SET:
            base = 0;
            break;
        case STREAM_SEEK_CUR:
            base = static_cast<LONGLONG>(pos_);
            break;
        case STREAM_SEEK_END:
            base = static_cast<LONGLONG>(bytes_.size());
            break;
        default:
            return STG_E_INVALIDFUNCTION;
        }

        unsigned long long target = 0;
        if (dlibMove.QuadPart >= 0) {
            const unsigned long long delta = static_cast<unsigned long long>(dlibMove.QuadPart);
            const unsigned long long origin = static_cast<unsigned long long>(base);
            if (delta > std::numeric_limits<unsigned long long>::max() - origin) return STG_E_INVALIDFUNCTION;
            target = origin + delta;
        } else {
            const unsigned long long delta = 0ULL - static_cast<unsigned long long>(dlibMove.QuadPart);
            const unsigned long long origin = static_cast<unsigned long long>(base);
            if (delta > origin) return STG_E_INVALIDFUNCTION;
            target = origin - delta;
        }
        if (target > static_cast<unsigned long long>(std::numeric_limits<size_t>::max())) return STG_E_INVALIDFUNCTION;

        pos_ = static_cast<size_t>(target);
        if (plibNewPosition) plibNewPosition->QuadPart = static_cast<ULONGLONG>(pos_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }

    HRESULT STDMETHODCALLTYPE CopyTo(IStream* pstm, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) override {
        if (pcbRead) pcbRead->QuadPart = 0;
        if (pcbWritten) pcbWritten->QuadPart = 0;
        if (!pstm) return STG_E_INVALIDPOINTER;

        ULONGLONG remaining = cb.QuadPart;
        ULONGLONG totalRead = 0;
        ULONGLONG totalWritten = 0;
        BYTE chunk[8192];
        HRESULT hr = S_OK;
        while (remaining > 0) {
            const ULONG want = static_cast<ULONG>(std::min<ULONGLONG>(remaining, sizeof(chunk)));
            ULONG got = 0;
            ULONG wrote = 0;
            hr = Read(chunk, want, &got);
            if (FAILED(hr)) break;
            if (got == 0) break;
            hr = pstm->Write(chunk, got, &wrote);
            totalRead += got;
            totalWritten += wrote;
            if (FAILED(hr)) break;
            if (wrote != got) {
                hr = STG_E_MEDIUMFULL;
                break;
            }
            remaining -= got;
        }
        if (pcbRead) pcbRead->QuadPart = totalRead;
        if (pcbWritten) pcbWritten->QuadPart = totalWritten;
        return hr;
    }

    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE Stat(STATSTG* pstatstg, DWORD) override {
        if (!pstatstg) return STG_E_INVALIDPOINTER;
        *pstatstg = {};
        pstatstg->type = STGTY_STREAM;
        pstatstg->cbSize.QuadPart = static_cast<ULONGLONG>(bytes_.size());
        pstatstg->grfMode = STGM_READ;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IStream** ppstm) override {
        if (ppstm) *ppstm = nullptr;
        return E_NOTIMPL;
    }

private:
    std::atomic<ULONG> refs_{1};
    std::vector<BYTE> bytes_;
    size_t pos_ = 0;
    SrwLock lock_;
};

// ---------------------------------------------------------------------------
// Media Foundation discovery, decode and PCM conversion
// ---------------------------------------------------------------------------

using MfStartupFn = HRESULT (WINAPI*)(ULONG, DWORD);
using MfShutdownFn = HRESULT (WINAPI*)();
using MfCreateMediaTypeFn = HRESULT (WINAPI*)(IMFMediaType**);
using MfCreateByteStreamFn = HRESULT (WINAPI*)(IStream*, IMFByteStream**);
using MfCreateSourceReaderFn = HRESULT (WINAPI*)(IMFByteStream*, IMFAttributes*, IMFSourceReader**);

struct MfApi {
    HMODULE plat = nullptr;
    HMODULE readwrite = nullptr;
    MfStartupFn startup = nullptr;
    MfShutdownFn shutdown = nullptr;
    MfCreateMediaTypeFn createMediaType = nullptr;
    MfCreateByteStreamFn createByteStream = nullptr;
    MfCreateSourceReaderFn createSourceReader = nullptr;

    ~MfApi() {
        if (readwrite) FreeLibrary(readwrite);
        if (plat) FreeLibrary(plat);
    }

    bool load() {
        plat = LoadLibraryW(L"mfplat.dll");
        if (!plat) return false;
        readwrite = LoadLibraryW(L"mfreadwrite.dll");
        if (!readwrite) return false;

        loadProc(plat, "MFStartup", startup);
        loadProc(plat, "MFShutdown", shutdown);
        loadProc(plat, "MFCreateMediaType", createMediaType);
        loadProc(plat, "MFCreateMFByteStreamOnStream", createByteStream);
        loadProc(readwrite, "MFCreateSourceReaderFromByteStream", createSourceReader);
        return startup && shutdown && createMediaType && createByteStream && createSourceReader;
    }
};

struct PcmFormat {
    bool isFloat = false;
    uint32_t channels = 0;
    uint32_t sampleRate = 0;
    uint32_t bits = 0;
};

int16_t toPcm16(double sample) noexcept {
    if (!std::isfinite(sample)) return 0;
    sample = std::clamp(sample, -1.0, 1.0);
    long value = std::lround(sample * 32768.0);
    value = std::clamp(value, -32768L, 32767L);
    return static_cast<int16_t>(value);
}

bool convertToMono44100(const std::vector<BYTE>& raw, const PcmFormat& fmt, std::vector<int16_t>& out) {
    out.clear();
    if (raw.empty() || fmt.channels == 0 || fmt.channels > 64 || fmt.sampleRate < 1000 || fmt.sampleRate > 768000) {
        return false;
    }

    // The common path: Media Foundation's MP3 decoder emits 16-bit mono 44.1 kHz PCM.
    // Preserve those samples bit-for-bit, mirroring the engine's fixed 44.1 kHz mono format.
    if (!fmt.isFloat && fmt.bits == 16 && fmt.channels == 1 && fmt.sampleRate == kEngineRate) {
        const size_t frames = raw.size() / sizeof(int16_t);
        if (frames == 0) return false;
        out.resize(frames);
        std::memcpy(out.data(), raw.data(), frames * sizeof(int16_t));
        return true;
    }

    size_t bytesPerSample = 0;
    if (fmt.isFloat) {
        if (fmt.bits != 32) return false;
        bytesPerSample = 4;
    } else {
        switch (fmt.bits) {
        case 8:
        case 16:
        case 24:
        case 32:
            bytesPerSample = fmt.bits / 8;
            break;
        default:
            return false;
        }
    }

    const size_t frameBytes = bytesPerSample * static_cast<size_t>(fmt.channels);
    if (frameBytes == 0) return false;
    const size_t frames = raw.size() / frameBytes;
    if (frames == 0) return false;

    std::vector<float> mono(frames);
    for (size_t i = 0; i < frames; ++i) {
        const BYTE* p = raw.data() + i * frameBytes;
        double sum = 0.0;
        for (uint32_t c = 0; c < fmt.channels; ++c, p += bytesPerSample) {
            double sample = 0.0;
            if (fmt.isFloat) {
                float value = 0.0f;
                std::memcpy(&value, p, sizeof(value));
                if (std::isfinite(value)) sample = static_cast<double>(value);
            } else if (fmt.bits == 8) {
                sample = (static_cast<int>(p[0]) - 128) / 128.0;
            } else if (fmt.bits == 16) {
                int16_t value = 0;
                std::memcpy(&value, p, sizeof(value));
                sample = static_cast<double>(value) / 32768.0;
            } else if (fmt.bits == 24) {
                int32_t value = static_cast<int32_t>(p[0]) |
                                (static_cast<int32_t>(p[1]) << 8) |
                                (static_cast<int32_t>(p[2]) << 16);
                if (value & 0x800000) value -= 0x1000000;
                sample = static_cast<double>(value) / 8388608.0;
            } else if (fmt.bits == 32) {
                int32_t value = 0;
                std::memcpy(&value, p, sizeof(value));
                sample = static_cast<double>(value) / 2147483648.0;
            }
            sum += sample;
        }
        mono[i] = static_cast<float>(sum / static_cast<double>(fmt.channels));
    }

    if (fmt.sampleRate == kEngineRate) {
        out.resize(frames);
        for (size_t i = 0; i < frames; ++i) out[i] = toPcm16(mono[i]);
        return true;
    }

    const double step = static_cast<double>(fmt.sampleRate) / static_cast<double>(kEngineRate);
    const double exactOutFrames = static_cast<double>(frames) / step;
    if (!(exactOutFrames > 0.0) || exactOutFrames > 100000000.0) return false;
    size_t outFrames = static_cast<size_t>(std::ceil(exactOutFrames));
    if (outFrames == 0) outFrames = 1;
    out.resize(outFrames);
    for (size_t i = 0; i < outFrames; ++i) {
        const double pos = static_cast<double>(i) * step;
        size_t i0 = static_cast<size_t>(pos);
        if (i0 >= frames) i0 = frames - 1;
        const size_t i1 = (i0 + 1 < frames) ? (i0 + 1) : i0;
        const double frac = std::clamp(pos - static_cast<double>(i0), 0.0, 1.0);
        const double sample = static_cast<double>(mono[i0]) +
                              (static_cast<double>(mono[i1]) - static_cast<double>(mono[i0])) * frac;
        out[i] = toPcm16(sample);
    }
    return !out.empty();
}

bool decodeMp3(const MfApi& mf, const std::vector<BYTE>& mp3, std::vector<int16_t>& out) {
    if (mp3.empty()) return false;

    ComPtr<IStream> stream;
    stream.reset(new MemStream(std::vector<BYTE>(mp3)));

    ComPtr<IMFByteStream> byteStream;
    if (FAILED(mf.createByteStream(stream.get(), byteStream.put())) || !byteStream) return false;

    ComPtr<IMFSourceReader> reader;
    if (FAILED(mf.createSourceReader(byteStream.get(), nullptr, reader.put())) || !reader) return false;

    ComPtr<IMFMediaType> requested;
    if (FAILED(mf.createMediaType(requested.put())) || !requested) return false;
    if (FAILED(requested->SetGUID(kMfMtMajorType, kMfMediaTypeAudio))) return false;
    if (FAILED(requested->SetGUID(kMfMtSubtype, kMfAudioFormatPcm))) return false;
    if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, requested.get()))) {
        return false;
    }

    ComPtr<IMFMediaType> actual;
    if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), actual.put())) || !actual) {
        return false;
    }

    GUID subtype{};
    if (FAILED(actual->GetGUID(kMfMtSubtype, &subtype))) return false;
    UINT32 channels = 0;
    UINT32 sampleRate = 0;
    UINT32 bits = 0;
    actual->GetUINT32(kMfMtAudioNumChannels, &channels);
    actual->GetUINT32(kMfMtAudioSamplesPerSecond, &sampleRate);
    actual->GetUINT32(kMfMtAudioBitsPerSample, &bits);

    PcmFormat fmt;
    fmt.isFloat = sameGuid(subtype, kMfAudioFormatFloat);
    if (!fmt.isFloat && !sameGuid(subtype, kMfAudioFormatPcm)) return false;
    fmt.channels = channels;
    fmt.sampleRate = sampleRate;
    fmt.bits = bits;
    if (fmt.channels == 0 || fmt.sampleRate == 0 || fmt.bits == 0) return false;

    std::vector<BYTE> raw;
    int emptyReads = 0;
    for (;;) {
        DWORD streamIndex = 0;
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        ComPtr<IMFSample> sample;
        const HRESULT hr = reader->ReadSample(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
            0,
            &streamIndex,
            &flags,
            &timestamp,
            sample.put());
        if (FAILED(hr)) return false;
        if (flags & MF_SOURCE_READERF_ERROR) return false;
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) return false;

        if (sample) {
            emptyReads = 0;
            ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(buffer.put())) || !buffer) return false;
            BYTE* data = nullptr;
            DWORD maxLength = 0;
            DWORD currentLength = 0;
            if (FAILED(buffer->Lock(&data, &maxLength, &currentLength))) return false;
            if (data && currentLength > 0) raw.insert(raw.end(), data, data + currentLength);
            buffer->Unlock();
            if (raw.size() > static_cast<size_t>(256) * 1024 * 1024) return false;
        } else {
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            if (++emptyReads > 1024) return false;
            continue;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }

    return convertToMono44100(raw, fmt, out);
}

// ---------------------------------------------------------------------------
// Decoded sounds and loop slices
// ---------------------------------------------------------------------------

struct DecodedSound {
    std::vector<int16_t> pcm;
    uint32_t sampleRate = kEngineRate;
    size_t loopStart = 0;
    size_t loopFrames = 0;
    bool loopValid = false;

    bool loaded() const noexcept { return !pcm.empty() && sampleRate > 0; }
    const int16_t* loopData() const noexcept { return loopValid ? pcm.data() + loopStart : pcm.data(); }
    size_t loopLength() const noexcept { return loopValid ? loopFrames : pcm.size(); }
};

void buildLoopSlice(int soundId, DecodedSound& sound) {
    sound.loopStart = 0;
    sound.loopFrames = 0;
    sound.loopValid = false;
    if (!sound.loaded() || kLoopDuration[soundId] <= 0.0) return;

    const long long total = static_cast<long long>(sound.pcm.size());
    const long long rate = static_cast<long long>(sound.sampleRate);
    long long start = std::llround(kLoopStart[soundId] * static_cast<double>(rate));
    start = std::clamp(start, 0LL, std::max(0LL, total - 1));
    const long long desiredEnd = std::llround((kLoopStart[soundId] + kLoopDuration[soundId]) * static_cast<double>(rate));
    const long long end = std::min(total, std::max(start + 1, desiredEnd));
    const long long count = end - start;
    if (count > 0) {
        sound.loopStart = static_cast<size_t>(start);
        sound.loopFrames = static_cast<size_t>(count);
        sound.loopValid = true;
    }
}

// ---------------------------------------------------------------------------
// XAudio2 backend (loaded dynamically so a missing DLL never blocks launch)
// ---------------------------------------------------------------------------

using XAudio2CreateFn = HRESULT (WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);

struct AudioBackend {
    HMODULE module = nullptr;
    IXAudio2* xaudio = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* oneShot[kOneShotVoices] = {};
    IXAudio2SourceVoice* fall = nullptr;
    IXAudio2SourceVoice* loops[kLoopChannelCount] = {};
    bool ready = false;
};

void destroySourceVoice(IXAudio2SourceVoice*& voice) noexcept {
    if (!voice) return;
    voice->Stop(0, 0);
    voice->FlushSourceBuffers();
    voice->DestroyVoice();
    voice = nullptr;
}

struct LoopChannel {
    bool isPlaying = false;
    float currentGain = 0.0f;
    float targetGain = 0.0f;
    double fadeDuration = 0.2;
    float currentRate = 1.0f;
};

} // namespace

// ---------------------------------------------------------------------------
// Audio::Impl
// ---------------------------------------------------------------------------

struct Audio::Impl {
    Impl();
    ~Impl();

    void update(CatClip clip, const std::vector<CatSoundCue>& cues, CatCoat coat, bool enabled, double volume);
    void preview(CatSoundCue cue, CatCoat coat, bool enabled, double volume);
    void stop();
    bool volumeChanged(float& volume, bool& muted);
    int loadedCount() const noexcept { return loadedCount_; }

private:
    void setMix(CatCoat coat, double volume);
    void loadAllAssets();
    bool ensureBackend(double now);
    void releaseBackend() noexcept;
    void resetLoopChannels() noexcept;
    void loseBackend(double now) noexcept;

    bool submitVoice(IXAudio2SourceVoice* voice, const int16_t* data, size_t frames, bool loop, float volume, float rate);
    float coatRate() const noexcept;
    float randomUnit();
    int randomBit();

    void playOneShot(SoundId sound, float rate, float vary, float gain, GroupId group, double gap, double now);
    void playFall(double now);
    void stopFallVoice() noexcept;
    void triggerPurrPreview(double now);
    void processCue(const CatSoundCue& cue, double now);

    void setLoop(LoopId loopId, bool active, float rate, double fadeIn, double fadeOut, double now);
    void advanceLoopFades(double dt);
    void fadeOutAllLoops(bool immediate) noexcept;

    bool createEnumerator();
    bool refreshDefaultEndpoint(double now, bool& rebound);
    bool readEndpointVolume(float& volume, bool& muted) const;

    std::array<DecodedSound, kSoundCount> sounds_{};
    int loadedCount_ = 0;

    AudioBackend backend_{};
    bool backendUnavailable_ = false;
    double nextBackendAttempt_ = 0.0;
    float masterVolume_ = 0.65f;

    std::array<LoopChannel, kLoopChannelCount> loops_{};
    int nextVoiceIndex_ = 0;
    bool fallPlaying_ = false;

    int meowCursor_ = 0;
    std::mt19937 rng_;
    std::array<double, kGroupCount> lastGroup_{};

    int lastSyncedClip_ = -1;
    double sleepEnteredAt_ = -1e100;
    double lastTickTime_ = 0.0;
    CatCoat coat_ = CatCoat::black;

    ComPtr<IMMDeviceEnumerator> mmEnumerator_;
    ComPtr<IAudioEndpointVolume> endpointVolume_;
    std::wstring endpointId_;
    float lastVolume_ = 0.5f;
    bool lastMuted_ = false;
    bool haveBaseline_ = false;
    double nextDeviceRefresh_ = 0.0;
    double nextBindAttempt_ = 0.0;
};

Audio::Impl::Impl() {
    lastGroup_.fill(-1e100);

    std::random_device rd;
    const uint64_t t = static_cast<uint64_t>(nowSeconds() * 1000000.0);
    const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()) ^ t;
    rng_.seed(static_cast<std::mt19937::result_type>(seed ^ (seed >> 32)));

    loadAllAssets();

    // Create the XAudio2 graph up front so update() never has to open the
    // audio device on a normal tick. No buffer is submitted or started here.
    if (loadedCount_ > 0) ensureBackend(nowSeconds());

    try {
        bool rebound = false;
        refreshDefaultEndpoint(nowSeconds(), rebound);
    } catch (...) {
        endpointVolume_.reset();
        mmEnumerator_.reset();
    }
}

Audio::Impl::~Impl() {
    releaseBackend();
    endpointVolume_.reset();
    mmEnumerator_.reset();
}

// ------------------------------ asset loading ------------------------------

void Audio::Impl::loadAllAssets() {
    loadedCount_ = 0;
    MfApi mf;
    if (!mf.load()) return;
    if (FAILED(mf.startup(MF_VERSION, MFSTARTUP_LITE))) return;

    const HMODULE module = GetModuleHandleW(nullptr);
    for (int i = 0; i < kSoundCount; ++i) {
        try {
            const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(kResourceFirstId + i), RT_RCDATA);
            if (!resource) continue;
            const DWORD size = SizeofResource(module, resource);
            if (size == 0) continue;
            const HGLOBAL loaded = LoadResource(module, resource);
            if (!loaded) continue;
            const void* data = LockResource(loaded);
            if (!data) continue;

            const BYTE* begin = static_cast<const BYTE*>(data);
            std::vector<BYTE> mp3(begin, begin + size);
            std::vector<int16_t> pcm;
            if (!decodeMp3(mf, mp3, pcm) || pcm.empty()) continue;

            DecodedSound& sound = sounds_[static_cast<size_t>(i)];
            sound.pcm = std::move(pcm);
            sound.sampleRate = kEngineRate;
            buildLoopSlice(i, sound);
            ++loadedCount_;
        } catch (...) {
            // A single bad resource must not prevent the other sounds from loading.
            continue;
        }
    }

    mf.shutdown();
}

// ------------------------------ XAudio2 backend ----------------------------

void Audio::Impl::releaseBackend() noexcept {
    for (IXAudio2SourceVoice*& voice : backend_.oneShot) destroySourceVoice(voice);
    destroySourceVoice(backend_.fall);
    for (IXAudio2SourceVoice*& voice : backend_.loops) destroySourceVoice(voice);
    if (backend_.master) {
        backend_.master->DestroyVoice();
        backend_.master = nullptr;
    }
    if (backend_.xaudio) {
        backend_.xaudio->Release();
        backend_.xaudio = nullptr;
    }
    if (backend_.module) {
        FreeLibrary(backend_.module);
        backend_.module = nullptr;
    }
    backend_.ready = false;
}

void Audio::Impl::resetLoopChannels() noexcept {
    for (LoopChannel& channel : loops_) {
        channel.isPlaying = false;
        channel.currentGain = 0.0f;
        channel.targetGain = 0.0f;
        channel.fadeDuration = 0.2;
        channel.currentRate = 1.0f;
    }
}

void Audio::Impl::loseBackend(double now) noexcept {
    releaseBackend();
    resetLoopChannels();
    fallPlaying_ = false;
    backendUnavailable_ = true;
    nextBackendAttempt_ = now + 2.0;
}

bool Audio::Impl::ensureBackend(double now) {
    if (backend_.ready) return true;
    if (backendUnavailable_ && now < nextBackendAttempt_) return false;

    releaseBackend();

    HMODULE module = LoadLibraryW(L"xaudio2_8.dll");
    if (!module) module = LoadLibraryW(L"xaudio2_9.dll");
    if (!module) {
        backendUnavailable_ = true;
        nextBackendAttempt_ = now + 2.0;
        return false;
    }

    XAudio2CreateFn createFn = nullptr;
    loadProc(module, "XAudio2Create", createFn);
    if (!createFn) {
        FreeLibrary(module);
        backendUnavailable_ = true;
        nextBackendAttempt_ = now + 2.0;
        return false;
    }

    IXAudio2* xaudio = nullptr;
    HRESULT hr = createFn(&xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr) || !xaudio) {
        if (xaudio) xaudio->Release();
        FreeLibrary(module);
        backendUnavailable_ = true;
        nextBackendAttempt_ = now + 2.0;
        return false;
    }

    backend_.module = module;
    backend_.xaudio = xaudio;

    hr = xaudio->CreateMasteringVoice(
        &backend_.master,
        2,
        kEngineRate,
        0,
        nullptr,
        nullptr,
        AudioCategory_GameEffects);
    if (FAILED(hr) || !backend_.master) {
        loseBackend(now);
        return false;
    }

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = kEngineRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;

    bool ok = true;
    for (int i = 0; i < kOneShotVoices && ok; ++i) {
        if (FAILED(xaudio->CreateSourceVoice(&backend_.oneShot[i], &format, 0, 4.0f))) ok = false;
    }
    if (ok && FAILED(xaudio->CreateSourceVoice(&backend_.fall, &format, 0, 4.0f))) ok = false;
    for (int i = 0; i < kLoopChannelCount && ok; ++i) {
        if (FAILED(xaudio->CreateSourceVoice(&backend_.loops[i], &format, 0, 4.0f))) ok = false;
    }
    if (!ok) {
        loseBackend(now);
        return false;
    }

    backend_.master->SetVolume(masterVolume_);
    backend_.ready = true;
    backendUnavailable_ = false;
    nextBackendAttempt_ = 0.0;
    return true;
}

bool Audio::Impl::submitVoice(IXAudio2SourceVoice* voice, const int16_t* data, size_t frames, bool loop, float volume, float rate) {
    if (!voice || !data || frames == 0) return false;
    if (frames > static_cast<size_t>(std::numeric_limits<UINT32>::max() / sizeof(int16_t))) return false;

    if (FAILED(voice->Stop(0, 0))) return false;
    if (FAILED(voice->FlushSourceBuffers())) return false;
    if (FAILED(voice->SetFrequencyRatio(rate))) return false;
    if (FAILED(voice->SetVolume(volume))) return false;

    XAUDIO2_BUFFER buffer{};
    buffer.Flags = loop ? 0 : XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(frames * sizeof(int16_t));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(data);
    buffer.PlayBegin = 0;
    buffer.PlayLength = static_cast<UINT32>(frames);
    if (loop) {
        buffer.LoopBegin = 0;
        buffer.LoopLength = static_cast<UINT32>(frames);
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
    }

    if (FAILED(voice->SubmitSourceBuffer(&buffer, nullptr))) return false;
    if (FAILED(voice->Start(0, 0))) return false;
    return true;
}

// ------------------------------ voice helpers ------------------------------

float Audio::Impl::coatRate() const noexcept {
    switch (coat_) {
    case CatCoat::black:
        return 1.06f;
    case CatCoat::orange:
        return 0.88f;
    case CatCoat::tuxedo:
        return 1.04f;
    case CatCoat::white:
        return 1.08f;
    case CatCoat::gray:
        return 0.96f;
    case CatCoat::ragdoll: return 1.02f;
    case CatCoat::calico: return 1.05f;
    case CatCoat::goldenShaded: return 0.94f;
    case CatCoat::silverShaded: return 0.98f;
    case CatCoat::siamese: return 1.03f;
    case CatCoat::abyssinian: return 1.01f;
    case CatCoat::blackTabby: return 0.97f;
    }
    return 1.0f;
}

float Audio::Impl::randomUnit() {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_);
}

int Audio::Impl::randomBit() {
    return std::uniform_int_distribution<int>(0, 1)(rng_);
}

void Audio::Impl::playOneShot(SoundId sound, float rate, float vary, float gain, GroupId group, double gap, double now) {
    const DecodedSound& decoded = sounds_[static_cast<size_t>(sound)];
    if (!decoded.loaded()) return;
    if (!ensureBackend(now)) return;
    if (now - lastGroup_[static_cast<size_t>(group)] < gap) return;
    lastGroup_[static_cast<size_t>(group)] = now;

    const float jitter = 1.0f + (randomUnit() - 0.5f) * vary;
    const float playbackRate = std::clamp(rate * jitter, 0.5f, 2.0f);

    const int slot = nextVoiceIndex_;
    nextVoiceIndex_ = (nextVoiceIndex_ + 1) % kOneShotVoices;
    if (!submitVoice(backend_.oneShot[slot], decoded.pcm.data(), decoded.pcm.size(), false, gain, playbackRate)) {
        loseBackend(now);
    }
}

void Audio::Impl::playFall(double now) {
    const DecodedSound& decoded = sounds_[SoundFall];
    if (!decoded.loaded()) return;
    if (!ensureBackend(now)) return;
    if (now - lastGroup_[GroupFall] < 0.15) return;
    lastGroup_[GroupFall] = now;

    fallPlaying_ = true;
    if (!submitVoice(backend_.fall, decoded.pcm.data(), decoded.pcm.size(), false, 1.0f, 1.0f)) {
        loseBackend(now);
    }
}

void Audio::Impl::stopFallVoice() noexcept {
    if (!fallPlaying_) return;
    if (backend_.ready && backend_.fall) {
        backend_.fall->Stop(0, 0);
        backend_.fall->FlushSourceBuffers();
    }
    fallPlaying_ = false;
}

void Audio::Impl::triggerPurrPreview(double now) {
    const DecodedSound& decoded = sounds_[SoundPurr];
    if (!decoded.loaded()) return;
    if (!ensureBackend(now)) return;

    const int slot = nextVoiceIndex_;
    nextVoiceIndex_ = (nextVoiceIndex_ + 1) % kOneShotVoices;

    const float rate = coatRate();
    const int16_t* data = decoded.loopData();
    size_t frames = decoded.loopLength();
    if (!data || frames == 0) return;

    // Swift stops this one-shot preview after 2.4 s wall-clock time. Limiting the
    // submitted buffer to the same amount of source material gives the exact
    // audible duration without needing a timer or per-tick bookkeeping.
    const size_t previewFrames = static_cast<size_t>(
        std::max<long long>(1, std::llround(kPurrPreviewSeconds * static_cast<double>(rate) * static_cast<double>(kEngineRate))));
    if (frames > previewFrames) frames = previewFrames;

    if (!submitVoice(backend_.oneShot[slot], data, frames, false, 0.9f, rate)) {
        loseBackend(now);
    }
}

void Audio::Impl::processCue(const CatSoundCue& cue, double now) {
    switch (cue.kind) {
    case CatSoundCue::meow: {
        const bool loud = cue.value > 0.90;
        SoundId chosen;
        if (loud) {
            // Exact non-repeating advance: p = (p + 1 + floor(random * 2)) % len.
            meowCursor_ = (meowCursor_ + 1 + randomBit()) % 4;
            chosen = static_cast<SoundId>(SoundMeow1 + meowCursor_);
        } else {
            chosen = randomBit() == 0 ? SoundMew1 : SoundMew2;
        }
        playOneShot(chosen, coatRate(), 0.10f, 1.0f, GroupMeow, loud ? 0.70 : 0.35, now);
        break;
    }
    case CatSoundCue::pawTap: {
        const bool both = cue.value >= 0.95;
        const SoundId chosen = both ? SoundPats : SoundPat;
        playOneShot(chosen, 1.0f, 0.16f, 1.0f, both ? GroupPats : GroupPat, 0.04, now);
        break;
    }
    case CatSoundCue::spinDizzy:
        playFall(now);
        break;
    case CatSoundCue::purr:
        triggerPurrPreview(now);
        break;
    case CatSoundCue::rollWhoosh:
        playOneShot(SoundRoll, 1.0f, 0.08f, 0.85f, GroupRollOneShot, 0.25, now);
        break;
    case CatSoundCue::wakeStretch: {
        const SoundId chosen = randomBit() == 0 ? SoundMew1 : SoundMew2;
        playOneShot(chosen, coatRate(), 0.10f, 0.55f, GroupWake, 0.40, now);
        break;
    }
    default:
        break;
    }
}

// ------------------------------ loops --------------------------------------

void Audio::Impl::setLoop(LoopId loopId, bool active, float rate, double fadeIn, double fadeOut, double now) {
    const int index = static_cast<int>(loopId);
    LoopChannel& channel = loops_[static_cast<size_t>(index)];
    const DecodedSound& decoded = sounds_[static_cast<size_t>(kLoopSound[index])];

    if (active) {
        if (!channel.isPlaying) {
            if (!decoded.loaded()) return;
            const int16_t* data = decoded.loopData();
            const size_t frames = decoded.loopLength();
            if (!data || frames == 0) return;
            if (!ensureBackend(now)) return;

            IXAudio2SourceVoice* voice = backend_.loops[index];
            channel.currentGain = 0.001f;
            if (!submitVoice(voice, data, frames, true, channel.currentGain, rate)) {
                loseBackend(now);
                return;
            }
            channel.currentRate = rate;
            channel.isPlaying = true;
        } else if (std::fabs(channel.currentRate - rate) > 0.005f) {
            IXAudio2SourceVoice* voice = backend_.loops[index];
            if (voice && SUCCEEDED(voice->SetFrequencyRatio(rate))) {
                channel.currentRate = rate;
            } else if (voice) {
                loseBackend(now);
                return;
            }
        }
        channel.targetGain = 1.0f;
        channel.fadeDuration = std::max(0.02, fadeIn);
    } else if (channel.isPlaying) {
        channel.targetGain = 0.0f;
        channel.fadeDuration = std::max(0.02, fadeOut);
    }
}

void Audio::Impl::advanceLoopFades(double dt) {
    for (int i = 0; i < kLoopChannelCount; ++i) {
        LoopChannel& channel = loops_[static_cast<size_t>(i)];
        if (!channel.isPlaying) continue;

        IXAudio2SourceVoice* voice = backend_.ready ? backend_.loops[i] : nullptr;
        if (!voice) {
            channel.isPlaying = false;
            channel.currentGain = 0.0f;
            channel.targetGain = 0.0f;
            continue;
        }

        if (channel.targetGain > channel.currentGain) {
            const float step = static_cast<float>(dt / std::max(0.02, channel.fadeDuration));
            channel.currentGain = std::min(channel.targetGain, channel.currentGain + step);
            voice->SetVolume(channel.currentGain);
        } else if (channel.targetGain < channel.currentGain) {
            // Smooth exponential tail matching WebAudio setTargetAtTime(0, now, out / 3).
            const double tau = std::max(0.015, channel.fadeDuration / 3.0);
            channel.currentGain *= static_cast<float>(std::exp(-dt / tau));
            if (channel.currentGain < 0.003f) {
                channel.currentGain = 0.0f;
                voice->SetVolume(0.0f);
                voice->Stop(0, 0);
                voice->FlushSourceBuffers();
                channel.isPlaying = false;
            } else {
                voice->SetVolume(channel.currentGain);
            }
        }
    }
}

void Audio::Impl::fadeOutAllLoops(bool immediate) noexcept {
    for (int i = 0; i < kLoopChannelCount; ++i) {
        LoopChannel& channel = loops_[static_cast<size_t>(i)];
        if (!channel.isPlaying) continue;
        if (immediate) {
            if (backend_.ready && backend_.loops[i]) {
                backend_.loops[i]->Stop(0, 0);
                backend_.loops[i]->FlushSourceBuffers();
            }
            channel.isPlaying = false;
            channel.currentGain = 0.0f;
            channel.targetGain = 0.0f;
        } else {
            channel.targetGain = 0.0f;
            channel.fadeDuration = 0.15;
        }
    }
}

// ------------------------------ public controls ----------------------------

void Audio::Impl::setMix(CatCoat coat, double volume) {
    coat_ = coat;
    masterVolume_ = std::isfinite(volume) ? static_cast<float>(std::clamp(volume, 0.0, 1.0)) : 0.0f;
    if (backend_.ready && backend_.master) backend_.master->SetVolume(masterVolume_);
}

void Audio::Impl::preview(CatSoundCue cue, CatCoat coat, bool enabled, double volume) {
    setMix(coat, volume);
    if (enabled && masterVolume_ > 0.01f) processCue(cue, nowSeconds());
}

void Audio::Impl::update(CatClip clip, const std::vector<CatSoundCue>& cues, CatCoat coat, bool enabled, double volume) {
    const double now = nowSeconds();
    const double rawDt = lastTickTime_ > 0.0 ? (now - lastTickTime_) : (1.0 / 60.0);
    const double dt = std::clamp(rawDt, 1.0 / 240.0, 0.1);
    lastTickTime_ = now;

    setMix(coat, volume);

    // Matches SoundEngine.syncState's inactive guard (enabled and volume > 0.01).
    if (!enabled || masterVolume_ <= 0.01f) {
        if (lastSyncedClip_ != -1) lastSyncedClip_ = -1;
        fadeOutAllLoops(!enabled);
        stopFallVoice();
        advanceLoopFades(dt);
        return;
    }

    const int clipIndex = static_cast<int>(clip);
    const int previous = lastSyncedClip_;
    if (clipIndex != lastSyncedClip_) {
        lastSyncedClip_ = clipIndex;

        const bool isGrabNow = clip == CatClip::stretch || clip == CatClip::drag;
        const bool wasGrabPrev = previous == static_cast<int>(CatClip::stretch) || previous == static_cast<int>(CatClip::drag);
        if (isGrabNow && !wasGrabPrev) {
            playOneShot(SoundRub, 1.0f, 0.10f, 1.0f, GroupRub, 0.06, now);
        } else if (wasGrabPrev && !isGrabNow && clip != CatClip::spinAndFall) {
            playOneShot(SoundDrop, 1.0f, 0.10f, 1.0f, GroupDrop, 0.06, now);
        }

        if (clip == CatClip::spinAndFall) {
            playFall(now);
        } else if (previous == static_cast<int>(CatClip::spinAndFall)) {
            stopFallVoice();
        }

        if (clip == CatClip::sleep) sleepEnteredAt_ = now;
    }

    const float rate = coatRate();
    setLoop(LoopPurr, clip == CatClip::purrAndTurn, rate, 0.35, 0.60, now);
    setLoop(LoopRoll, clip == CatClip::roll, 1.0f, 0.08, 0.12, now);
    setLoop(LoopSleep, clip == CatClip::sleep && (now - sleepEnteredAt_) < 14.0, rate, 1.20, 1.60, now);

    advanceLoopFades(dt);

    // Match AppDelegate: purr, roll and fall already follow the clip above.
    // Inspector previews bypass this filter and can play any individual cue.
    for (const auto& cue : cues) {
        if (cue.kind == CatSoundCue::meow || cue.kind == CatSoundCue::pawTap ||
            cue.kind == CatSoundCue::wakeStretch) processCue(cue, now);
    }
}

void Audio::Impl::stop() {
    lastSyncedClip_ = -1;
    fallPlaying_ = false;
    for (IXAudio2SourceVoice* voice : backend_.oneShot) {
        if (voice) {
            voice->Stop(0, 0);
            voice->FlushSourceBuffers();
        }
    }
    if (backend_.fall) {
        backend_.fall->Stop(0, 0);
        backend_.fall->FlushSourceBuffers();
    }
    for (IXAudio2SourceVoice* voice : backend_.loops) {
        if (voice) {
            voice->Stop(0, 0);
            voice->FlushSourceBuffers();
        }
    }
    resetLoopChannels();
    lastTickTime_ = 0.0;
}

// ------------------------------ Core Audio watcher -------------------------

bool Audio::Impl::createEnumerator() {
    if (mmEnumerator_) return true;
    const HRESULT hr = CoCreateInstance(
        kClsidMMDeviceEnumerator,
        nullptr,
        CLSCTX_INPROC_SERVER,
        kIidMMDeviceEnumerator,
        reinterpret_cast<void**>(mmEnumerator_.put()));
    return SUCCEEDED(hr) && static_cast<bool>(mmEnumerator_);
}

bool Audio::Impl::readEndpointVolume(float& volume, bool& muted) const {
    if (!endpointVolume_) return false;
    float level = 0.0f;
    BOOL mute = FALSE;
    if (FAILED(endpointVolume_->GetMasterVolumeLevelScalar(&level))) return false;
    if (FAILED(endpointVolume_->GetMute(&mute))) return false;
    if (!std::isfinite(level)) return false;
    volume = std::clamp(level, 0.0f, 1.0f);
    muted = mute != FALSE;
    return true;
}

bool Audio::Impl::refreshDefaultEndpoint(double now, bool& rebound) {
    rebound = false;
    if (!createEnumerator()) {
        nextBindAttempt_ = now + 2.0;
        return false;
    }
    nextDeviceRefresh_ = now + 4.0;

    ComPtr<IMMDevice> device;
    HRESULT hr = mmEnumerator_->GetDefaultAudioEndpoint(eRender, eConsole, device.put());
    if (FAILED(hr) || !device) {
        endpointVolume_.reset();
        endpointId_.clear();
        haveBaseline_ = false;
        nextBindAttempt_ = now + 1.0;
        return false;
    }

    LPWSTR rawId = nullptr;
    hr = device->GetId(&rawId);
    if (FAILED(hr) || !rawId) {
        if (rawId) CoTaskMemFree(rawId);
        endpointVolume_.reset();
        endpointId_.clear();
        haveBaseline_ = false;
        nextBindAttempt_ = now + 1.0;
        return false;
    }
    std::wstring deviceId(rawId);
    CoTaskMemFree(rawId);

    // A periodic check of the same default device leaves the existing endpoint
    // and its baseline untouched.
    if (endpointVolume_ && haveBaseline_ && deviceId == endpointId_) {
        nextBindAttempt_ = 0.0;
        return true;
    }

    ComPtr<IAudioEndpointVolume> volume;
    hr = device->Activate(kIidAudioEndpointVolume, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(volume.put()));
    if (FAILED(hr) || !volume) {
        endpointVolume_.reset();
        endpointId_.clear();
        haveBaseline_ = false;
        nextBindAttempt_ = now + 1.0;
        return false;
    }

    endpointVolume_.reset(volume.release());
    endpointId_ = std::move(deviceId);
    haveBaseline_ = false;
    nextBindAttempt_ = 0.0;

    float level = 0.0f;
    bool mute = false;
    if (readEndpointVolume(level, mute)) {
        lastVolume_ = level;
        lastMuted_ = mute;
        haveBaseline_ = true;
    }
    rebound = true;
    return true;
}

bool Audio::Impl::volumeChanged(float& volume, bool& muted) {
    const double now = nowSeconds();

    if (!mmEnumerator_ || !endpointVolume_) {
        if (now < nextBindAttempt_) return false;
        bool rebound = false;
        if (!refreshDefaultEndpoint(now, rebound)) return false;
        float level = 0.0f;
        bool mute = false;
        if (readEndpointVolume(level, mute)) {
            volume = level;
            muted = mute;
        }
        return false;
    }

    if (now >= nextDeviceRefresh_) {
        bool rebound = false;
        if (!refreshDefaultEndpoint(now, rebound)) return false;
        if (rebound) {
            float level = 0.0f;
            bool mute = false;
            if (readEndpointVolume(level, mute)) {
                volume = level;
                muted = mute;
            }
            return false;
        }
    }

    float level = 0.0f;
    bool mute = false;
    if (!readEndpointVolume(level, mute)) {
        endpointVolume_.reset();
        haveBaseline_ = false;
        nextBindAttempt_ = now + 1.0;
        return false;
    }

    volume = level;
    muted = mute;
    if (!haveBaseline_) {
        lastVolume_ = level;
        lastMuted_ = mute;
        haveBaseline_ = true;
        return false;
    }

    // Same 0.004 scalar threshold and mute edge as VolumeMonitor.swift.
    if (mute != lastMuted_ || std::fabs(level - lastVolume_) > 0.004f) {
        lastVolume_ = level;
        lastMuted_ = mute;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Audio facade
// ---------------------------------------------------------------------------

Audio::Audio() : impl_(std::make_unique<Impl>()) {}
Audio::~Audio() = default;

void Audio::update(CatClip clip, const std::vector<CatSoundCue>& cues, CatCoat coat, bool enabled, double volume) {
    if (impl_) impl_->update(clip, cues, coat, enabled, volume);
}

void Audio::preview(CatSoundCue cue, CatCoat coat, bool enabled, double volume) {
    if (impl_) impl_->preview(cue, coat, enabled, volume);
}

void Audio::stop() {
    if (impl_) impl_->stop();
}

bool Audio::volumeChanged(float& volume, bool& muted) {
    return impl_ ? impl_->volumeChanged(volume, muted) : false;
}

int Audio::loadedCount() const {
    return impl_ ? impl_->loadedCount() : 0;
}

} // namespace cat
