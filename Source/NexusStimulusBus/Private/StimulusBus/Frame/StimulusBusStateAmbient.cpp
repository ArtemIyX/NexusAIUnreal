#include "StimulusBus/Frame/StimulusBusState.h"

#include "StimulusBus/Validation/StimulusValidation.h"
#include "StimulusBus/Data/Structs/AmbientReplacement.h"

#include <algorithm>
#include <cmath>

namespace Nexus::StimulusBus
{
bool FStimulusBusState::IsAmbientValid(const FAmbientMessage& Message) const noexcept
{
	const FStimulusKey& Key = Message.Key;
	if (Key.Source.Index == FStimulusSource::AbsentIndex || Key.Emitter == 0
		|| Key.SimTimeUs > Sealed.Frame.PublicationTimeUs || FindCategory(Key.Category) == nullptr)
	{
		return false;
	}
	if (Message.Operation == EAmbientOperation::Stop)
	{
		return true;
	}
	return Message.Operation == EAmbientOperation::Start && FStimulusValidation::IsVectorFinite(Message.Position)
		&& std::isfinite(Message.Strength) && std::isfinite(Message.Radius) && Message.Radius >= 0.0F;
}

EStimulusStatus FStimulusBusState::ReserveAmbient(const FStimulusCount Count) noexcept
{
	if (Count <= Config.AmbientOperations - Sealed.Ambient.size())
	{
		return EStimulusStatus::Ok;
	}
	if (AmbientFailure == EStimulusStatus::Ok)
	{
		AmbientFailure = EStimulusStatus::AmbientLimit;
	}
	return EStimulusStatus::AmbientLimit;
}

void FStimulusBusState::AppendAmbient(const FAmbientMessage& Message) noexcept
{
	if (Message.Operation == EAmbientOperation::Stop)
	{
		// Stop carries only the key. Canonicalize unused fields for replay.
		Sealed.Ambient.push_back({Message.Key, EAmbientOperation::Stop, {}, 0.0F, 0.0F, 0});
		return;
	}
	Sealed.Ambient.push_back(Message);
}

EStimulusStatus FStimulusBusState::EmitAmbient(const FAmbientMessage& Message) noexcept
{
	if (Mode != EStimulusFrameState::Open)
	{
		return EStimulusStatus::WrongState;
	}
	if (!IsAmbientValid(Message))
	{
		AmbientFailure = EStimulusStatus::InvalidInput;
		return EStimulusStatus::InvalidInput;
	}
	const EStimulusStatus Status = ReserveAmbient(1);
	if (Status == EStimulusStatus::Ok)
	{
		AppendAmbient(Message);
	}
	return Status;
}

EStimulusStatus FStimulusBusState::ReplaceAmbient(const FAmbientReplacement& Replacement) noexcept
{
	if (Mode != EStimulusFrameState::Open)
	{
		return EStimulusStatus::WrongState;
	}
	const FAmbientMessage& Stop = Replacement.Stop;
	const FAmbientMessage& Start = Replacement.Start;
	if (Stop.Operation != EAmbientOperation::Stop || Start.Operation != EAmbientOperation::Start
		|| Stop.Key.Source.Index != Start.Key.Source.Index || Stop.Key.Source.Generation > Start.Key.Source.Generation
		|| !IsAmbientEarlier(Stop, Start) || !IsAmbientValid(Stop) || !IsAmbientValid(Start))
	{
		AmbientFailure = EStimulusStatus::InvalidInput;
		return EStimulusStatus::InvalidInput;
	}
	constexpr FStimulusCount ReplacementOperations = 2;
	const EStimulusStatus Status = ReserveAmbient(ReplacementOperations);
	if (Status == EStimulusStatus::Ok)
	{
		AppendAmbient(Stop);
		AppendAmbient(Start);
	}
	return Status;
}

bool FStimulusBusState::IsAmbientEarlier(const FAmbientMessage& Left, const FAmbientMessage& Right) noexcept
{
	return Left.Key < Right.Key;
}

EStimulusStatus FStimulusBusState::SealAmbient() noexcept
{
	std::sort(Sealed.Ambient.begin(), Sealed.Ambient.end(), IsAmbientEarlier);
	for (std::size_t Index = 1; Index < Sealed.Ambient.size(); ++Index)
	{
		if (Sealed.Ambient[Index - 1].Key == Sealed.Ambient[Index].Key)
		{
			return EStimulusStatus::DuplicateKey;
		}
	}
	return EStimulusStatus::Ok;
}
} // namespace Nexus::StimulusBus
