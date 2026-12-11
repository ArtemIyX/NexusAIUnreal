#include "UtilityFactKeyName.h"

#include <charconv>

namespace Nexus::Utility
{
void FUtilityFactKeyName::Assign(char Prefix, std::uint32_t Id) noexcept
{
	Buffer[0] = Prefix;
	const std::to_chars_result Result = std::to_chars(Buffer.data() + 1, Buffer.data() + Buffer.size(), Id);
	Size = static_cast<std::size_t>(Result.ptr - Buffer.data());
}
}
