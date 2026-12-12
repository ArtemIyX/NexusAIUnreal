#pragma once

#include "Features/IModularFeatures.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace Nexus::Spatial::Tests
{
class FSpatialNativeFactoryLookup
{
public:
	[[nodiscard]] static bool AreRequired()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("NexusSpatialRequireNative"));
	}

	template <typename T> [[nodiscard]] static T* Find()
	{
		IModularFeatures& Features = IModularFeatures::Get();
		const FName Name = T::GetFeatureName();
		if (Features.GetModularFeatureImplementationCount(Name) != 1)
		{
			return nullptr;
		}
		return static_cast<T*>(Features.GetModularFeatureImplementation(Name, 0));
	}
};
}
