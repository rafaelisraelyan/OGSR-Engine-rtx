// H1.0: минимальные отдельные процессы для реальных VFS-путей xrCore.
// Потенциально неопределённое поведение запускается только дочерним процессом.
#include "xrCore.h"
#include "FS.h"
#include "LocatorAPI.h"
#include "stream_reader.h"
#include <windows.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

bool OnMainThread() { return true; }
void LogD3D11DebugMessages() {}

int main(int argc, char** argv)
{
    if (argc != 5) return 64;
    const std::string test = argv[1];
    const std::string directory = argv[2];
    const bool stream = std::strcmp(argv[3], "stream") == 0;
    const bool activity = std::strcmp(argv[4], "on") == 0;
    if ((test != "indexed" && test != "fallback" && test != "missing" && test != "mutation" && test != "archive") ||
        (std::strcmp(argv[3], "reader") && std::strcmp(argv[3], "stream")) ||
        (std::strcmp(argv[4], "on") && std::strcmp(argv[4], "off"))) return 64;
    const std::string indexed = directory + "\\indexed.bin";
    const std::string late = directory + "\\late.bin";
    { std::ofstream file(indexed, std::ios::binary); file << "H1 fixture"; if (!file) return 65; }
    // Формат DB: обычный chunk 0 с payload, затем индексный chunk 1.
    // Архив не зависит от игровых файлов и содержит один несжатый файл.
    if (test == "archive")
    {
        std::ofstream db(directory + "\\fixture.db", std::ios::binary);
        auto word = [&db](unsigned int n) { db.write(reinterpret_cast<const char*>(&n), 4); };
        auto half = [&db](unsigned short n) { db.write(reinterpret_cast<const char*>(&n), 2); };
        const char* archiveName = "archive.bin";
        const unsigned short recordSize = static_cast<unsigned short>(16 + std::strlen(archiveName));
        word(0); word(10); db.write("H1 fixture", 10);
        word(1); word(static_cast<unsigned int>(2 + recordSize)); half(recordSize);
        word(10); word(10); word(0); db.write(archiveName, std::strlen(archiveName)); word(8);
        if (!db) return 65;
    }
    Core._initialize("h1_core_vfs", nullptr, FALSE, nullptr);
    FS.append_path("$h1$", directory.c_str(), nullptr, TRUE);
    FS.m_Flags.set(CLocatorAPI::flDumpFileActivity, activity ? TRUE : FALSE);
    if (test == "fallback") { std::ofstream file(late, std::ios::binary); file << "H1 fixture"; if (!file) return 65; }
    const char* alias = (test == "indexed" || test == "mutation" || test == "archive") ? "$h1$" : nullptr;
    const std::string name = (test == "indexed" || test == "mutation") ? "indexed.bin" : (test == "archive" ? "fixture\\archive.bin" : (test == "fallback" ? late : directory + "\\missing.bin"));
    std::cout << "H1_OPEN_BEGIN " << test << " " << (stream ? "stream" : "reader") << " " << (activity ? "on" : "off") << std::endl;
    bool ok = false;
    if (stream)
    {
        CStreamReader* reader = FS.rs_open(alias, name.c_str());
        if (test == "missing") ok = reader == nullptr;
        else if (reader && reader->length() == 10) { char buf[10]{}; reader->r(buf, sizeof(buf)); ok = std::memcmp(buf, test == "mutation" ? "H1 fixturE" : "H1 fixture", sizeof(buf)) == 0; FS.r_close(reader); }
        else if (reader) FS.r_close(reader);
    }
    else
    {
        IReader* reader = FS.r_open(alias, name.c_str());
        if (test == "missing") ok = reader == nullptr;
        else if (reader && reader->length() == 10) { ok = std::memcmp(reader->begin(), test == "mutation" ? "H1 fixturE" : "H1 fixture", 10) == 0; FS.r_close(reader); }
        else if (reader) FS.r_close(reader);
    }
    std::cout << "H1_OPEN_END " << (ok ? "PASS" : "FAIL") << std::endl;
    Core._destroy();
    return ok ? 0 : 1;
}


