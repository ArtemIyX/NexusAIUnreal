#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>

namespace Nexus::AIRuntime::RuntimeReplayOutput
{
inline bool Overlap(std::span<const std::byte> Left, std::span<const std::byte> Right) noexcept
{
	if (Left.empty() || Right.empty()) { return false; }
	const auto A = reinterpret_cast<std::uintptr_t>(Left.data());
	const auto B = reinterpret_cast<std::uintptr_t>(Right.data());
	return A <= B ? B - A < Left.size() : A - B < Right.size();
}
template<class T>
std::span<const std::byte> Bytes(const T& Value) noexcept { return std::as_bytes(std::span{&Value, 1}); }
inline bool Disjoint(std::initializer_list<std::span<const std::byte>> Outputs) noexcept
{
	for (auto Left = Outputs.begin(); Left != Outputs.end(); ++Left)
	{
		for (auto Right = Left + 1; Right != Outputs.end(); ++Right)
		{
			if (Overlap(*Left, *Right)) { return false; }
		}
	}
	return true;
}
}
