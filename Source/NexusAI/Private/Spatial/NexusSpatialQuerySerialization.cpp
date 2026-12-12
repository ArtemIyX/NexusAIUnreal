#include "Spatial/NexusSpatialQuery.h"
#include "Serialization/Archive.h"
#include "UObject/LinkerLoad.h"
#include <algorithm>
#include <array>
#include <limits>

using namespace Nexus::Spatial;

class FSpatialQueryArchiveBounds
{
public:
	explicit FSpatialQueryArchiveBounds(FArchive& Ar, const UNexusSpatialQuery& Asset)
	{
		Total = Ar.TotalSize();
		bIsCookedPackage = Ar.IsLoadingFromCookedPackage();
		const FLinker* ArchiveLinker = Ar.GetLinker();
		if (!ArchiveLinker)
		{
			return;
		}
		bRequiresExport = true;
		const FLinkerLoad* Linker = Asset.GetLinker();
		const int32 Index = Asset.GetLinkerIndex();
		if (!Linker || ArchiveLinker != Linker || static_cast<const FArchive*>(Linker) != &Ar
			|| !Linker->ExportMap.IsValidIndex(Index))
		{
			return;
		}
		const FObjectExport& Export = Linker->ExportMap[Index];
		if (Export.Object != &Asset || Export.SerialOffset < 0 || Export.SerialSize < 0
			|| Export.SerialSize > std::numeric_limits<int64>::max() - Export.SerialOffset)
		{
			return;
		}
		const int64 End = Export.SerialOffset + Export.SerialSize;
		if (Total >= 0 && End > Total)
		{
			return;
		}
		ExportStart = Export.SerialOffset;
		ExportEnd = End;
	}

	[[nodiscard]] bool CanRead(int64 Position, int64 Count) const
	{
		if (bRequiresExport)
		{
			return ExportEnd >= 0 && Position >= ExportStart && Position <= ExportEnd && Count <= ExportEnd - Position;
		}
		return Position < 0 || Total < 0 || (Position <= Total && Count <= Total - Position);
	}

	[[nodiscard]] bool IsFinalPayload(int64 Position, int64 Count) const
	{
		if (!CanRead(Position, Count))
		{
			return false;
		}
		if (bRequiresExport)
		{
			return Count == ExportEnd - Position;
		}
		// In the cooked export archive TotalSize is the end of the current export.
		return !bIsCookedPackage || Total < 0 || Position < 0 || Count == Total - Position;
	}

	void Reject(FArchive& Ar) const
	{
		if (ExportEnd >= 0)
		{
			// This is the final field of this export. The legacy linker still checks the cursor on error.
			Ar.Seek(ExportEnd);
		}
		Ar.SetError();
	}

private:
	int64 Total = -1;
	int64 ExportStart = -1;
	int64 ExportEnd = -1;
	bool bRequiresExport = false;
	bool bIsCookedPackage = false;
};

void UNexusSpatialQuery::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	if (Ar.IsObjectReferenceCollector())
	{
		return;
	}
	if (Ar.IsLoading())
	{
		ReadPayload(Ar);
	}
	else if (!Ar.IsError() && Ar.IsSaving())
	{
		WritePayload(Ar);
	}
}

void UNexusSpatialQuery::ReadPayload(FArchive& Ar)
{
	const FSpatialQueryArchiveBounds Bounds(Ar, *this);
	constexpr int64 HeaderBytes = 2 * sizeof(uint32);
	if (Ar.IsError() || !Bounds.CanRead(Ar.Tell(), HeaderBytes))
	{
		Bounds.Reject(Ar);
		return;
	}

	uint32 Version = 0;
	uint32 Count = 0;
	Ar << Version;
	Ar << Count;
	if (Ar.IsError() || Version != ArchiveVersion || (Count != 0 && Count != FSpatialCookedQuery::PayloadSize)
		|| !Bounds.IsFinalPayload(Ar.Tell(), Count))
	{
		Bounds.Reject(Ar);
		return;
	}
	if (Count == 0)
	{
		if (Ar.IsLoadingFromCookedPackage() || (Active && !Ar.IsTransacting()))
		{
			Bounds.Reject(Ar);
			return;
		}
		Active.reset();
		return;
	}
	std::array<uint8, FSpatialCookedQuery::PayloadSize> Bytes;
	Ar.Serialize(Bytes.data(), Count);
	if (Ar.IsError() || InstallCooked({Bytes.data(), static_cast<int32>(Bytes.size())}) != ESpatialStatus::Ready)
	{
		Bounds.Reject(Ar);
	}
}

void UNexusSpatialQuery::WritePayload(FArchive& Ar) const
{
	uint32 Version = ArchiveVersion;
	uint32 Count = Active ? FSpatialCookedQuery::PayloadSize : 0;
	Ar << Version;
	Ar << Count;
	if (!Ar.IsError() && Active)
	{
		FSpatialCookedQuery::FPayload Bytes;
		std::ranges::copy(Active->GetBytes(), Bytes.begin());
		Ar.Serialize(Bytes.data(), Count);
	}
}
