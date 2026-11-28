// H1.0: минимальные отдельные процессы для реальных VFS-путей xrCore.
// Потенциально неопределённое поведение запускается только дочерним процессом.
#include "xrCore.h"
#include "FS.h"
#include "LocatorAPI.h"
#include "stream_reader.h"
#include "h1_vfs_fault.h"
#include <new>
#include <atomic>
#include <thread>
#include <vector>
#include <windows.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

void _dump_open_files(int mode);
class DummyStream final : public CStreamReader
{
public:
    size_t elapsed() const override { return 0; }
    size_t length() const override { return 0; }
    void seek(std::ptrdiff_t) override {}
    size_t tell() const override { return 0; }
    void close() override {}
    void advance(std::ptrdiff_t) override {}
    void r(void*, size_t) override {}
    CStreamReader* open_chunk(u32) override { return nullptr; }
};
bool OnMainThread() { return true; }
void LogD3D11DebugMessages() {}

int main(int argc, char** argv)
{
    if (argc != 5) return 64;
    const std::string test = argv[1];
    const std::string directory = argv[2];
    const bool stream = std::strcmp(argv[3], "stream") == 0;
    const bool activity = std::strcmp(argv[4], "on") == 0;
    if ((test != "indexed" && test != "fallback" && test != "missing" && test != "mutation" && test != "archive" && test != "fault1" && test != "fault2" && test != "fault3" && test != "fault1p" && test != "fault2p" && test != "fault3p" && test != "concurrent" && test != "reentrant" && test != "timeout") ||
        (std::strcmp(argv[3], "reader") && std::strcmp(argv[3], "stream")) ||
        (std::strcmp(argv[4], "on") && std::strcmp(argv[4], "off"))) return 64;
    if (test == "timeout")
    {
        std::cout << "H1_OPEN_BEGIN timeout " << (stream ? "stream" : "reader") << " " << (activity ? "on" : "off") << std::endl;
        for (;;) Sleep(1000);
    }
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
    if (test == "reentrant")
    {
        char firstByte = 0, secondByte = 0;
        IReader first(&firstByte, 1), second(&secondByte, 1);
        DummyStream firstStream, secondStream;
        if (stream) h1_vfs_fault::TrackStream(&firstStream, "h1-duplicate");
        else h1_vfs_fault::Track(&first, "h1-duplicate");
        bool inside = false;
        int calls = 0;
        SetLogCB([&](const char*) {
            if (inside) return;
            inside = true;
            ++calls;
            _dump_open_files(0);
            inside = false;
        });
        if (stream) h1_vfs_fault::TrackStream(&secondStream, "h1-duplicate");
        else h1_vfs_fault::Track(&second, "h1-duplicate");
        SetLogCB(nullptr);
        if (stream) { h1_vfs_fault::UntrackStream(&secondStream); h1_vfs_fault::UntrackStream(&firstStream); }
        else { h1_vfs_fault::Untrack(&second); h1_vfs_fault::Untrack(&first); }
        const bool ok = calls > 0 && h1_vfs_fault::ActiveCount() == 0;
        std::cout << "H1_REENTRY callbacks=" << calls << std::endl;
        std::cout << "H1_OPEN_END " << (ok ? "PASS" : "FAIL") << std::endl;
        Core._destroy();
        return ok ? 0 : 1;
    }
    if (test == "concurrent")
    {
        std::atomic<bool> go{false};
        std::vector<std::thread> workers;
        for (int i = 0; i < 4; ++i)
        {
            workers.emplace_back([&, i] {
                char byte = 0; IReader reader(&byte, 1); DummyStream dummy;
                const std::string label = "h1-concurrent-" + std::to_string(i);
                while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
                for (int n = 0; n < 300; ++n)
                {
                    if (stream) { h1_vfs_fault::TrackStream(&dummy, label.c_str()); h1_vfs_fault::UntrackStream(&dummy); }
                    else { h1_vfs_fault::Track(&reader, label.c_str()); h1_vfs_fault::Untrack(&reader); }
                }
            });
        }
        std::thread dumper([&] { while (!go.load(std::memory_order_acquire)) std::this_thread::yield(); for (int i = 0; i < 50; ++i) _dump_open_files(i & 1); });
        go.store(true, std::memory_order_release);
        for (auto& worker : workers) worker.join();
        dumper.join();
        const bool ok = h1_vfs_fault::ActiveCount() == 0;
        std::cout << "H1_OPEN_END " << (ok ? "PASS" : "FAIL") << std::endl;
        Core._destroy();
        return ok ? 0 : 1;
    }
    if (test == "fault1" || test == "fault2" || test == "fault3" || test == "fault1p" || test == "fault2p" || test == "fault3p")
    {
        const size_t slotsBefore = h1_vfs_fault::SlotCount();
        DWORD handlesBefore = 0, handlesAfter = 0;
        if (!GetProcessHandleCount(GetCurrentProcess(), &handlesBefore)) return 66;
        const bool persistent = test.size() == 7;
        h1_vfs_fault::SetFailure(test[5] - '0', persistent);
        bool allCaught = true, allOpened = true;
        for (int attempt = 0; attempt < (persistent ? 3 : 1); ++attempt)
        {
            bool caught = false, opened = false;
            try
            {
                if (stream) { CStreamReader* r = FS.rs_open("$h1$", "indexed.bin"); opened = r != nullptr; if (r) FS.r_close(r); }
                else { IReader* r = FS.r_open("$h1$", "indexed.bin"); opened = r != nullptr; if (r) FS.r_close(r); }
            }
            catch (const std::bad_alloc&) { caught = true; }
            allCaught &= caught;
            allOpened &= opened;
        }
        h1_vfs_fault::SetFailure(0);
        if (!GetProcessHandleCount(GetCurrentProcess(), &handlesAfter)) return 66;
        const size_t slotsAfter = h1_vfs_fault::SlotCount();
        const bool ok = activity ? (allCaught && slotsAfter == slotsBefore && handlesAfter == handlesBefore) : (allOpened && !allCaught);
        std::cout << "H1_FAULT " << test << " caught=" << allCaught << " slots=" << slotsBefore << ":" << slotsAfter
                  << " handles=" << handlesBefore << ":" << handlesAfter << " " << (ok ? "PASS" : "FAIL") << std::endl;
        Core._destroy();
        return ok ? 0 : 1;
    }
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
