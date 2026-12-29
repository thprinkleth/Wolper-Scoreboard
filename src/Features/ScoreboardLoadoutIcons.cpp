#include "ScoreboardLoadoutIcons.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <wincodec.h>
#include <wrl/client.h>

#include "src/Features/ScoreboardWidgets.h"
#include "src/Game/GameArtLoader.h"
#include "src/Overlay/OverlayTexture.h"

namespace {
    using Microsoft::WRL::ComPtr;
    using LoadoutCatalogue::Entry;

    // ImGui samples without mipmaps, so icons drawn in scoreboard rows use a
    // copy prescaled to twice their size; stronger minification would alias.
    constexpr UINT kThumbnailSize = static_cast<UINT>(ScoreboardWidgets::PortraitSize * 2.0f);
    constexpr UINT kMaxTextureSize = 4096;
    // Opaque rows this dark are letterboxing around card art.
    constexpr unsigned int kLetterboxLuminance = 24;

    struct Textures {
        OverlayTexture full;
        OverlayTexture thumbnail;
    };

    // Only the Present thread renders, so these need no lock.
    std::unordered_map<std::string, Textures> g_textures;
    IUnknown* g_device = nullptr;
    ComPtr<IWICImagingFactory> g_imagingFactory;

    // Item and card art is wider than tall, and a few cards letterbox it
    // inside a square texture. Icons show the centered square of the art.
    GamePackage::Image SquareArt(const GamePackage::Image& image) {
        const auto isLetterboxRow = [&](const unsigned int y) {
            for (unsigned int x = 0; x < image.width; ++x) {
                const std::uint8_t* pixel = image.pixels.data() + (static_cast<std::size_t>(y) * image.width + x) * 4;
                const unsigned int luminance = (299 * pixel[0] + 587 * pixel[1] + 114 * pixel[2]) / 1000;
                if (pixel[3] != 255 || luminance > kLetterboxLuminance) return false;
            }
            return true;
        };
        unsigned int top = 0;
        unsigned int bottom = image.height;
        while (top < bottom && isLetterboxRow(top))
            ++top;
        while (bottom > top && isLetterboxRow(bottom - 1))
            --bottom;
        if (top == bottom) {
            top = 0;
            bottom = image.height;
        }

        const unsigned int side = std::min(image.width, bottom - top);
        const unsigned int left = (image.width - side) / 2;
        top += (bottom - top - side) / 2;
        GamePackage::Image square{side, side, std::vector<std::uint8_t>(static_cast<std::size_t>(side) * side * 4)};
        for (unsigned int y = 0; y < side; ++y) {
            const auto source = image.pixels.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(top + y) * image.width + left) * 4);
            std::copy_n(source, static_cast<std::size_t>(side) * 4, square.pixels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * side * 4));
        }
        return square;
    }

    // The Master and Grandmaster emblems are taller than wide.
    GamePackage::Image PadToSquare(const GamePackage::Image& image) {
        const unsigned int side = std::max(image.width, image.height);
        const unsigned int left = (side - image.width) / 2;
        const unsigned int top = (side - image.height) / 2;
        GamePackage::Image square{side, side, std::vector<std::uint8_t>(static_cast<std::size_t>(side) * side * 4)};
        for (unsigned int y = 0; y < image.height; ++y) {
            const auto source = image.pixels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * image.width * 4);
            std::copy_n(source, static_cast<std::size_t>(image.width) * 4, square.pixels.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(top + y) * side + left) * 4));
        }
        return square;
    }

    bool EnsureImagingFactory() {
        if (g_imagingFactory) return true;
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE) return false;
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_imagingFactory)));
    }

    ComPtr<IWICFormatConverter> Convert(IWICBitmapSource* source, const WICPixelFormatGUID& format) {
        ComPtr<IWICFormatConverter> converter;
        if (!source || FAILED(g_imagingFactory->CreateFormatConverter(&converter))) return {};
        if (FAILED(converter->Initialize(source, format, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return {};
        return converter;
    }

    // Scales on premultiplied pixels so transparent medallion edges do not darken.
    ComPtr<IWICBitmapSource> ScaleToFit(IWICBitmapSource* source, const UINT maxSize) {
        UINT width = 0;
        UINT height = 0;
        const ComPtr<IWICFormatConverter> premultiplied = Convert(source, GUID_WICPixelFormat32bppPRGBA);
        ComPtr<IWICBitmapScaler> scaler;
        if (!premultiplied || FAILED(source->GetSize(&width, &height)) || width == 0 || height == 0) return {};
        if (FAILED(g_imagingFactory->CreateBitmapScaler(&scaler))) return {};
        const double scale = static_cast<double>(maxSize) / std::max(width, height);
        const UINT scaledWidth = std::max(1u, static_cast<UINT>(std::lround(width * scale)));
        const UINT scaledHeight = std::max(1u, static_cast<UINT>(std::lround(height * scale)));
        if (FAILED(scaler->Initialize(premultiplied.Get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant))) return {};
        return Convert(scaler.Get(), GUID_WICPixelFormat32bppRGBA);
    }

    // Uploads RGBA pixels as an immutable texture.
    OverlayTexture CreateTexture(IWICBitmapSource* rgba) {
        UINT width = 0;
        UINT height = 0;
        if (!rgba || FAILED(rgba->GetSize(&width, &height)) || width == 0 || height == 0 || width > kMaxTextureSize || height > kMaxTextureSize) return {};
        std::vector<BYTE> pixels(static_cast<size_t>(width) * height * 4);
        if (FAILED(rgba->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return {};
        return OverlayTexture::Create(pixels.data(), width, height);
    }

    Textures CreateTextures(IWICBitmapSource* rgba) {
        Textures textures;
        UINT width = 0;
        UINT height = 0;
        if (!rgba || FAILED(rgba->GetSize(&width, &height))) return textures;
        textures.full = CreateTexture(rgba);
        if (width > kThumbnailSize || height > kThumbnailSize) textures.thumbnail = CreateTexture(ScaleToFit(rgba, kThumbnailSize).Get());
        return textures;
    }

    Textures CreateGameArtTextures(GamePackage::Image image) {
        ComPtr<IWICBitmap> bitmap;
        const UINT stride = image.width * 4;
        if (FAILED(g_imagingFactory->CreateBitmapFromMemory(image.width, image.height, GUID_WICPixelFormat32bppRGBA, stride, static_cast<UINT>(image.pixels.size()), image.pixels.data(), &bitmap))) return {};
        return CreateTextures(bitmap.Get());
    }

    ScoreboardLoadoutIcons::Icon GameArt(const std::string& package, const std::string& texture, GamePackage::Image (*toSquare)(const GamePackage::Image&), const float drawSize) {
        if (IUnknown* device = OverlayTexture::CurrentDevice(); device != g_device) {
            g_textures.clear();
            g_device = device;
        }
        if (!g_device || !EnsureImagingFactory()) return {};

        std::string key = package + '/' + texture;
        auto cached = g_textures.find(key);
        if (cached == g_textures.end()) {
            const std::optional<GamePackage::Image> image = GameArtLoader::Take(package, texture);
            if (!image) return {ImTextureID_Invalid, true};
            cached = g_textures.emplace(std::move(key), image->pixels.empty() ? Textures{} : CreateGameArtTextures(toSquare(*image))).first;
        }

        const Textures& textures = cached->second;
        const bool useThumbnail = textures.thumbnail && drawSize <= static_cast<float>(kThumbnailSize);
        return {useThumbnail ? textures.thumbnail.Id() : textures.full.Id(), false};
    }
} // namespace

namespace ScoreboardLoadoutIcons {
    Icon Get(const Entry& entry, const float drawSize) {
        if (!*entry.artPackage) return {};
        return GameArt(entry.artPackage, entry.artTexture, SquareArt, drawSize);
    }

    Icon Rank(const int tier, const float drawSize) {
        // The emblems of the game's competitive.rankicon movie, by tier.
        static constexpr const char* kTextures[] = {
            "rankicon_i1b",                                                                // Unranked
            "rankicon_i1d", "rankicon_i1f", "rankicon_i21", "rankicon_i23", "rankicon_i1", // Bronze
            "rankicon_i25", "rankicon_i27", "rankicon_i29", "rankicon_i2b", "rankicon_i3", // Silver
            "rankicon_i2d", "rankicon_i2f", "rankicon_i31", "rankicon_i33", "rankicon_i5", // Gold
            "rankicon_i35", "rankicon_i37", "rankicon_i39", "rankicon_i3b", "rankicon_i7", // Platinum
            "rankicon_i3d", "rankicon_i3f", "rankicon_i41", "rankicon_i43", "rankicon_i9", // Diamond
            "rankicon_ib",                                                                 // Master
            "rankicon_id",                                                                 // Grandmaster
        };
        const auto index = static_cast<std::size_t>(std::max(0, tier));
        if (index >= std::size(kTextures)) return {};
        return GameArt("Startup", kTextures[index], PadToSquare, drawSize);
    }
} // namespace ScoreboardLoadoutIcons
