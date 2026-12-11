#include "Utility/NexusUtilityProfile.h"

#include "Serialization/Archive.h"

void UNexusUtilityProfile::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	if (Ar.IsError() || Ar.IsObjectReferenceCollector())
	{
		return;
	}
	if (Ar.IsLoading())
	{
		ReadCookedRevision(Ar);
	}
	else if (Ar.IsSaving())
	{
		WriteCookedRevision(Ar);
	}
}

void UNexusUtilityProfile::ReadCookedRevision(FArchive& Ar)
{
	using namespace Nexus::Utility;
	uint32 Version = 0;
	uint32 Size = 0;
	Ar << Version;
	Ar << Size;
	const int64 Position = Ar.Tell();
	const int64 Total = Ar.TotalSize();
	const bool bIsTruncated = Position >= 0 && Total >= 0 && (Position > Total || Size > Total - Position);
	if (Ar.IsError() || Version != PayloadVersion || Size > FUtilityProfileLimits::MaxCookedBytes || bIsTruncated)
	{
		Ar.SetError();
		return;
	}
	if (Size == 0)
	{
		if (Ar.IsLoadingFromCookedPackage() || (Active && !Ar.IsTransacting()))
		{
			Ar.SetError();
			return;
		}
		// Authoring archives can represent a new asset before its first valid revision.
		Active.reset();
		return;
	}
	Nexus::RuntimeSupport::FBuffer<uint8> Bytes;
	if (!Bytes.TryResize(Size))
	{
		Ar.SetError();
		return;
	}
	Ar.Serialize(Bytes.data(), Size);
	if (!Ar.IsError() && InstallCooked({Bytes.data(), static_cast<int32>(Size)}))
	{
		Ar.SetError();
	}
}

void UNexusUtilityProfile::WriteCookedRevision(FArchive& Ar) const
{
	const TConstArrayView<uint8> Bytes = GetCookedBytes();
	uint32 Version = PayloadVersion;
	uint32 Size = static_cast<uint32>(Bytes.Num());
	Ar << Version;
	Ar << Size;
	if (!Ar.IsError() && Size != 0)
	{
		Ar.Serialize(const_cast<uint8*>(Bytes.GetData()), Size);
	}
}
