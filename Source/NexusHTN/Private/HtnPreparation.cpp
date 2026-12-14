#include "Htn/Data/Structs/HtnPreparation.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"
#include "HtnDomainValidation.h"
#include "Data/Structs/HtnAgendaNode.h"
#include "Data/Structs/HtnChoice.h"
#include "Data/Structs/HtnGraphFrame.h"
#include "Data/Structs/HtnGuardMasks.h"
#include <algorithm>
#include <limits>

namespace Nexus::HTN
{
namespace HtnPreparationDetail
{
template <class T> bool Charge(std::size_t Count, std::size_t& Bytes) noexcept
{
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Maximum - Bytes) / sizeof(T))
	{
		return false;
	}
	Bytes += Count * sizeof(T);
	return true;
}
bool ValidLimits(const FHtnPreparationLimits& Value) noexcept
{
	return Value.MaxPreparedBytes && Value.MaxColdPeakBytes;
}
} // namespace HtnPreparationDetail
FHtnDiagnostic FHtnDomain::MeasurePreparation(const FHtnDomainDefinition& Definition, const FHtnPreparationLimits& Limits,
											  FHtnPreparationCapacity& Out) noexcept
{
	if (!HtnPreparationDetail::ValidLimits(Limits))
	{
		return {EHtnValidationError::InvalidConfiguration};
	}
	const auto Sizes = FHtnDomainValidation::ValidateSizes(Definition);
	if (Sizes.Error != EHtnValidationError::None)
	{
		return Sizes;
	}
	using HtnPreparationDetail::Charge;
	FHtnPreparationCapacity Candidate;
	Candidate.ReservedBytes = sizeof(FHtnDomain);
	if (!Charge<FHtnPrimitive>(Definition.Primitives.size(), Candidate.ReservedBytes) ||
		!Charge<FHtnCompound>(Definition.Compounds.size(), Candidate.ReservedBytes) ||
		!Charge<FHtnMethod>(Definition.Methods.size(), Candidate.ReservedBytes) ||
		!Charge<FHtnTaskRef>(Definition.Subtasks.size(), Candidate.ReservedBytes) ||
		!Charge<FHtnMethodId>(Definition.Methods.size(), Candidate.ReservedBytes))
	{
		return {EHtnValidationError::CapacityExceeded};
	}
	std::size_t OwnershipScratch = 0, GraphScratch = 0;
	if (!Charge<FHtnTaskId>(Definition.Methods.size(), OwnershipScratch) || !Charge<FHtnDepth>(Definition.Compounds.size(), GraphScratch) ||
		!Charge<FHtnGraphFrame>(Definition.Compounds.size(), GraphScratch))
	{
		return {EHtnValidationError::CapacityExceeded};
	}
	Candidate.ColdScratchBytes = (std::max)(OwnershipScratch, GraphScratch);
	Candidate.ColdPeakBytes = (std::max)(Candidate.ColdScratchBytes, Candidate.ReservedBytes - sizeof(FHtnDomain));
	if (Candidate.ReservedBytes > Limits.MaxPreparedBytes || Candidate.ColdPeakBytes > Limits.MaxColdPeakBytes)
	{
		return {EHtnValidationError::CapacityExceeded};
	}
	Candidate.AllocationCount = !Definition.Primitives.empty() + !Definition.Compounds.empty() + 2 * !Definition.Methods.empty() +
								!Definition.Subtasks.empty() + !Definition.Methods.empty() + 2 * !Definition.Compounds.empty();
	if (Limits.bEnablePackedGuards && std::ranges::any_of(Definition.Compounds, HasVectorWidth))
	{
		auto PackedBytes = Candidate.ReservedBytes;
		if (Charge<FHtnGuardMasks>(1, PackedBytes) && Charge<FHtnFactMask>(Definition.Methods.size(), PackedBytes) &&
			Charge<FHtnFactMask>(Definition.Methods.size(), PackedBytes))
		{
			const auto PackedPeak = (std::max)(Candidate.ColdScratchBytes, PackedBytes - sizeof(FHtnDomain));
			if (PackedBytes <= Limits.MaxPreparedBytes && PackedPeak <= Limits.MaxColdPeakBytes)
			{
				Candidate.ReservedBytes = PackedBytes;
				Candidate.ColdPeakBytes = PackedPeak;
				Candidate.AllocationCount += 3;
			}
		}
	}
	const auto Envelope = FHtnDomainValidation::ValidateEnvelope(Definition);
	if (Envelope.Error != EHtnValidationError::None)
	{
		return Envelope;
	}
	Out = Candidate;
	return {};
}
EHtnStatus FHtnWorkspace::MeasurePreparation(const FHtnWorkspaceLimits& InLimits, const FHtnPreparationLimits& PreparationLimits,
											 FHtnPreparationCapacity& Out) noexcept
{
	if (!HtnPreparationDetail::ValidLimits(PreparationLimits))
	{
		return EHtnStatus::InvalidConfiguration;
	}
	FHtnPreparationCapacity Candidate;
	Candidate.ReservedBytes = sizeof(FHtnWorkspace);
	using HtnPreparationDetail::Charge;
	if (!Charge<FHtnAgendaNode>(InLimits.AgendaNodes, Candidate.ReservedBytes) ||
		!Charge<FHtnChoice>(InLimits.Choices, Candidate.ReservedBytes) || !Charge<FHtnPlanStep>(InLimits.Steps, Candidate.ReservedBytes) ||
		!Charge<FHtnMethodTraceEntry>(InLimits.TraceEntries, Candidate.ReservedBytes))
	{
		return EHtnStatus::CapacityExceeded;
	}
	Candidate.ColdPeakBytes = Candidate.ReservedBytes - sizeof(FHtnWorkspace);
	Candidate.AllocationCount =
		(InLimits.AgendaNodes != 0) + (InLimits.Choices != 0) + (InLimits.Steps != 0) + (InLimits.TraceEntries != 0);
	if (Candidate.ReservedBytes > PreparationLimits.MaxPreparedBytes || Candidate.ColdPeakBytes > PreparationLimits.MaxColdPeakBytes)
	{
		return EHtnStatus::CapacityExceeded;
	}
	Out = Candidate;
	return EHtnStatus::Ready;
}
} // namespace Nexus::HTN
