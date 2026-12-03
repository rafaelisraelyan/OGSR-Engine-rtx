#include "GameDx12ScreenSequence.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>

namespace
{
void Check(bool condition, const char* reason)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL %s\n", reason);
        std::exit(1);
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    using namespace gameui12;
    const auto repeating = ParseScreenSequence("Cycled\r\n25\r\n a.dds \r\n\r\nb\nc");
    Check(repeating.kind == ScreenSequence::Kind::Sequence && repeating.millisecondsPerFrame == 40 &&
        repeating.FrameAt(0) == "a" && repeating.FrameAt(39) == "a" && repeating.FrameAt(40) == "b" &&
        repeating.FrameAt(80) == "c" && repeating.FrameAt(120) == "c" && repeating.FrameAt(160) == "b" &&
        repeating.FrameAt(200) == "a" && repeating.FrameAt(240) == "a", "legacy cycled duplicate ends");
    const auto simple = ParseScreenSequence("19\nUI\\FRAME01\nUI/frame2.dds");
    Check(!simple.cycled && simple.millisecondsPerFrame == 52 && simple.FrameAt(51) == "ui\\frame01" &&
        simple.FrameAt(52) == "ui\\frame2" && simple.FrameAt(104) == "ui\\frame01", "legacy integer milliseconds");
    for (const auto text : {"", "no\na", "0\na", "1001\na", "10", "10\n../secret", "10\na\n$c", "10\n/a"})
        Check(ParseScreenSequence(text).kind == ScreenSequence::Kind::Unsupported, "malformed or unverifiable sequence");

    if (argc == 5)
    {
        std::ifstream archive(std::filesystem::path(argv[1]), std::ios::binary);
        Check(archive.good(), "open source archive");
        archive.seekg(static_cast<std::streamoff>(std::wcstoull(argv[2], nullptr, 10)));
        const auto size = static_cast<size_t>(std::wcstoull(argv[3], nullptr, 10));
        Check(size != 0 && size < 4096, "sequence fixture input size");
        std::string asset(size, '\0');
        archive.read(asset.data(), static_cast<std::streamsize>(asset.size()));
        Check(archive.good(), "read indexed sequence payload in memory");
        const auto sequence = ParseScreenSequence(asset);
        if (std::wcscmp(argv[4], L"cursor") == 0)
            Check(sequence.kind == ScreenSequence::Kind::Sequence && sequence.frames.size() == 8 &&
                sequence.millisecondsPerFrame == 52 && sequence.FrameAt(0) == "ui\\ui_ani_cursor_01" &&
                sequence.FrameAt(364) == "ui\\ui_ani_cursor_08" && sequence.FrameAt(416) == "ui\\ui_ani_cursor_01",
                "stock cursor metadata and selected DDS frames");
        else if (std::wcscmp(argv[4], L"noise") == 0)
            Check(sequence.kind == ScreenSequence::Kind::Sequence && sequence.frames.size() == 11 &&
                sequence.millisecondsPerFrame == 40 && sequence.FrameAt(0) == "ui\\ui_noise_00" &&
                sequence.FrameAt(160) == "ui\\ui_noise_04" && sequence.FrameAt(200) == "ui\\ui_noise_03",
                "stock noise repeated DDS frames");
        else
            Check(false, "unexpected archive fixture name");
        std::puts("PASS indexed stock sequence and selected frames");
    }
    else
        Check(argc == 1, "test argument count");
    std::puts("PASS screen sequence parser, frame timing and malformed inputs");
}
