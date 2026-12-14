#pragma once
#include "AIRuntime/RuntimeVisionProtocol.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace Nexus::AIRuntime::RuntimeVisionWire
{
inline constexpr std::size_t CommandBytes = 96, PoseHeaderBytes = 20, TargetBytes = 238, ObserverBytes = 93, CandidateBytes = 17;
inline constexpr std::uint32_t CommandMagic = 0x56434d31, PoseMagic = 0x56505331, ReplyMagic = 0x56525031, OutputMagic = 0x564f5531,
							   RequestMagic = 0x56525131, ResultMagic = 0x56525331, AckMagic = 0x56414331;
inline bool Overlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty())
	{
		return false;
	}
	const auto Left = reinterpret_cast<std::uintptr_t>(A.data()), Right = reinterpret_cast<std::uintptr_t>(B.data());
	return Left <= Right ? Right - Left < A.size() : Left - Right < B.size();
}
struct FArchive
{
	std::span<std::byte> Out;
	std::span<const std::byte> In;
	std::size_t Position = 0;
	bool bRead = false, bMeasure = false, bValid = true;
	static FArchive Measure() noexcept
	{
		FArchive A;
		A.bMeasure = true;
		return A;
	}
	static FArchive Read(std::span<const std::byte> Bytes) noexcept
	{
		FArchive A;
		A.In = Bytes;
		A.bRead = true;
		return A;
	}
	static FArchive Write(std::span<std::byte> Bytes) noexcept
	{
		FArchive A;
		A.Out = Bytes;
		return A;
	}
	bool Room(std::size_t Bytes) noexcept
	{
		const auto Limit = bRead ? In.size() : bMeasure ? SIZE_MAX : Out.size();
		if (Position > Limit || Bytes > Limit - Position)
		{
			bValid = false;
			return false;
		}
		return bValid;
	}
	template <class T> void UInt(T& Value) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		if (!Room(sizeof(T)))
		{
			return;
		}
		if (bRead)
		{
			Value = 0;
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Value = static_cast<T>(Value | static_cast<T>(std::to_integer<std::uint64_t>(In[Position++]) << (8 * I)));
			}
		}
		else if (bMeasure)
		{
			Position += sizeof(T);
		}
		else
		{
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Out[Position++] = std::byte((static_cast<std::uint64_t>(Value) >> (8 * I)) & 255);
			}
		}
	}
	void Size(std::size_t& Value) noexcept
	{
		std::uint64_t Number = Value;
		UInt(Number);
		if (Number > SIZE_MAX)
		{
			bValid = false;
		}
		if (bRead)
		{
			Value = static_cast<std::size_t>(Number);
		}
	}
	void Count(std::size_t& Value) noexcept
	{
		if (Value > UINT32_MAX)
		{
			bValid = false;
		}
		std::uint32_t Number = static_cast<std::uint32_t>(Value);
		UInt(Number);
		if (bRead)
		{
			Value = Number;
		}
	}
	template <class E> void Enum(E& Value, E Maximum) noexcept
	{
		std::uint8_t Raw = static_cast<std::uint8_t>(Value);
		UInt(Raw);
		if (Raw > static_cast<std::uint8_t>(Maximum))
		{
			bValid = false;
		}
		if (bRead)
		{
			Value = static_cast<E>(Raw);
		}
	}
	void Boolean(bool& Value) noexcept
	{
		std::uint8_t Raw = Value ? 1 : 0;
		UInt(Raw);
		if (Raw > 1)
		{
			bValid = false;
		}
		if (bRead)
		{
			Value = Raw != 0;
		}
	}
	void Real(double& Value) noexcept
	{
		auto Bits = std::bit_cast<std::uint64_t>(Value);
		UInt(Bits);
		if (bRead)
		{
			Value = std::bit_cast<double>(Bits);
		}
		if (!std::isfinite(Value))
		{
			bValid = false;
		}
	}
	template <class V> void Vector(V& Value) noexcept
	{
		Real(Value.X);
		Real(Value.Y);
		Real(Value.Z);
	}
	void Header(std::uint32_t Expected) noexcept
	{
		std::uint32_t PacketMagic = Expected;
		std::uint16_t PacketVersion = VisionProtocolVersion, Reserved = 0;
		UInt(PacketMagic);
		UInt(PacketVersion);
		UInt(Reserved);
		if (PacketMagic != Expected || PacketVersion != VisionProtocolVersion || Reserved)
		{
			bValid = false;
		}
	}
	void Pad(std::size_t End) noexcept
	{
		if (Position > End)
		{
			bValid = false;
			return;
		}
		while (Position < End && bValid)
		{
			std::uint8_t Zero = 0;
			UInt(Zero);
			if (Zero)
			{
				bValid = false;
			}
		}
	}
	bool Done() const noexcept
	{
		return bValid && (!bRead || Position == In.size());
	}
	void Source(FAgentSourceKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Generation);
		UInt(V.Connection);
	}
	void Key(FProviderWireKey& V) noexcept
	{
		UInt(V.Provider);
		UInt(V.Incarnation);
		UInt(V.Sequence);
	}
	void Scene(FRuntimeFoliageKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Revision);
	}
	void Entity(Vision::FVisionEntity& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Generation);
		if (!V.IsValid())
		{
			bValid = false;
		}
	}
	void Revision(std::span<const std::byte>& Value) noexcept
	{
		std::uint8_t SizeValue = static_cast<std::uint8_t>(Value.size());
		if (Value.size() > MaxProviderRevisionBytes)
		{
			bValid = false;
		}
		UInt(SizeValue);
		if (SizeValue > MaxProviderRevisionBytes || !Room(MaxProviderRevisionBytes))
		{
			bValid = false;
			return;
		}
		const auto Start = Position;
		for (std::size_t I = 0; I < MaxProviderRevisionBytes; ++I)
		{
			std::uint8_t Byte = (!bRead && I < Value.size()) ? std::to_integer<std::uint8_t>(Value[I]) : 0;
			UInt(Byte);
			if (I >= SizeValue && Byte)
			{
				bValid = false;
			}
		}
		if (bRead && bValid)
		{
			Value = In.subspan(Start, SizeValue);
		}
	}
	void Counters(Vision::FVisionCounters& V) noexcept
	{
		Size(V.CandidateVisits);
		Size(V.CandidateRejected);
		Size(V.CandidateDeferred);
		Size(V.CandidateSelected);
		Size(V.ActivePairs);
		Size(V.RaysScheduled);
		Size(V.RaysDeferred);
		Size(V.MissedDeadlines);
		Size(V.MissedEngagedDeadlines);
		UInt(V.OldestDueAgeUs);
		UInt(V.OldestAppliedResultAgeUs);
		Size(V.StaleResults);
		Size(V.FailedResults);
		Size(V.CancelledResults);
		Size(V.InFlight);
		Size(V.InFlightHighWater);
	}
	void Observation(Vision::FVisionObservation& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Audience);
		Enum(V.Stage, Vision::EVisionStage::Recognized);
		UInt(V.LastVisibleUs);
		Boolean(V.bHasFreshVisibility);
		bool Present = V.PositionEstimate.has_value();
		Boolean(Present);
		auto Estimate = V.PositionEstimate.value_or(Vision::FVisionPositionEstimate{});
		Vector(Estimate.PositionM);
		UInt(Estimate.Sequence);
		UInt(Estimate.SampleUs);
		UInt(Estimate.ExpiresUs);
		if (!Present &&
			(std::bit_cast<std::uint64_t>(Estimate.PositionM.X) || std::bit_cast<std::uint64_t>(Estimate.PositionM.Y) ||
			 std::bit_cast<std::uint64_t>(Estimate.PositionM.Z) || Estimate.Sequence || Estimate.SampleUs || Estimate.ExpiresUs))
		{
			bValid = false;
		}
		if (Present && (!Estimate.Sequence || Estimate.ExpiresUs < Estimate.SampleUs))
		{
			bValid = false;
		}
		if (bRead)
		{
			if (Present)
			{
				V.PositionEstimate = Estimate;
			}
			else
			{
				V.PositionEstimate.reset();
			}
		}
	}
	void Transition(Vision::FVisionTransition& V) noexcept
	{
		Observation(V.Observation);
		Enum(V.Previous, Vision::EVisionStage::Recognized);
		UInt(V.ChangedUs);
	}
	void Ray(Vision::FVisionRayRequest& V) noexcept
	{
		Entity(V.Observer);
		Entity(V.Target);
		Vector(V.From);
		Vector(V.To);
		Enum(V.Point, static_cast<Vision::EVisionPoint>(Vision::VisionPointCount - 1));
		UInt(V.OcclusionMask);
		Real(V.EndpointToleranceMetres);
		UInt(V.SampleUs);
		UInt(V.SubmitFrame);
		UInt(V.Sequence);
		UInt(V.PairGeneration);
		Enum(V.Tier, Vision::EVisionTier::Far);
		if (V.EndpointToleranceMetres < 0 || !V.Sequence || !V.SubmitFrame || !V.PairGeneration)
		{
			bValid = false;
		}
		if (bRead)
		{
			V.PairSlot = 0;
		}
	}
	void Query(Foliage::FTransmittanceQuery& V) noexcept
	{
		UInt(V.Sequence);
		UInt(V.Revision);
		UInt(V.SampleUs);
		Vector(V.From);
		Vector(V.To);
		Enum(V.Tier, Foliage::ETransmittanceTier::Regional);
		Enum(V.Purpose, Foliage::ETransmittancePurpose::BrightSource);
		if (!V.Sequence || !V.Revision)
		{
			bValid = false;
		}
	}
	void SolidResult(Vision::FVisionRayResult& V) noexcept
	{
		UInt(V.Sequence);
		Enum(V.Outcome, Vision::EVisionRayOutcome::Cancelled);
		if (!V.Sequence)
		{
			bValid = false;
		}
		if (bRead)
		{
			V.MediaTransmittance = V.Outcome == Vision::EVisionRayOutcome::Clear ? 1 : 0;
		}
		else if (V.Outcome == Vision::EVisionRayOutcome::Clear && V.MediaTransmittance != 1)
		{
			bValid = false;
		}
	}
	void MediaResult(Foliage::FTransmittanceResult& V) noexcept
	{
		UInt(V.Sequence);
		UInt(V.Revision);
		Enum(V.Status, Foliage::ETransmittanceStatus::Cancelled);
		Real(V.Transmittance);
		Real(V.OpticalDepth);
		UInt(V.Work.Cells);
		UInt(V.Work.Intersections);
		UInt(V.Work.FieldSamples);
		if (!V.Sequence || !V.Revision || V.Transmittance < 0 || V.Transmittance > 1 || V.OpticalDepth < 0)
		{
			bValid = false;
		}
	}
};
inline ERuntimeStatus Status(const FArchive& A) noexcept
{
	return A.Done() ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidConfiguration;
}
inline bool ValidSource(FAgentSourceKey V) noexcept
{
	return V.Id && V.Generation && V.Connection;
}
inline bool ValidKey(FProviderWireKey V) noexcept
{
	return V.Provider && V.Incarnation && V.Sequence;
}
} // namespace Nexus::AIRuntime::RuntimeVisionWire
