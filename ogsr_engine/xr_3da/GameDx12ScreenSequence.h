#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gameui12
{
struct ScreenSequence
{
    enum class Kind { Dds, Sequence, Unsupported };
    Kind kind = Kind::Dds;
    uint32_t millisecondsPerFrame = 0;
    bool cycled = false;
    std::vector<std::string> frames;

    std::string_view FrameAt(uint32_t continualTime) const noexcept
    {
        if (millisecondsPerFrame == 0 || frames.empty())
            return {};
        const auto frame = continualTime / millisecondsPerFrame;
        const auto index = frame % frames.size();
        return frames[cycled && (frame / frames.size()) % 2 ? frames.size() - 1 - index : index];
    }
};

inline char LowerTextureCharacter(char value) noexcept
{
    if (value >= 'A' && value <= 'Z')
        return static_cast<char>(value + ('a' - 'A'));
    return value == '/' ? '\\' : value;
}

inline bool ValidVfsTextureName(std::string_view name) noexcept
{
    return !name.empty() && name.size() <= 255 && name.front() != '\\' && name.back() != '\\' &&
        name.find("..") == std::string_view::npos &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-.#\\") == std::string_view::npos;
}

inline ScreenSequence ParseScreenSequence(std::string_view text)
{
    const auto readLine = [&text]() noexcept
    {
        const auto eol = text.find_first_of("\r\n");
        auto line = text.substr(0, eol);
        if (eol == std::string_view::npos)
            text = {};
        else
        {
            const bool crlf = text[eol] == '\r' && eol + 1 < text.size() && text[eol + 1] == '\n';
            text.remove_prefix(eol + (crlf ? 2 : 1));
        }
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string_view::npos)
            return std::string_view{};
        return line.substr(first, line.find_last_not_of(" \t") - first + 1);
    };

    ScreenSequence result;
    result.kind = ScreenSequence::Kind::Unsupported;
    auto rate = readLine();
    constexpr std::string_view cycle = "cycled";
    if (rate.size() == cycle.size())
    {
        result.cycled = true;
        for (size_t index = 0; index < cycle.size(); ++index)
            result.cycled &= LowerTextureCharacter(rate[index]) == cycle[index];
    }
    if (result.cycled)
        rate = readLine();
    if (rate.empty())
        return result;
    uint32_t fps = 0;
    const auto parsed = std::from_chars(rate.data(), rate.data() + rate.size(), fps);
    if (parsed.ec != std::errc{} || parsed.ptr != rate.data() + rate.size() || !fps || fps > 1000)
        return result;

    while (!text.empty())
    {
        const auto line = readLine();
        if (line.empty())
            continue;
        std::string frame(line);
        for (char& value : frame)
            value = LowerTextureCharacter(value);
        if (frame.ends_with(".dds"))
            frame.resize(frame.size() - 4);
        if (!ValidVfsTextureName(frame))
            return {ScreenSequence::Kind::Unsupported, 0, false, {}};
        result.frames.push_back(std::move(frame));
    }
    if (!result.frames.empty())
    {
        result.kind = ScreenSequence::Kind::Sequence;
        result.millisecondsPerFrame = 1000 / fps;
    }
    return result;
}
}
