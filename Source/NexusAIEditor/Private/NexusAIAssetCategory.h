#pragma once

#include "AssetDefinition.h"

inline TConstArrayView<FAssetCategoryPath> GetNexusAIAssetCategories()
{
	static const FAssetCategoryPath Categories[] = {
		FAssetCategoryPath(NSLOCTEXT("NexusAI", "AssetCategory", "Nexus AI"))
	};
	return Categories;
}
