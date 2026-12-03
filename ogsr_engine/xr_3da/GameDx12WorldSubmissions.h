#pragma once

#include <vector>

class IRenderable;
class IRenderVisual;

namespace gameaux12
{
// Ссылки используются только на потоке игры между обходом R4 и Prepare.
// sourcePlacement идентифицирует именно переданный XFORM листа, root — владельца R4.
struct WorldDraw
{
    const IRenderable* root;
    const IRenderVisual* visual;
    const Fmatrix* sourcePlacement;
    Fmatrix placement;
};

class WorldDrawCapture
{
public:
    WorldDrawCapture(std::vector<WorldDraw>& output, bool enabled) noexcept : m_previous(s_output)
    {
        s_output = enabled ? &output : nullptr;
    }
    ~WorldDrawCapture() { s_output = m_previous; }
    WorldDrawCapture(const WorldDrawCapture&) = delete;
    WorldDrawCapture& operator=(const WorldDrawCapture&) = delete;

    static bool Active() noexcept { return s_output != nullptr; }
    static void Add(const IRenderable& root, const IRenderVisual& visual, const Fmatrix& placement)
    {
        if (s_output)
            s_output->push_back({&root, &visual, &placement, placement});
    }

private:
    std::vector<WorldDraw>* m_previous;
    static inline thread_local std::vector<WorldDraw>* s_output = nullptr;
};
}
