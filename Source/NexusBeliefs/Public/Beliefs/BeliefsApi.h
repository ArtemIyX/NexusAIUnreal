#pragma once

#if defined(NEXUSBELIEFS_SHARED)
#undef NEXUSBELIEFS_API
#if defined(_WIN32)
#if defined(NEXUSBELIEFS_EXPORTS)
#define NEXUSBELIEFS_API __declspec(dllexport)
#else
#define NEXUSBELIEFS_API __declspec(dllimport)
#endif
#else
#define NEXUSBELIEFS_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSBELIEFS_STATIC)
#undef NEXUSBELIEFS_API
#define NEXUSBELIEFS_API
#elif !defined(NEXUSBELIEFS_API)
#define NEXUSBELIEFS_API
#endif
