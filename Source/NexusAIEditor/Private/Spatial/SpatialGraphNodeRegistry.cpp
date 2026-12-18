#include "Spatial/SpatialGraphNodeRegistry.h"

namespace Nexus::Spatial::Editor
{
namespace
{
TMap<FName, FSpatialGraphNodeDescriptor>& Registry()
{
	static TMap<FName, FSpatialGraphNodeDescriptor> Descriptors;
	return Descriptors;
}
}

bool FSpatialGraphNodeRegistry::Register(FSpatialGraphNodeDescriptor Descriptor)
{
	if (!IsInGameThread() || Descriptor.Key.IsNone() || Descriptor.Label.IsEmpty() ||
		Descriptor.Defaults.Kind > ENexusSpatialProgramStageKind::Score ||
		Descriptor.Defaults.Kind == ENexusSpatialProgramStageKind::EndGroup ||
		Registry().Contains(Descriptor.Key))
	{
		return false;
	}
	if (Descriptor.Defaults.Kind == ENexusSpatialProgramStageKind::MeasureCustom &&
		(Descriptor.Defaults.ExtensionId <= 0 || Descriptor.Defaults.ExtensionId > MAX_uint32 ||
		Descriptor.Defaults.ExtensionVersion <= 0 || Descriptor.Defaults.ExtensionVersion > MAX_uint16))
	{
		return false;
	}
	Descriptor.Defaults.Id = 0;
	Descriptor.Defaults.Label = FName(*Descriptor.Label.ToString());
	// Metric slots are assigned by the compiler within the connected branch.
	if (Descriptor.Defaults.Kind >= ENexusSpatialProgramStageKind::MeasureDistance &&
		Descriptor.Defaults.Kind <= ENexusSpatialProgramStageKind::MeasureCustom)
	{
		Descriptor.Defaults.MetricSlot = -1;
	}
	const FName Key = Descriptor.Key;
	Registry().Add(Key, MoveTemp(Descriptor));
	return true;
}

void FSpatialGraphNodeRegistry::Unregister(FName Key)
{
	if (IsInGameThread())
	{
		Registry().Remove(Key);
	}
}

TArray<FSpatialGraphNodeDescriptor> FSpatialGraphNodeRegistry::GetRegistered()
{
	TArray<FSpatialGraphNodeDescriptor> Result;
	if (IsInGameThread())
	{
		Registry().GenerateValueArray(Result);
		Result.Sort([](const FSpatialGraphNodeDescriptor& Left, const FSpatialGraphNodeDescriptor& Right)
		{
			return Left.Key.LexicalLess(Right.Key);
		});
	}
	return Result;
}
}
