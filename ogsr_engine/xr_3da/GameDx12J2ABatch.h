#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "dx12j2bbatch.h"

struct GameDx12SceneTexture12
{
    std::string name;
    XrayTextureData12 dds;
    bool alphaTest = false;
};

void GameDx12J2ABatch_ReadTextures(
    const j2bbatch12::SceneBatch12& scene,
    std::vector<GameDx12SceneTexture12>& textures) noexcept;

// F4.1: чтение текстур по готовому списку имён для полной статической сцены.
// Индекс в списке текстур совпадает с индексом имени, поэтому разрешённые
// материалы визуалов ссылаются на него напрямую. Неподдержанные/отсутствующие
// DDS не прерывают загрузку: запись остаётся с пустым dds и учитывается
// счётчиком в stats.
struct GameDx12TextureReadStats12
{
    uint32_t requested = 0;
    uint32_t decoded = 0;
    uint32_t missing = 0;
    uint32_t unsupported = 0;
    uint32_t retryable = 0;
    uint64_t bytes = 0;
};

void GameDx12J2ABatch_ReadTextureNames(
    const std::vector<std::string>& names,
    std::vector<GameDx12SceneTexture12>& textures,
    GameDx12TextureReadStats12& stats, uint64_t maxTotalBytes, bool expectCube = false) noexcept;

// Engine-side owner adapter. VFS access happens here on the owner thread; the
// CPU batch core receives only the immutable Snapshot12. No GPU resource is
// created.
//
// The adapter never mutates the global $level$ path. It accepts only the
// already-selected owner level and verifies that live identity before reading.
bool GameDx12J2ABatch_ReadSnapshot(const char* levelName,
                                  const j2bbatch12::Identity12& identity,
                                  j2bbatch12::Snapshot12& snapshot,
                                  const j2bbatch12::Limits12& limits,
                                  j2bbatch12::ErrorInfo12& error) noexcept;

bool GameDx12J2ABatch_PrepareFromVfs(
    const char* levelName, const j2bbatch12::Identity12& identity,
    uint32_t sectorId, uint32_t rootVisualId,
    const std::array<uint32_t, j2bbatch12::kTargetVisualCount>& visuals,
    gr::jobs::JobSystem* jobs, bool parallel,
    j2bbatch12::BatchResult12& result,
    const j2bbatch12::Limits12& limits) noexcept;

#endif // OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
