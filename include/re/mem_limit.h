// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Harte Speichergrenze. Windows: Job Object mit JOB_OBJECT_LIMIT_PROCESS_MEMORY, gilt auch für
// gestartete Kindprozesse. Darüber scheitert die Anforderung (bad_alloc), statt dass der Rechner auslagert, während
// jemand daran spielt (re-evermore: ein Testlauf belegte 105 GB, e34150c). Die Umgebungsvariable env_name ändert die
// Grenze in MB, 0 schaltet ab. Der Griff bleibt absichtlich offen, der Job lebt bis zum Prozessende.
// Läuft ab XP. Steckt der Prozess schon in einem Job ohne Verschachtelung (vor Windows 8), gibt es nur einen Hinweis.
// Wer die Grenze prüft (QueryInformationJobObject): Windows rundet auf ganze Seiten ab, also
// `got <= want && want - got < 4096`, nicht Gleichheit (gruntz 8095c16).
//
// Linux: setrlimit(RLIMIT_AS), nur ohne Sanitizer (ASan reserviert Adressraum in Terabyte). macOS: ohne Wirkung, die
// Grenze ist dort nicht verlässlich (RLIMIT_AS wird ignoriert).
#pragma once
#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

#include <cstdio>
#include <cstdlib>

namespace re {

#ifdef _WIN32
inline void limit_memory(const char* env_name, unsigned long long default_mb = 4096) {
    unsigned long long mb = default_mb;
    char value[32];
    const DWORD n = GetEnvironmentVariableA(env_name, value, sizeof(value));
    if (n > 0 && n < sizeof(value)) mb = std::strtoull(value, nullptr, 10);
    if (mb == 0) return;
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    if (!job) return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    const unsigned long long bytes = mb * 1024 * 1024;  // 32-Bit: passt nicht immer in SIZE_T, dann Höchstwert
    info.ProcessMemoryLimit = bytes > static_cast<SIZE_T>(-1) ? static_cast<SIZE_T>(-1) : static_cast<SIZE_T>(bytes);
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) ||
        !AssignProcessToJobObject(job, GetCurrentProcess()))
        std::printf("Hinweis: Speichergrenze nicht gesetzt (Fehler %lu)\n", GetLastError());
}
#else
inline void limit_memory(const char* env_name, unsigned long long default_mb = 4096) {
#if defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#if defined(__has_feature)
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer) && !__has_feature(memory_sanitizer)
#define RE_MEM_LIMIT_OK 1
#endif
#else
#define RE_MEM_LIMIT_OK 1
#endif
#endif
#ifdef RE_MEM_LIMIT_OK
    unsigned long long mb = default_mb;
    const char* value = std::getenv(env_name);
    if (value && *value) mb = std::strtoull(value, nullptr, 10);
    if (mb == 0) return;
    rlimit lim;
    if (getrlimit(RLIMIT_AS, &lim) != 0) return;
    const unsigned long long bytes = mb * 1024 * 1024;
    if (lim.rlim_max != RLIM_INFINITY && bytes > lim.rlim_max) return;
    lim.rlim_cur = static_cast<rlim_t>(bytes);
    if (setrlimit(RLIMIT_AS, &lim) != 0) std::printf("Hinweis: Speichergrenze nicht gesetzt\n");
#undef RE_MEM_LIMIT_OK
#else
    (void)env_name;
    (void)default_mb;
#endif
}
#endif

}  // namespace re
