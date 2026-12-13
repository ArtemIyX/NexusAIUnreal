#pragma once
#include "AIRuntime/RuntimeBlackboard.h"
#include "AIRuntime/RuntimeTypes.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t BlackboardCommandSchema = 380, BlackboardReplySchema = 381, BlackboardFrameSchema = 382;
inline constexpr std::uint16_t BlackboardWireVersion = 1;
struct FRuntimeBlackboardCommandScratch
{
	std::span<FRuntimeBoardWriterBinding> Writers;
	std::span<FRuntimeBoardFieldValue> Writes;
};
struct FRuntimeBlackboardFrameScratch
{
	std::span<FRuntimeBlackboardBoard> Boards;
	std::span<FRuntimeBoardFieldValue> Values;
	std::span<FRuntimeBlackboardEvaluation> Evaluations;
};
// Decoders validate the complete packet before writing caller scratch. All views borrow caller storage.
// Mutations precede the single commit; ReadBoard/Evaluate observe that commit, regardless of request order.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBlackboardCommand(const FRuntimeBlackboardCommand&, std::span<std::byte>,
																		std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBlackboardCommand(std::span<const std::byte>, FRuntimeBlackboardCommandScratch,
																		FRuntimeBlackboardCommand&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBlackboardReply(const FRuntimeBlackboardReply&, std::span<std::byte>,
																	  std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBlackboardReply(std::span<const std::byte>, std::span<FRuntimeBoardFieldValue>,
																	  FRuntimeBlackboardReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureBlackboardFrame(const FRuntimeBlackboardFrame&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBlackboardFrame(const FRuntimeBlackboardFrame&, std::span<std::byte>,
																	  std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBlackboardFrame(std::span<const std::byte>, FRuntimeBlackboardFrameScratch,
																	  FRuntimeBlackboardFrame&) noexcept;
} // namespace Nexus::AIRuntime
