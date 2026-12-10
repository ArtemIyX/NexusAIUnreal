#pragma once

#if defined(NEXUSHEARING_SHARED)
// UBT's API macro expands to an engine platform macro. Portable headers
// use the compiler attributes directly so they can be included on their own.
#undef NEXUSHEARING_API
#if defined(_WIN32)
#if defined(NEXUSHEARING_EXPORTS)
#define NEXUSHEARING_API __declspec(dllexport)
#else
#define NEXUSHEARING_API __declspec(dllimport)
#endif
#else
#define NEXUSHEARING_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSHEARING_STATIC)
#undef NEXUSHEARING_API
#define NEXUSHEARING_API
#elif !defined(NEXUSHEARING_API)
#define NEXUSHEARING_API
#endif
