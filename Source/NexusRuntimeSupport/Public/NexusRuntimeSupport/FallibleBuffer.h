#pragma once

#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

namespace Nexus::RuntimeSupport
{
template <typename T> class FBuffer
{
public:
	using value_type = T;
	using iterator = T*;
	using const_iterator = const T*;

	FBuffer() noexcept = default;
	FBuffer(const FBuffer&) = delete;
	FBuffer& operator=(const FBuffer&) = delete;

	FBuffer(FBuffer&& Other) noexcept { swap(Other); }

	FBuffer& operator=(FBuffer&& Other) noexcept
	{
		FBuffer Candidate(std::move(Other));
		swap(Candidate);
		return *this;
	}

	~FBuffer()
	{
		clear();
		FFallibleAllocation::Free(Storage, alignof(T));
	}

	[[nodiscard]] static constexpr std::size_t max_size() noexcept
	{
		return static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(T);
	}

	[[nodiscard]] bool TryReserve(const std::size_t Count) noexcept
	{
		if (Count <= Capacity)
		{
			return true;
		}
		if (Count > max_size() || (!std::is_nothrow_move_constructible_v<T> && Size != 0))
		{
			return false;
		}
		T* const Candidate = static_cast<T*>(FFallibleAllocation::TryAllocate(Count * sizeof(T), alignof(T)));
		if (Candidate == nullptr)
		{
			return false;
		}
		if constexpr (std::is_nothrow_move_constructible_v<T>)
		{
			std::uninitialized_move_n(Storage, Size, Candidate);
			std::destroy_n(Storage, Size);
		}
		FFallibleAllocation::Free(Storage, alignof(T));
		Storage = Candidate;
		Capacity = Count;
		return true;
	}

	[[nodiscard]] bool TryResize(const std::size_t Count) noexcept
	{
		if (!TryReserve(Count))
		{
			return false;
		}
		resize(Count);
		return true;
	}

	template <std::forward_iterator I> [[nodiscard]] bool TryAssign(I First, const I Last) noexcept
	{
		static_assert(std::is_nothrow_constructible_v<T, std::iter_reference_t<I>>);
		static_assert(std::is_nothrow_assignable_v<T&, std::iter_reference_t<I>>);
		const std::iter_difference_t<I> Distance = std::distance(First, Last);
		if (Distance < 0 || !TryReserve(static_cast<std::size_t>(Distance)))
		{
			return false;
		}
		const std::size_t Count = static_cast<std::size_t>(Distance);
		const std::size_t Preserved = (std::min)(Count, Size);
		for (std::size_t Index = 0; Index < Preserved; ++Index, ++First)
		{
			Storage[Index] = *First;
		}
		if (Count < Size)
		{
			std::destroy_n(Storage + Count, Size - Count);
		}
		else
		{
			std::uninitialized_copy(First, Last, Storage + Preserved);
		}
		Size = Count;
		return true;
	}

	[[nodiscard]] bool TryCopy(const FBuffer& Other) noexcept { return TryAssign(Other.begin(), Other.end()); }

	[[nodiscard]] bool empty() const noexcept { return Size == 0; }
	[[nodiscard]] std::size_t size() const noexcept { return Size; }
	[[nodiscard]] std::size_t capacity() const noexcept { return Capacity; }
	[[nodiscard]] T* data() noexcept { return Storage; }
	[[nodiscard]] const T* data() const noexcept { return Storage; }
	[[nodiscard]] iterator begin() noexcept { return Storage; }
	[[nodiscard]] const_iterator begin() const noexcept { return Storage; }
	[[nodiscard]] const_iterator cbegin() const noexcept { return Storage; }
	[[nodiscard]] iterator end() noexcept { return Storage + Size; }
	[[nodiscard]] const_iterator end() const noexcept { return Storage + Size; }
	[[nodiscard]] const_iterator cend() const noexcept { return Storage + Size; }

	[[nodiscard]] T& operator[](const std::size_t Index) noexcept
	{
		NEXUS_CHECKF(Index < Size, "Nexus buffer index is out of bounds");
		return Storage[Index];
	}

	[[nodiscard]] const T& operator[](const std::size_t Index) const noexcept
	{
		NEXUS_CHECKF(Index < Size, "Nexus buffer index is out of bounds");
		return Storage[Index];
	}

	[[nodiscard]] T& front() noexcept { return (*this)[0]; }
	[[nodiscard]] const T& front() const noexcept { return (*this)[0]; }
	[[nodiscard]] T& back() noexcept { return (*this)[Size - 1]; }
	[[nodiscard]] const T& back() const noexcept { return (*this)[Size - 1]; }

	void swap(FBuffer& Other) noexcept
	{
		std::swap(Storage, Other.Storage);
		std::swap(Size, Other.Size);
		std::swap(Capacity, Other.Capacity);
	}

	void clear() noexcept
	{
		std::destroy_n(Storage, Size);
		Size = 0;
	}

	void resize(const std::size_t Count) noexcept
	{
		static_assert(std::is_nothrow_default_constructible_v<T>);
		Require(Count <= Capacity);
		if (Count < Size)
		{
			std::destroy_n(Storage + Count, Size - Count);
		}
		else
		{
			std::uninitialized_value_construct_n(Storage + Size, Count - Size);
		}
		Size = Count;
	}

	void push_back(const T& Value) noexcept
	{
		static_assert(std::is_nothrow_copy_constructible_v<T>);
		Require(Size < Capacity);
		std::construct_at(Storage + Size, Value);
		++Size;
	}

	void push_back(T&& Value) noexcept
	{
		static_assert(std::is_nothrow_move_constructible_v<T>);
		Require(Size < Capacity);
		std::construct_at(Storage + Size, std::move(Value));
		++Size;
	}

	void pop_back() noexcept
	{
		Require(Size != 0);
		--Size;
		std::destroy_at(Storage + Size);
	}

	template <std::forward_iterator I> void insert(const_iterator Position, const I First, const I Last) noexcept
	{
		static_assert(std::is_nothrow_constructible_v<T, std::iter_reference_t<I>>);
		const std::iter_difference_t<I> Distance = std::distance(First, Last);
		Require(Position == end() && Distance >= 0 && static_cast<std::size_t>(Distance) <= Capacity - Size);
		std::uninitialized_copy(First, Last, Storage + Size);
		Size += static_cast<std::size_t>(Distance);
	}

	iterator erase(const_iterator First, const_iterator Last) noexcept
	{
		static_assert(std::is_nothrow_move_assignable_v<T>);
		if (First == Last)
		{
			return Storage + (First - begin());
		}
		iterator Destination = Storage + (First - begin());
		iterator Source = Storage + (Last - begin());
		const iterator NewEnd = std::move(Source, end(), Destination);
		std::destroy(NewEnd, end());
		Size = static_cast<std::size_t>(NewEnd - begin());
		return Destination;
	}

private:
	static void Require(const bool bIsValid) noexcept
	{
		if (!bIsValid)
		{
			NEXUS_CHECKF(bIsValid, "Invalid Nexus buffer mutation or insufficient prepared capacity");
			std::abort();
		}
	}

	T* Storage = nullptr;
	std::size_t Size = 0;
	std::size_t Capacity = 0;
};
}
