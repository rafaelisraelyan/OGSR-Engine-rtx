#pragma once

#include <Windows.h>
#include <stdexcept>

inline bool ReadDiskCandidateMode()
{
    wchar_t value[2]{};
    // Нулевую длину пустого значения отличаем от отсутствующей переменной.
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(L"OGSR_DISK_CANDIDATE",value,2);
    if (length == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return false;
    if (length == 1 && (value[0] == L'0' || value[0] == L'1'))
        return value[0] == L'1';
    throw std::invalid_argument("OGSR_DISK_CANDIDATE must be unset, 0 or 1");
}
