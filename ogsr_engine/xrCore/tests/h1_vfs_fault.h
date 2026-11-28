#pragma once
#include <cstddef>
class IReader;
class CStreamReader;
namespace h1_vfs_fault
{
void SetFailure(int stage) noexcept;
size_t SlotCount() noexcept;
size_t ActiveCount() noexcept;
void Track(IReader*, const char*);
void Untrack(IReader*);
void TrackStream(CStreamReader*, const char*);
void UntrackStream(CStreamReader*);
}

