#pragma once

#if defined(NEXUSATTENTION_SHARED)
// UBT's platform macro requires Unreal headers. Portable headers use compiler attributes.
#undef NEXUSATTENTION_API
#if defined(_WIN32)
#if defined(NEXUSATTENTION_EXPORTS)
#define NEXUSATTENTION_API __declspec(dllexport)
#else
#define NEXUSATTENTION_API __declspec(dllimport)
#endif
#else
#define NEXUSATTENTION_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSATTENTION_STATIC)
#undef NEXUSATTENTION_API
#define NEXUSATTENTION_API
#elif !defined(NEXUSATTENTION_API)
#define NEXUSATTENTION_API
#endif
