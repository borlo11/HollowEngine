#include "Engine/Assets/ImageLoader.h"

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/ImageContainer.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace hollow {
namespace {

using Microsoft::WRL::ComPtr;

// Local copies of the few WIC identifiers used here (values from wincodec.h). Referencing the
// SDK's GUID objects would make the link depend on how a toolchain's import library exposes
// them; constants defined in this file cannot be missing at link time. HollowImageLoaderTests
// decodes a PNG, a JPEG and a BMP and rejects a GIF, which fails if any value here were wrong.
constexpr GUID kClsidWicImagingFactory = {0xcacaf262, 0x9370, 0x4615,
    {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};
constexpr GUID kContainerFormatBmp = {0x0af1d87e, 0xfcfe, 0x4188,
    {0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3}};
constexpr GUID kContainerFormatPng = {0x1b7cfaf4, 0x713f, 0x473c,
    {0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf}};
constexpr GUID kContainerFormatJpeg = {0x19e4a5aa, 0x5662, 0x4fc5,
    {0xa0, 0xc0, 0x17, 0x58, 0x02, 0x8e, 0x10, 0x57}};
constexpr GUID kPixelFormat32bppRgba = {0xf5c7ad2d, 0x6a8d, 0x43dd,
    {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}};

// Keeps COM initialized on the calling thread for the lifetime of one decode.
class ComScope final {
public:
    ComScope() noexcept {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (result == RPC_E_CHANGED_MODE) {
            // The thread already runs an STA (SDL initializes one); WIC works in either model,
            // and we must not balance a call that did not succeed.
            status_ = S_OK;
        } else {
            status_ = result;
            owns_ = SUCCEEDED(result);
        }
    }
    ~ComScope() {
        if (owns_) {
            CoUninitialize();
        }
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

    [[nodiscard]] HRESULT Status() const noexcept { return status_; }

private:
    HRESULT status_ = S_OK;
    bool owns_ = false;
};

std::string DescribeHresult(HRESULT result) {
    const auto code = static_cast<std::uint32_t>(result);
    const char* name = nullptr;
    switch (code) {
    case 0x80070002u: name = "file not found"; break;
    case 0x80070003u: name = "path not found"; break;
    case 0x80070005u: name = "access denied"; break;
    case 0x80070020u: name = "file is in use by another process"; break;
    case 0x88982F04u: name = "WINCODEC_ERR_WRONGSTATE"; break;
    case 0x88982F07u: name = "WINCODEC_ERR_UNKNOWNIMAGEFORMAT"; break;
    case 0x88982F50u: name = "WINCODEC_ERR_COMPONENTNOTFOUND: no decoder recognizes this data"; break;
    case 0x88982F51u: name = "WINCODEC_ERR_IMAGESIZEOUTOFRANGE"; break;
    case 0x88982F60u: name = "WINCODEC_ERR_BADIMAGE: the image data is corrupt"; break;
    case 0x88982F61u: name = "WINCODEC_ERR_BADHEADER: the image header is corrupt"; break;
    case 0x88982F62u: name = "WINCODEC_ERR_FRAMEMISSING"; break;
    case 0x88982F70u: name = "WINCODEC_ERR_BADSTREAMDATA: the image data is corrupt"; break;
    case 0x88982F72u: name = "WINCODEC_ERR_STREAMREAD: unexpected end of image data"; break;
    case 0x88982F80u: name = "WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT"; break;
    case 0x88982F81u: name = "WINCODEC_ERR_UNSUPPORTEDOPERATION"; break;
    default: break;
    }
    std::ostringstream text;
    text << "HRESULT 0x" << std::uppercase << std::hex << std::setfill('0') << std::setw(8) << code;
    if (name) {
        text << " (" << name << ')';
    }
    return text.str();
}

ErrorCode ClassifyDecodeFailure(HRESULT result) noexcept {
    switch (static_cast<std::uint32_t>(result)) {
    case 0x80070002u:
    case 0x80070003u:
        return ErrorCode::NotFound;
    case 0x80070005u:
    case 0x80070020u:
        return ErrorCode::IoError;
    case 0x88982F50u: // component not found: not an image any installed codec knows
    case 0x88982F07u:
        return ErrorCode::Unsupported;
    case 0x8007000Eu: // E_OUTOFMEMORY
        return ErrorCode::ResourceLimit;
    default:
        return ErrorCode::CorruptData;
    }
}

Error Fail(HRESULT result, std::string_view step, std::string_view source) {
    return MakeError(ClassifyDecodeFailure(result), std::string("Cannot load image '")
        + std::string(source) + "': " + std::string(step) + " failed (" + DescribeHresult(result) + ").");
}

Error FailPlain(ErrorCode code, std::string_view source, std::string_view reason) {
    return MakeError(code, std::string("Cannot load image '") + std::string(source) + "': "
        + std::string(reason));
}

Result<ImageData> DecodeFrame(IWICImagingFactory* factory, IWICBitmapDecoder* decoder,
        std::string_view source) {
    GUID container{};
    HRESULT result = decoder->GetContainerFormat(&container);
    if (FAILED(result)) {
        return Fail(result, "reading the container format", source);
    }
    if (!IsEqualGUID(container, kContainerFormatPng)
            && !IsEqualGUID(container, kContainerFormatJpeg)
            && !IsEqualGUID(container, kContainerFormatBmp)) {
        return FailPlain(ErrorCode::Unsupported, source,
            "unsupported image format; only PNG, JPEG and BMP are accepted.");
    }

    UINT frameCount = 0;
    result = decoder->GetFrameCount(&frameCount);
    if (FAILED(result)) {
        return Fail(result, "reading the frame count", source);
    }
    if (frameCount == 0) {
        return FailPlain(ErrorCode::CorruptData, source, "the file contains no image frame.");
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    result = decoder->GetFrame(0, frame.GetAddressOf());
    if (FAILED(result)) {
        return Fail(result, "opening the first frame", source);
    }

    UINT width = 0;
    UINT height = 0;
    result = frame->GetSize(&width, &height);
    if (FAILED(result)) {
        return Fail(result, "reading the image size", source);
    }
    const auto byteSize = ValidateImageSize(width, height);
    if (!byteSize) {
        return FailPlain(byteSize.GetError().code, source, byteSize.GetError().message);
    }

    ComPtr<IWICFormatConverter> converter;
    result = factory->CreateFormatConverter(converter.GetAddressOf());
    if (FAILED(result)) {
        return Fail(result, "creating the pixel format converter", source);
    }
    result = converter->Initialize(frame.Get(), kPixelFormat32bppRgba,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(result)) {
        return Fail(result, "converting to RGBA8", source);
    }

    ImageData image;
    image.width = width;
    image.height = height;
    image.pixels.resize(byteSize.Value());
    const UINT stride = width * 4u; // width <= 16384, so this cannot overflow
    result = converter->CopyPixels(nullptr, stride, static_cast<UINT>(image.pixels.size()),
        image.pixels.data());
    if (FAILED(result)) {
        return Fail(result, "decoding the pixel data", source);
    }
    return image;
}

} // namespace

Result<ImageData> LoadImageFile(const std::filesystem::path& file) {
    const std::string source = PathToUtf8(file);
    std::error_code fileError;
    const auto status = std::filesystem::status(file, fileError);
    if (fileError || !std::filesystem::exists(status)) {
        return FailPlain(ErrorCode::NotFound, source, "the file does not exist.");
    }
    if (!std::filesystem::is_regular_file(status)) {
        return FailPlain(ErrorCode::InvalidArgument, source, "the path is not a regular file.");
    }
    const std::uintmax_t size = std::filesystem::file_size(file, fileError);
    if (fileError) {
        return FailPlain(ErrorCode::IoError, source, "the file size cannot be read: " + fileError.message());
    }
    if (size > kMaxEncodedImageBytes) {
        return FailPlain(ErrorCode::ResourceLimit, source, "the file is " + std::to_string(size)
            + " bytes, larger than the " + std::to_string(kMaxEncodedImageBytes) + " byte limit.");
    }

    // The whole file is read once: the container is verified on these bytes (WIC itself accepts
    // truncated PNG and JPEG files, see ImageContainer.h) and the very same bytes are decoded.
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return FailPlain(ErrorCode::IoError, source, "the file cannot be opened for reading.");
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
        return FailPlain(ErrorCode::IoError, source, "the file could not be read completely.");
    }
    return DecodeImageMemory(bytes, source);
}

Result<ImageData> DecodeImageMemory(std::span<const std::uint8_t> bytes, std::string_view label) {
    const std::string source(label);
    if (bytes.empty()) {
        return FailPlain(ErrorCode::CorruptData, source, "the image data is empty.");
    }
    static_assert(kMaxEncodedImageBytes <= 0xFFFFFFFFull, "IWICStream::InitializeFromMemory takes a DWORD size");
    if (bytes.size() > kMaxEncodedImageBytes) {
        return FailPlain(ErrorCode::ResourceLimit, source, "the image data is " + std::to_string(bytes.size())
            + " bytes, larger than the " + std::to_string(kMaxEncodedImageBytes) + " byte limit.");
    }
    if (auto complete = VerifyImageContainer(bytes); !complete) {
        return FailPlain(complete.GetError().code, source, complete.GetError().message);
    }

    ComScope com;
    if (FAILED(com.Status())) {
        return Fail(com.Status(), "initializing COM", source);
    }
    ComPtr<IWICImagingFactory> factory;
    HRESULT result = CoCreateInstance(kClsidWicImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.GetAddressOf()));
    if (FAILED(result)) {
        return Fail(result, "creating the imaging factory", source);
    }
    ComPtr<IWICStream> stream;
    result = factory->CreateStream(stream.GetAddressOf());
    if (FAILED(result)) {
        return Fail(result, "creating the memory stream", source);
    }
    // WIC only reads from the buffer; the const_cast satisfies the non-const BYTE* signature.
    result = stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),
        static_cast<DWORD>(bytes.size()));
    if (FAILED(result)) {
        return Fail(result, "initializing the memory stream", source);
    }
    ComPtr<IWICBitmapDecoder> decoder;
    result = factory->CreateDecoderFromStream(stream.Get(), nullptr,
        WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf());
    if (FAILED(result)) {
        return Fail(result, "recognizing the image data", source);
    }
    return DecodeFrame(factory.Get(), decoder.Get(), source);
}

} // namespace hollow
