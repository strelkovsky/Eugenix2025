#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <process.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <format>
#include "Writer.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "delayimp.lib")

namespace Eugenix::Vulkan::Capture
{
    using Microsoft::WRL::ComPtr;

    static Result<> check(HRESULT hr, const char* operation)
    {
        if (FAILED(hr))
            return fail(ErrorKind::Asset, std::format("Capture {} failed (HRESULT 0x{:08X})", operation, DWORD(hr)));
        return {};
    }

    static Result<> directory(const std::filesystem::path& path)
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec)
            return fail(ErrorKind::Asset, "Cannot create capture directory");
        return {};
    }

    static Result<> screenshot(Job& job)
    {
        EX_TRY(directory(job.screenshot));
        ComPtr<IWICImagingFactory> factory;
        EX_TRY(check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory)), "WIC initialization"));
        ComPtr<IStream> stream;
        EX_TRY(check(SHCreateStreamOnFileEx(job.screenshot.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE |
                                            STGM_FAILIFTHERE, FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &stream),
                     "create PNG (use a new filename)"));
        ComPtr<IWICBitmapEncoder> encoder;
        EX_TRY(check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder"));
        EX_TRY(check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG stream"));
        ComPtr<IWICBitmapFrameEncode> frame;
        EX_TRY(check(encoder->CreateNewFrame(&frame, nullptr), "PNG frame"));
        EX_TRY(check(frame->Initialize(nullptr), "PNG initialization"));
        EX_TRY(check(frame->SetSize(job.width, job.height), "PNG size"));
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        EX_TRY(check(frame->SetPixelFormat(&format), "PNG format"));
        if (format != GUID_WICPixelFormat32bppBGRA)
            return fail(ErrorKind::Unsupported, "PNG encoder rejected BGRA");
        EX_TRY(check(frame->WritePixels(job.height, job.width * 4, UINT(job.pixels.size()), job.pixels.data()),
                     "PNG pixels"));
        EX_TRY(check(frame->Commit(), "PNG frame commit"));
        EX_TRY(check(encoder->Commit(), "PNG commit"));
        std::printf("Capture PNG | %u x %u | %ls\n", job.width, job.height, job.screenshot.c_str());
        return {};
    }

    class Movie
    {
        ComPtr<IMFSinkWriter> _writer;
        std::filesystem::path _path;
        DWORD _stream{};
        unsigned _width{}, _height{}, _frames{};
        bool _started{};

        Result<> open(const Job& job)
        {
            if (!_started)
            {
                // Windows N may lack the Media Feature Pack. PNG and normal rendering still work.
                static const bool available =
                    LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) &&
                    LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (!available)
                    return fail(ErrorKind::Unsupported, "MP4 recording needs the Windows Media Feature Pack");
                EX_TRY(check(MFStartup(MF_VERSION), "Media Foundation startup"));
                _started = true;
            }

            EX_TRY(directory(job.video));
            ComPtr<IMFByteStream> file;
            EX_TRY(check(MFCreateFile(MF_ACCESSMODE_WRITE, MF_OPENMODE_FAIL_IF_EXIST, MF_FILEFLAGS_NONE,
                                      job.video.c_str(), &file), "create MP4 (use a new filename)"));
            ComPtr<IMFAttributes> options;
            EX_TRY(check(MFCreateAttributes(&options, 1), "MP4 attributes"));
            EX_TRY(check(options->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE), "MP4 throttling"));
            ComPtr<IMFSinkWriter> writer;
            EX_TRY(check(MFCreateSinkWriterFromURL(job.video.c_str(), file.Get(), options.Get(), &writer), "MP4 sink"));

            // H.264 requires even dimensions. Duplicate the last column/row for odd window sizes.
            _width = (job.width + 1) & ~1u;
            _height = (job.height + 1) & ~1u;
            auto mediaType = [&](IMFMediaType* type, const GUID& subtype) -> Result<>
            {
                EX_TRY(check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "video type"));
                EX_TRY(check(type->SetGUID(MF_MT_SUBTYPE, subtype), "video subtype"));
                EX_TRY(check(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive), "interlace mode"));
                EX_TRY(check(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, _width, _height), "video size"));
                EX_TRY(check(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, job.fps, 1), "video rate"));
                return check(MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1), "pixel aspect");
            };
            ComPtr<IMFMediaType> output, input;
            EX_TRY(check(MFCreateMediaType(&output), "output type"));
            EX_TRY(mediaType(output.Get(), MFVideoFormat_H264));
            const auto bitrate = std::clamp<uint64_t>(uint64_t(_width) * _height * job.fps / 5, 2000000, 80000000);
            EX_TRY(check(output->SetUINT32(MF_MT_AVG_BITRATE, UINT32(bitrate)), "bitrate"));
            EX_TRY(check(writer->AddStream(output.Get(), &_stream), "H.264 stream"));
            EX_TRY(check(MFCreateMediaType(&input), "input type"));
            EX_TRY(mediaType(input.Get(), MFVideoFormat_RGB32));
            EX_TRY(check(writer->SetInputMediaType(_stream, input.Get(), nullptr), "H.264 input"));
            EX_TRY(check(writer->BeginWriting(), "start MP4"));
            _writer = std::move(writer);
            _path = job.video;
            _frames = 0;
            return {};
        }

      public:
        ~Movie()
        {
            (void)finish();
            if (_started)
                MFShutdown();
        }

        Result<> finish()
        {
            if (!_writer)
                return {};
            auto result = _writer->Finalize();
            _writer.Reset();
            EX_TRY(check(result, "finalize MP4"));
            std::printf("Capture MP4 | %u x %u | %u frames | %ls\n", _width, _height, _frames, _path.c_str());
            return {};
        }

        Result<> append(const Job& job)
        {
            if (_writer && job.video != _path)
                EX_TRY(finish());
            if (!_writer)
                EX_TRY(open(job));

            const DWORD bytes = _width * _height * 4;
            ComPtr<IMFMediaBuffer> buffer;
            EX_TRY(check(MFCreateMemoryBuffer(bytes, &buffer), "video buffer"));
            BYTE* target{};
            EX_TRY(check(buffer->Lock(&target, nullptr, nullptr), "lock video buffer"));
            // Media Foundation's default RGB32 representation is bottom-up BGRX.
            for (unsigned y = 0; y < _height; ++y)
            {
                const auto* row = job.pixels.data() + std::min(y, job.height - 1) * job.width * 4;
                auto* dst = target + (_height - 1 - y) * _width * 4;
                std::memcpy(dst, row, job.width * 4);
                if (job.width < _width)
                    std::memcpy(dst + job.width * 4, row + (job.width - 1) * 4, 4);
            }
            EX_TRY(check(buffer->Unlock(), "unlock video buffer"));
            EX_TRY(check(buffer->SetCurrentLength(bytes), "video buffer size"));
            ComPtr<IMFSample> sample;
            EX_TRY(check(MFCreateSample(&sample), "video sample"));
            EX_TRY(check(sample->AddBuffer(buffer.Get()), "video sample data"));
            const auto time = [&](uint64_t frame) { return LONGLONG(frame * 10000000 / job.fps); };
            EX_TRY(check(sample->SetSampleTime(time(job.index)), "video timestamp"));
            EX_TRY(check(sample->SetSampleDuration(time(job.index + 1) - time(job.index)), "video duration"));
            EX_TRY(check(_writer->WriteSample(_stream, sample.Get()), "write MP4"));
            ++_frames;
            return {};
        }
    };

    Writer::~Writer()
    {
        (void)finish();
    }

    Result<> Writer::push(Job job)
    {
        std::unique_lock lock(_mutex);
        if (!_worker)
        {
            _worker = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, run, this, 0, nullptr));
            if (!_worker)
                return fail(ErrorKind::Initialization, "Cannot start capture worker");
        }
        // Bounded backpressure keeps offline capture lossless even on a slow encoder.
        _changed.wait(lock, [&] { return _jobs.size() < 3 || !_result; });
        if (!_result)
            return _result;
        _jobs.push_back(std::move(job));
        _changed.notify_one();
        return {};
    }

    Result<> Writer::finish()
    {
        if (!_worker)
            return {};
        {
            std::lock_guard lock(_mutex);
            _stop = true;
        }
        _changed.notify_one();
        WaitForSingleObject(_worker, INFINITE);
        CloseHandle(_worker);
        _worker = nullptr;
        _stop = false;
        _jobs.clear();
        return std::exchange(_result, Result<>{});
    }

    unsigned __stdcall Writer::run(void* context)
    {
        static_cast<Writer*>(context)->encode();
        return 0;
    }

    void Writer::encode()
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto process = [&]() -> Result<>
        {
            EX_TRY(check(com, "COM initialization"));
            Movie movie;
            for (;;)
            {
                Job job;
                {
                    std::unique_lock lock(_mutex);
                    _changed.wait(lock, [&] { return _stop || !_jobs.empty(); });
                    if (_jobs.empty())
                        break;
                    job = std::move(_jobs.front());
                    _jobs.pop_front();
                    _changed.notify_one();
                }
                for (size_t i = 0; i < job.pixels.size(); i += 4)
                {
                    if (job.rgba)
                        std::swap(job.pixels[i], job.pixels[i + 2]);
                    // Swapchain alpha is not necessarily defined for an opaque surface.
                    job.pixels[i + 3] = 255;
                }
                if (!job.screenshot.empty())
                    EX_TRY(screenshot(job));
                if (!job.video.empty())
                    EX_TRY(movie.append(job));
            }
            return movie.finish();
        };
        auto result = process();
        if (SUCCEEDED(com))
            CoUninitialize();
        std::lock_guard lock(_mutex);
        _result = std::move(result);
        _changed.notify_all();
    }
} // namespace Eugenix::Vulkan::Capture
