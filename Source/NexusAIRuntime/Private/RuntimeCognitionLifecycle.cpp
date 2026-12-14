#include "RuntimeCognitionData.h"
namespace Nexus::AIRuntime
{
void FRuntimeCognitionData::Cancel(FRuntimeCognitionAudience& S, FRuntimeCognitionCue& Q) noexcept
{
	if (!Q.bUsed || Q.Value.bCommitted)
	{
		return;
	}
	if (A.bEnabled)
	{
		const auto Id =
			static_cast<std::uint64_t>(std::find_if(Audiences.begin(), Audiences.end(), [&S](const auto& P) { return P.get() == &S; }) -
									   Audiences.begin()) +
			1;
		static_cast<void>(S.Listener.CancelCue({{Id, S.KernelGeneration}, A.Profile.GetRevision()},
											   {Attention::EAttentionModality::Hearing, Q.Value.Key.Ordinal}));
	}
	if (B.bEnabled && Q.bBeliefCaptured)
	{
		static_cast<void>(S.Intake.CancelHearing(Q.IntakeKey));
	}
	if (Q.Value.Disposition != ECognitionDisposition::Cancelled && Counters.Cancelled != UINT64_MAX)
	{
		++Counters.Cancelled;
	}
	Q.Value.Disposition = ECognitionDisposition::Cancelled;
	Q.Value.Cognitive.Disposition = ECognitionDisposition::Cancelled;
}
void FRuntimeCognitionData::Retire(std::uint32_t Index) noexcept
{
	auto& S = *Audiences[Index];
	for (auto& Q : S.Cues)
	{
		if (Q.bUsed)
		{
			Cancel(S, Q);
			Q = {};
		}
	}
	if (B.bEnabled)
	{
		static_cast<void>(S.Kernel.ResetForAudience(S.Key.Incarnation));
		static_cast<void>(S.Intake.ResetForAudience({S.Key.Incarnation, Index + 1, S.KernelGeneration, 0}));
	}
	S.BoundVisionEpoch = 0;
	S.Key = {};
	S.HearingListener = {};
	S.Navigation.reset();
	S.CoverageCount = 0;
	S.bUsed = false;
}
void FRuntimeCognitionState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (!Data)
	{
		return;
	}
	auto& D = *Data;
	D.LastTick = Tick;
	for (std::uint32_t I = 0; I < D.Audiences.size(); ++I)
	{
		auto& S = *D.Audiences[I];
		if (!S.bUsed)
		{
			continue;
		}
		if (S.Key.Source == Source)
		{
			D.Retire(I);
			continue;
		}
		for (auto& Q : S.Cues)
		{
			if (Q.bUsed && !Q.Value.bCommitted && Q.Value.Sound.Source == Source)
			{
				D.Cancel(S, Q);
			}
		}
	}
}
ERuntimeStatus FRuntimeCognitionState::Shutdown(std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::Ready;
	}
	auto& D = *Data;
	D.LastTick = Tick;
	for (std::uint32_t I = 0; I < D.Audiences.size(); ++I)
	{
		if (D.Audiences[I]->bUsed)
		{
			D.Retire(I);
		}
	}
	D.bClosed = true;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
