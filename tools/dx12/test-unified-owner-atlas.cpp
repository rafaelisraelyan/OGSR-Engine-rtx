#include "dx12xrayasset.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
constexpr uint64_t kStockAtlasOffset = 465365730;
constexpr size_t kStockAtlasBytes = 4194432;
constexpr size_t kHeaderBytes = 128;

void Expect(bool check, const char* message)
{
    if (!check)
        throw std::runtime_error(message);
}

void SetWord(std::vector<uint8_t>& file, size_t offset, uint32_t value)
{
    std::memcpy(file.data() + offset, &value, sizeof(value));
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Expect(argc == 2, "usage: test-unified-owner-atlas <owner resources.db3>");
        std::ifstream source(std::filesystem::path(argv[1]), std::ios::binary);
        std::vector<uint8_t> file(kStockAtlasBytes);
        Expect(static_cast<bool>(source.seekg(kStockAtlasOffset)
            .read(reinterpret_cast<char*>(file.data()), file.size())), "owner atlas source read failed");

        XrayTextureData12 decoded;
        Expect(DecodeXrayDds12(file, decoded, nullptr, true), "stock DDS rejected");
        Expect(decoded.format == DXGI_FORMAT_B8G8R8A8_UNORM && decoded.width == 1024 &&
            decoded.height == 1024 && decoded.mipCount == 1 && decoded.mips[0].rowPitch == 4096,
            "stock DDS layout changed");
        Expect(std::ranges::equal(decoded.data, std::span(file).subspan(kHeaderBytes)),
            "BGRA payload or alpha modified");

        auto candidate = file;
        SetWord(candidate, 8, 0x100f);
        SetWord(candidate, 20, 4096);
        Expect(DecodeXrayDds12(candidate, decoded, nullptr, true), "tight row pitch rejected");
        SetWord(candidate, 20, 4092);
        Expect(!DecodeXrayDds12(candidate, decoded, nullptr, true), "bad pitch admitted");

        const auto reject = [&](size_t offset, uint32_t value, const char* message)
        {
            candidate = file;
            SetWord(candidate, offset, value);
            Expect(!DecodeXrayDds12(candidate, decoded, nullptr, true), message);
        };
        reject(92, 0xff, "wrong channel masks admitted");
        reject(104, 0, "missing alpha mask admitted");
        reject(20, 4096, "wrong LINEARSIZE admitted");
        reject(8, 0x8100f, "ambiguous pitch and size admitted");
        reject(16, 0xffffffff, "invalid dimensions admitted");
        reject(28, 2, "unflagged mip chain admitted");
        reject(112, 0x200, "cube map admitted");
        Expect(!DecodeXrayDds12(std::span(file).first(file.size() - 1), decoded, nullptr, true),
            "truncated texel admitted");
        file.push_back(0);
        Expect(!DecodeXrayDds12(file, decoded, nullptr, true), "unexpected padding admitted");
        std::cout << "PASS owner BGRA DDS, tight pitch and exact payload, 10 negative layouts\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
