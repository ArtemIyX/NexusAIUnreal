#pragma once

#if defined(NEXUSSTIMULUSBUS_SHARED)
// UBT's generated API macro expands to an engine platform macro. Portable
// translation units compile without the engine header that defines it.
#undef NEXUSSTIMULUSBUS_API
#if defined(_WIN32)
#if defined(NEXUSSTIMULUSBUS_EXPORTS)
#define NEXUSSTIMULUSBUS_API __declspec(dllexport)
#else
#define NEXUSSTIMULUSBUS_API __declspec(dllimport)
#endif
#else
#define NEXUSSTIMULUSBUS_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSSTIMULUSBUS_STATIC)
#undef NEXUSSTIMULUSBUS_API
#define NEXUSSTIMULUSBUS_API
#elif !defined(NEXUSSTIMULUSBUS_API)
#define NEXUSSTIMULUSBUS_API
#endif
