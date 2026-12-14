#include "RuntimePlanningProgramCodec.h"
#include <algorithm>
#include <bit>
#include <limits>
namespace Nexus::AIRuntime::RuntimePlanningCanonical
{
namespace
{
constexpr std::uint32_t Magic = 0x4e4c5041;
void Put(std::span<std::byte> B, std::size_t& P, std::uint64_t V, std::size_t N) noexcept
{
	for (std::size_t I = 0; I < N; ++I) { B[P++] = std::byte((V >> (8 * I)) & 255); }
}
std::uint64_t Get(std::span<const std::byte> B, std::size_t& P, std::size_t N) noexcept
{
	std::uint64_t V = 0; for (std::size_t I = 0; I < N; ++I) { V |= std::uint64_t(std::to_integer<std::uint8_t>(B[P++])) << (8 * I); } return V;
}
template<class T> void PutCondition(const T& V, std::span<std::byte> B, std::size_t& P) noexcept { Put(B, P, V.RequiredTrue, 8); Put(B, P, V.RequiredFalse, 8); }
template<class T> void GetCondition(T& V, std::span<const std::byte> B, std::size_t& P) noexcept { V.RequiredTrue = Get(B, P, 8); V.RequiredFalse = Get(B, P, 8); }
template<class T> void PutEffects(const T& V, std::span<std::byte> B, std::size_t& P) noexcept { Put(B, P, V.SetMask, 8); Put(B, P, V.ClearMask, 8); }
template<class T> void GetEffects(T& V, std::span<const std::byte> B, std::size_t& P) noexcept { V.SetMask = Get(B, P, 8); V.ClearMask = Get(B, P, 8); }
FRuntimePlanningProgramDiagnostic Corrupt() noexcept { return {EPlanningProgramStatus::CorruptData}; }
}
bool Overlap(const void* A, std::size_t AN, const void* B, std::size_t BN) noexcept
{
	if (!AN || !BN) { return false; }
	const auto AP = reinterpret_cast<std::uintptr_t>(A), BP = reinterpret_cast<std::uintptr_t>(B);
	return AP <= BP ? BP - AP < AN : AP - BP < BN;
}
void Encode(const FRuntimePlanningProgramInput& I, std::span<std::byte> B) noexcept
{
	std::fill(B.begin(), B.end(), std::byte{}); std::size_t P = 0;
	Put(B, P, Magic, 4); Put(B, P, 1, 2); Put(B, P, 0, 2); Put(B, P, B.size(), 4);
	Put(B, P, static_cast<std::uint8_t>(I.Kind), 1); Put(B, P, 0, 3); Put(B, P, I.Key.Id, 8); Put(B, P, I.Key.Revision, 8); Put(B, P, I.AllowedFacts, 8);
	for (auto Count : {I.GoapActions.size(), I.Htn.Primitives.size(), I.Htn.Compounds.size(), I.Htn.Methods.size(), I.Htn.Subtasks.size(), I.FactBindings.size()}) { Put(B, P, Count, 4); }
	const auto C = I.Conditions ? I.Conditions->GetCanonicalBytes() : std::span<const std::byte>{}; Put(B, P, C.size(), 4); P += 12;
	for (const auto& A : I.GoapActions) { Put(B, P, A.Id, 4); PutCondition(A.Precondition, B, P); PutEffects(A.Effect, B, P); Put(B, P, A.Cost, 4); }
	for (const auto& A : I.Htn.Primitives) { PutCondition(A.Condition, B, P); PutEffects(A.Effects, B, P); Put(B, P, A.OperatorId, 4); Put(B, P, A.PayloadId, 4); }
	for (const auto& A : I.Htn.Compounds) { Put(B, P, A.FirstMethod, 4); Put(B, P, A.MethodCount, 4); }
	for (const auto& A : I.Htn.Methods) { PutCondition(A.Condition, B, P); Put(B, P, std::bit_cast<std::uint32_t>(A.Priority), 4); Put(B, P, A.FirstSubtask, 4); Put(B, P, A.SubtaskCount, 4); }
	for (const auto& A : I.Htn.Subtasks) { Put(B, P, static_cast<std::uint8_t>(A.Kind), 1); Put(B, P, 0, 3); Put(B, P, A.Index, 4); }
	for (const auto& A : I.FactBindings) { Put(B, P, static_cast<std::uint8_t>(A.Role), 1); Put(B, P, A.FactBit, 1); Put(B, P, 0, 2); Put(B, P, A.FieldId, 4); Put(B, P, A.ValidityFieldId, 4); Put(B, P, A.LayoutHash, 8); }
	std::copy(C.begin(), C.end(), B.begin() + P);
}
FRuntimePlanningProgramDiagnostic Parse(std::span<const std::byte> B, const FRuntimePlanningProgramLimits& L, FDecoded& Out) noexcept
{
	if (B.size() > L.MaxCanonicalBytes) { return {EPlanningProgramStatus::CapacityExceeded}; }
	if (B.size() < HeaderBytes) { return Corrupt(); }
	std::size_t P = 0; if (Get(B, P, 4) != Magic) { return Corrupt(); }
	if (Get(B, P, 2) != 1) { return {EPlanningProgramStatus::UnsupportedVersion}; }
	if (Get(B, P, 2) || Get(B, P, 4) != B.size()) { return Corrupt(); }
	const auto Kind = Get(B, P, 1); if (Kind > 1 || Get(B, P, 3)) { return Corrupt(); }
	const FRuntimePlanningProgramKey Key{Get(B, P, 8), Get(B, P, 8)}; const auto Allowed = Get(B, P, 8);
	std::array<std::size_t, 6> Counts{}; for (auto& N : Counts) { N = static_cast<std::size_t>(Get(B, P, 4)); }
	const auto C = static_cast<std::size_t>(Get(B, P, 4)); if (Get(B, P, 8) || Get(B, P, 4)) { return Corrupt(); }
	if (Counts[0] > 64 || Counts[1] > 64 || Counts[2] > 64 || Counts[3] > 128 || Counts[4] > 256 || Counts[5] > 64 || C > 128 * 1024) { return Corrupt(); }
	if (Counts[0] > L.MaxGoapActions || Counts[1] > L.MaxHtnPrimitives || Counts[2] > L.MaxHtnCompounds || Counts[3] > L.MaxHtnMethods || Counts[4] > L.MaxHtnSubtasks || Counts[5] > L.MaxFactBindings) { return {EPlanningProgramStatus::CapacityExceeded}; }
	const auto Expected = HeaderBytes + Counts[0] * GoapBytes + Counts[1] * PrimitiveBytes + Counts[2] * CompoundBytes + Counts[3] * MethodBytes + Counts[4] * TaskBytes + Counts[5] * BindingBytes + C;
	if (Expected != B.size()) { return Corrupt(); }
	for (std::size_t X = 0; X < Counts[0]; ++X) { auto& A = Out.Goap[X]; A.Id = static_cast<std::uint32_t>(Get(B, P, 4)); GetCondition(A.Precondition, B, P); GetEffects(A.Effect, B, P); A.Cost = static_cast<std::uint32_t>(Get(B, P, 4)); }
	for (std::size_t X = 0; X < Counts[1]; ++X) { auto& A = Out.Primitives[X]; GetCondition(A.Condition, B, P); GetEffects(A.Effects, B, P); A.OperatorId = static_cast<std::uint32_t>(Get(B, P, 4)); A.PayloadId = static_cast<std::uint32_t>(Get(B, P, 4)); }
	for (std::size_t X = 0; X < Counts[2]; ++X) { auto& A = Out.Compounds[X]; A.FirstMethod = static_cast<std::uint32_t>(Get(B, P, 4)); A.MethodCount = static_cast<std::uint32_t>(Get(B, P, 4)); }
	for (std::size_t X = 0; X < Counts[3]; ++X) { auto& A = Out.Methods[X]; GetCondition(A.Condition, B, P); A.Priority = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(Get(B, P, 4))); A.FirstSubtask = static_cast<std::uint32_t>(Get(B, P, 4)); A.SubtaskCount = static_cast<std::uint32_t>(Get(B, P, 4)); }
	for (std::size_t X = 0; X < Counts[4]; ++X) { auto& A = Out.Tasks[X]; const auto T = Get(B, P, 1); if (T > 1 || Get(B, P, 3)) { return Corrupt(); } A.Kind = static_cast<HTN::EHtnTaskKind>(T); A.Index = static_cast<std::uint32_t>(Get(B, P, 4)); }
	for (std::size_t X = 0; X < Counts[5]; ++X)
	{
		auto& A = Out.Bindings[X]; const auto R = Get(B, P, 1), Bit = Get(B, P, 1); if (R > 1 || Bit > 63 || Get(B, P, 2)) { return Corrupt(); }
		A.Role = static_cast<EPlanningBoardRole>(R); A.FactBit = static_cast<std::uint8_t>(Bit); A.FieldId = static_cast<std::uint32_t>(Get(B, P, 4)); A.ValidityFieldId = static_cast<std::uint32_t>(Get(B, P, 4)); A.LayoutHash = Get(B, P, 8);
	}
	Out.Input.Key = Key; Out.Input.Kind = static_cast<EPlanningProgramKind>(Kind); Out.Input.AllowedFacts = Allowed;
	Out.Input.GoapActions = std::span{Out.Goap}.first(Counts[0]); Out.Input.Htn = {Kind ? Allowed : 0, std::span{Out.Primitives}.first(Counts[1]), std::span{Out.Compounds}.first(Counts[2]), std::span{Out.Methods}.first(Counts[3]), std::span{Out.Tasks}.first(Counts[4])};
	Out.Input.FactBindings = std::span{Out.Bindings}.first(Counts[5]); Out.Conditions = B.subspan(P, C); return {};
}
}
