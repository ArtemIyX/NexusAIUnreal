#pragma once

#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <atomic>
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

namespace Nexus::RuntimeSupport
{
template <typename T> struct FUniqueDeleter
{
	void operator()(T* const Value) const noexcept
	{
		std::destroy_at(Value);
		FFallibleAllocation::Free(const_cast<std::remove_const_t<T>*>(Value), alignof(T));
	}
};

template <typename T> using TUnique = std::unique_ptr<T, FUniqueDeleter<T>>;

template <typename T, typename... Args> [[nodiscard]] TUnique<T> TryMakeUnique(Args&&... Arguments) noexcept
{
	static_assert(std::is_nothrow_constructible_v<T, Args...>);
	void* const Memory = FFallibleAllocation::TryAllocate(sizeof(T), alignof(T));
	if (Memory == nullptr)
	{
		return {};
	}
	return TUnique<T>(std::construct_at(static_cast<T*>(Memory), std::forward<Args>(Arguments)...));
}

namespace Detail
{
struct FSharedControl
{
	explicit FSharedControl(void (*InDestroy)(FSharedControl*) noexcept) noexcept
		: Destroy(InDestroy)
	{
	}

	std::atomic_size_t References{1};
	void (*const Destroy)(FSharedControl*) noexcept;
};

template <typename T> struct FSharedAllocation final : FSharedControl
{
	template <typename... Args>
	explicit FSharedAllocation(Args&&... Arguments) noexcept
		: FSharedControl(&FSharedAllocation::ReleaseStorage)
		, Value(std::forward<Args>(Arguments)...)
	{
		static_assert(std::is_nothrow_constructible_v<T, Args...>);
	}

	static void ReleaseStorage(FSharedControl* const Control) noexcept
	{
		FSharedAllocation* const Allocation = static_cast<FSharedAllocation*>(Control);
		std::destroy_at(Allocation);
		FFallibleAllocation::Free(Allocation, alignof(FSharedAllocation));
	}

	T Value;
};
}

template <typename T> class TShared
{
public:
	TShared() noexcept = default;

	TShared(const TShared& Other) noexcept
		: Pointer(Other.Pointer)
		, Control(Other.Control)
	{
		Acquire();
	}

	TShared(TShared&& Other) noexcept { swap(Other); }

	template <typename U>
		requires std::convertible_to<U*, T*>
	TShared(const TShared<U>& Other) noexcept
		: Pointer(Other.Pointer)
		, Control(Other.Control)
	{
		Acquire();
	}

	template <typename U>
		requires std::convertible_to<U*, T*>
	TShared(TShared<U>&& Other) noexcept
		: Pointer(Other.Pointer)
		, Control(Other.Control)
	{
		Other.Pointer = nullptr;
		Other.Control = nullptr;
	}

	~TShared() { Release(); }

	TShared& operator=(TShared Other) noexcept
	{
		swap(Other);
		return *this;
	}

	void swap(TShared& Other) noexcept
	{
		std::swap(Pointer, Other.Pointer);
		std::swap(Control, Other.Control);
	}

	void reset() noexcept
	{
		TShared Empty;
		swap(Empty);
	}

	[[nodiscard]] T* get() const noexcept { return Pointer; }
	[[nodiscard]] explicit operator bool() const noexcept { return Pointer != nullptr; }
	// Reclamation additionally requires that no new references can be minted after this observation.
	[[nodiscard]] bool IsUnique() const noexcept
	{
		return Control != nullptr && Control->References.load(std::memory_order_acquire) == 1;
	}

	[[nodiscard]] T* operator->() const noexcept
	{
		NEXUS_CHECKF(Pointer != nullptr, "Nexus shared owner is empty");
		return Pointer;
	}

	[[nodiscard]] T& operator*() const noexcept { return *operator->(); }

private:
	template <typename U> friend class TShared;

	template <typename U, typename... Args> friend TShared<U> TryMakeShared(Args&&... Arguments) noexcept;

	TShared(T* const InPointer, Detail::FSharedControl* const InControl) noexcept
		: Pointer(InPointer)
		, Control(InControl)
	{
	}

	void Acquire() noexcept
	{
		if (Control != nullptr)
		{
			Control->References.fetch_add(1, std::memory_order_relaxed);
		}
	}

	void Release() noexcept
	{
		if (Control != nullptr && Control->References.fetch_sub(1, std::memory_order_acq_rel) == 1)
		{
			Control->Destroy(Control);
		}
	}

	T* Pointer = nullptr;
	Detail::FSharedControl* Control = nullptr;
};

template <typename T> [[nodiscard]] constexpr std::size_t SharedAllocationSize() noexcept
{
	return sizeof(Detail::FSharedAllocation<T>);
}

template <typename T, typename... Args> [[nodiscard]] TShared<T> TryMakeShared(Args&&... Arguments) noexcept
{
	using FAllocation = Detail::FSharedAllocation<T>;
	void* const Memory = FFallibleAllocation::TryAllocate(sizeof(FAllocation), alignof(FAllocation));
	if (Memory == nullptr)
	{
		return {};
	}
	FAllocation* const Allocation =
		std::construct_at(static_cast<FAllocation*>(Memory), std::forward<Args>(Arguments)...);
	return TShared<T>(std::addressof(Allocation->Value), Allocation);
}
}
